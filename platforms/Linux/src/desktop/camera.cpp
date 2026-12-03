#include "camera.h"
#include "image_decode.h"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <linux/videodev2.h>
#include <poll.h>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
namespace hiface_linux_demo {
namespace {
int request(int fd, unsigned long code, void* value) {
    int result;
    do { result = ioctl(fd, code, value); } while (result < 0 && errno == EINTR);
    return result;
}
void cameraCheck(bool okay, std::string_view operation) {
    if (!okay) throw DemoError{std::string(operation) + ": " + std::strerror(errno)};
}

// Minimal ABI copied from Rockchip's Apache-2.0 im2d headers. Keeping this
// private lets the Demo load the board-provided librga at runtime without
// adding a build-time dependency to the portable Linux SDK package.
//
// 从 Rockchip Apache-2.0 im2d 头文件保留的最小 ABI 声明；仅供 Demo 动态加载板载 librga，不给可移植 Linux SDK 增加构建依赖。
struct RgaColorKey { int max, min; };
// Native RGA normalization-parameter layout embedded in the dynamically loaded buffer ABI.
//
// 动态加载缓冲 ABI 内嵌的原生 RGA 归一化参数布局。
struct RgaNn { int scale_r, scale_g, scale_b, offset_r, offset_g, offset_b; };
// Layout mirror of the dynamically loaded RGA buffer descriptor. Field order and padding are ABI
// constraints, not freely reorderable Demo state.
//
// 动态加载 RGA 缓冲描述符的布局镜像，字段顺序及填充受 ABI 约束，不能当普通 Demo 状态随意调整。
struct RgaBuffer {
    void* virtual_address;
    void* physical_address;
    int fd;
    int width, height, width_stride, height_stride, format;
    int color_space_mode;
    union { int global_alpha; struct { uint16_t alpha0, alpha1; } alpha_bit; };
    int read_mode;
    int color;
    RgaColorKey color_key;
    RgaNn nn;
    int rop_code;
    uint32_t handle;
};
// Native RGA conversion rectangle in pixel coordinates.
//
// 采用像素坐标的原生 RGA 转换矩形。
struct RgaRect { int x, y, width, height; };
static_assert(sizeof(RgaBuffer) == 96, "Unexpected 64-bit Rockchip RGA buffer ABI");

constexpr int kRgaBgrx8888 = 0x16 << 8;
constexpr int kRgaNv12 = 0xa << 8;
constexpr int kRgaNv21 = 0xe << 8;
constexpr int kRgaRotate90 = 1 << 0;
constexpr int kRgaRotate180 = 1 << 1;
constexpr int kRgaRotate270 = 1 << 2;
constexpr int kRgaSync = 1 << 19;
constexpr int kRgaBt601Limited = 1 << 0;
constexpr int kRgaBt601Full = 2 << 0;
constexpr int kRgaBt709Limited = 3 << 0;

// Tag preview-conversion failures separately from camera-stream and SDK errors.
//
// 用于将预览转换失败与相机流、SDK 错误分开的错误类型。
struct RgaConversionError : DemoError { using DemoError::DemoError; };

// Optional dynamically loaded Rockchip preview converter owning its library/buffers. Convert to
// display-ready pixels while SDK analysis continues through its independent frame path.
//
// 持有加载库及缓冲的可选 Rockchip 预览转换器，生成可展示像素，SDK 分析仍走独立帧路径。
class RgaPreview {
public:
    RgaPreview() {
        const char* dma = std::getenv("HIFACE_PREVIEW_DMA");
        dma_disabled_ = dma && !std::strcmp(dma, "0");
        library_ = dlopen("librga.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!library_) library_ = dlopen("librga.so", RTLD_NOW | RTLD_LOCAL);
        if (!library_) return;
        wrap_ = reinterpret_cast<Wrap>(dlsym(library_, "wrapbuffer_virtualaddr_t"));
        wrap_fd_ = reinterpret_cast<WrapFd>(dlsym(library_, "wrapbuffer_fd_t"));
        process_ = reinterpret_cast<Process>(dlsym(library_, "improcess"));
        error_ = reinterpret_cast<Error>(dlsym(library_, "imStrError_t"));
        if (!wrap_ || !process_) { dlclose(library_); library_ = nullptr; }
    }
    ~RgaPreview() { if (library_) dlclose(library_); }
    RgaPreview(const RgaPreview&) = delete;
    RgaPreview& operator=(const RgaPreview&) = delete;
    bool available() const { return library_ != nullptr; }

    void convert(const uint8_t* source, size_t bytes, int dma_fd, int source_width, int source_height, int source_stride,
                 bool nv21, HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix,
                 int output_width, int output_height, int rotation, CameraFrame& frame) {
        require(library_, "Rockchip RGA preview is unavailable");
        require(source && source_width >= 2 && source_width <= 1920 && source_height >= 2 && source_height <= 1080 &&
            !(source_width & 1) && !(source_height & 1) &&
            source_stride >= source_width && bytes >= static_cast<size_t>(source_stride) *
                (source_height + source_height / 2 - 1) + source_width,
            "Invalid RGA preview source");
        require(output_width >= 2 && output_height >= 2 && output_width <= 1920 && output_height <= 1920,
            "Invalid RGA preview size");
        frame.width = output_width;
        frame.height = output_height;
        frame.range = HIFACE_YUV_RANGE_FULL;
        frame.matrix = matrix;
        frame.x11_bgrx = true;
        frame.i420.clear();
        frame.rgba.resize(static_cast<size_t>(output_width) * output_height * 4);
        const bool dma = dma_fd >= 0 && wrap_fd_ && !dma_disabled_;
        auto input = dma ? wrap_fd_(dma_fd, source_width, source_height,
            source_stride, source_height, nv21 ? kRgaNv21 : kRgaNv12)
            : wrap_(const_cast<uint8_t*>(source), source_width, source_height,
                source_stride, source_height, nv21 ? kRgaNv21 : kRgaNv12);
        auto output = wrap_(frame.rgba.data(), output_width, output_height,
            output_width, output_height, kRgaBgrx8888);
        input.color_space_mode = matrix == HIFACE_YUV_MATRIX_BT709
            ? kRgaBt709Limited : range == HIFACE_YUV_RANGE_FULL ? kRgaBt601Full : kRgaBt601Limited;
        RgaBuffer empty{};
        RgaRect rect{};
        const int transform = rotation == 90 ? kRgaRotate90 : rotation == 180 ? kRgaRotate180 :
            rotation == 270 ? kRgaRotate270 : 0;
        int status = process_(input, output, empty, rect, rect, rect, transform | kRgaSync);
        if (status <= 0 && dma) {
            dma_disabled_ = true;
            const int color_space = input.color_space_mode;
            input = wrap_(const_cast<uint8_t*>(source), source_width, source_height,
                source_stride, source_height, nv21 ? kRgaNv21 : kRgaNv12);
            input.color_space_mode = color_space;
            status = process_(input, output, empty, rect, rect, rect, transform | kRgaSync);
        }
        if (!source_logged_ && status > 0) {
            std::fprintf(stderr, "[RGA] preview source: %s\n", dma && !dma_disabled_ ? "V4L2 DMA-BUF" : "mapped CPU memory (fallback)");
            source_logged_ = true;
        }
        if (status <= 0) {
            const char* detail = error_ ? error_(status) : nullptr;
            throw RgaConversionError{std::string("Rockchip RGA preview conversion failed: ") +
                (detail && *detail ? std::string(detail) : std::to_string(status))};
        }
    }
private:
    using Wrap = RgaBuffer (*)(void*, int, int, int, int, int);
    using WrapFd = RgaBuffer (*)(int, int, int, int, int, int);
    using Process = int (*)(RgaBuffer, RgaBuffer, RgaBuffer, RgaRect, RgaRect, RgaRect, int);
    using Error = const char* (*)(int);
    void* library_ = nullptr;
    Wrap wrap_ = nullptr;
    WrapFd wrap_fd_ = nullptr;
    bool dma_disabled_ = false, source_logged_ = false;
    Process process_ = nullptr;
    Error error_ = nullptr;
};

RgaPreview& rgaPreview() {
    static RgaPreview instance;
    return instance;
}
enum class FrameUse { preview, analysis, paired_analysis };

// Compact each I420 plane in place. Every output sample covers the same 2x2
// source region, preserving the field of view used for RGB/IR correspondence.
void halvePlane(const uint8_t* source, int width, int height, uint8_t* output) {
    for (int y = 0; y < height; y += 2) {
        const auto* top = source + y * width;
        const auto* bottom = top + width;
        for (int x = 0; x < width; x += 2)
            *output++ = static_cast<uint8_t>((top[x] + top[x + 1] + bottom[x] + bottom[x + 1] + 2) / 4);
    }
}

void convertCameraFrame(const uint8_t* pixels, size_t size, int width, int height, int stride, uint32_t format,
                        HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix, bool infrared, int rotation,
                        CameraFrame& frame, FrameUse use) {
    if (infrared) {
        infraredFrame(pixels, size, width, height, stride, format == V4L2_PIX_FMT_YUYV, rotation, frame);
        return;
    }
    const bool preview = use == FrameUse::preview;
    if (format == V4L2_PIX_FMT_YUYV)
        yuyvFrame(pixels, size, width, height, stride, range, matrix, frame, preview);
    else if (format == V4L2_PIX_FMT_NV12 || format == V4L2_PIX_FMT_NV21)
        nv12Frame(pixels, size, width, height, stride, format == V4L2_PIX_FMT_NV21, range, matrix, frame, preview);
    else {
        const auto image = decodeJpeg(pixels, size);
        require(image.width == width && image.height == height, "Camera JPEG dimensions differ from negotiated video size");
        rgbaFrame(image, frame, preview);
    }
    if (use == FrameUse::paired_analysis && width == 1280 && height == 720) {
        auto* y = frame.i420.data();
        const int area = width * height;
        const int reduced_area = area / 4;
        halvePlane(y, width, height, y);
        halvePlane(y + area, width / 2, height / 2, y + reduced_area);
        halvePlane(y + area + area / 4, width / 2, height / 2, y + reduced_area + reduced_area / 4);
        frame.width = width / 2;
        frame.height = height / 2;
        frame.i420.resize(reduced_area * 3 / 2);
    }
    if (rotation == 270) rotateFrameCounterClockwise(frame);
    else if (rotation == 90) rotateFrameClockwise(frame);
    else if (rotation == 180) rotateFrame180(frame);
}
}
Camera::~Camera() { close(); }
void Camera::close() noexcept {
    if (streaming_) request(fd_, VIDIOC_STREAMOFF, &type_);
    streaming_ = false;
    for (auto& buffer : buffers_) {
        if (buffer.dma_fd >= 0) ::close(buffer.dma_fd);
        munmap(buffer.data, buffer.size);
    }
    buffers_.clear();
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1; type_ = 0;
}
void Camera::open(const std::string& device, int width, int height, int fps, bool prefer_mjpeg, int rotation) {
    openStream(device, width, height, fps, prefer_mjpeg, false, rotation);
}
void Camera::openRgbIr(const std::string& device, RgbIrCameraRole role, int rotation) {
    const bool infrared = role == RgbIrCameraRole::infrared;
    const char* wide_device = std::getenv(infrared ? "HIFACE_RGBIR_WIDE_IR_DEVICE" : "HIFACE_RGBIR_WIDE_RGB_DEVICE");
    std::error_code error;
    const bool preserve_wide_aspect = wide_device && *wide_device &&
        std::filesystem::equivalent(device, wide_device, error);
    const char* capture_720p = std::getenv("HIFACE_RGBIR_CAPTURE_720P");
    const std::string_view capture_mode = capture_720p ? capture_720p : "0";
    require(capture_mode == "0" || capture_mode == "1", "HIFACE_RGBIR_CAPTURE_720P must be 0 or 1");
    const bool high_resolution = capture_mode == "1";
    const int width = high_resolution ? 1280 : 640;
    const int height = high_resolution ? 720 : preserve_wide_aspect ? 360 : 480;
    // The T92P ISP scales the full 16:9 sensor image to the requested size.
    // Require 16:9 output on its two main paths so neither image is stretched.
    openStream(device, width, height, 30, !infrared, infrared, rotation);
    if ((preserve_wide_aspect || high_resolution) && (width_ != width || height_ != height)) {
        close();
        throw DemoError{std::string("Board ") + (infrared ? "IR" : "RGB") +
            " camera did not negotiate " + std::to_string(width) + "x" + std::to_string(height) + ": " + description_};
    }
}
void Camera::verifyDistinct(const Camera& rgb, const Camera& ir) {
    struct stat rgb_device{}, ir_device{};
    cameraCheck(fstat(rgb.fd_, &rgb_device) == 0, "Inspect opened RGB camera");
    cameraCheck(fstat(ir.fd_, &ir_device) == 0, "Inspect opened IR camera");
    require(rgb_device.st_rdev != ir_device.st_rdev, "RGB and IR resolved to the same opened video device");
}
void Camera::openStream(const std::string& device, int width, int height, int fps,
                        bool prefer_mjpeg, bool infrared, int degrees) {
    close();
    infrared_ = infrared;
    try {
        const char* rotation_key = infrared ? "HIFACE_IR_CAMERA_ROTATE" : "HIFACE_CAMERA_ROTATE";
        const char* rotation = degrees < 0 ? std::getenv(rotation_key) : nullptr;
        rotation_ = Rotation::none;
        if (degrees >= 0) {
            require(degrees <= 270 && degrees % 90 == 0, "Invalid RGB/IR camera rotation");
            rotation_ = static_cast<Rotation>(degrees);
        } else if (rotation && (!std::strcmp(rotation, "left") || !std::strcmp(rotation, "ccw") || !std::strcmp(rotation, "90ccw")))
            rotation_ = Rotation::counter_clockwise;
        else if (rotation && (!std::strcmp(rotation, "right") || !std::strcmp(rotation, "cw") || !std::strcmp(rotation, "90cw")))
            rotation_ = Rotation::clockwise;
        require(!rotation || !*rotation || rotation_ != Rotation::none,
            std::string(rotation_key) + " must be left/ccw/90ccw or right/cw/90cw");
        fd_ = ::open(device.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        cameraCheck(fd_ >= 0, "Cannot open " + device + " (check video-device permission)");
        v4l2_capability capability{};
        cameraCheck(request(fd_, VIDIOC_QUERYCAP, &capability) == 0, "Query camera");
        const auto caps = capability.capabilities & V4L2_CAP_DEVICE_CAPS ? capability.device_caps : capability.capabilities;
        const bool multiplanar = caps & V4L2_CAP_VIDEO_CAPTURE_MPLANE;
        require((multiplanar || (caps & V4L2_CAP_VIDEO_CAPTURE)) && (caps & V4L2_CAP_STREAMING),
            "Device is not a streaming camera");
        type_ = multiplanar ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_CAPTURE;
        bool supported = false;
        const char* negotiation_error = infrared ? "IR camera must support GREY, YUYV, NV12 or NV21 streaming"
            : "Camera must support YUYV, MJPEG, NV12 or NV21 streaming";
        const std::array<uint32_t, 4> formats = infrared
            ? std::array<uint32_t, 4>{V4L2_PIX_FMT_GREY, V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21}
            : std::array<uint32_t, 4>{prefer_mjpeg ? V4L2_PIX_FMT_MJPEG : V4L2_PIX_FMT_YUYV,
                prefer_mjpeg ? V4L2_PIX_FMT_YUYV : V4L2_PIX_FMT_MJPEG, V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21};
        for (uint32_t wanted : formats) {
            v4l2_format format{};
            format.type = type_;
            if (multiplanar) {
                format.fmt.pix_mp.width = width; format.fmt.pix_mp.height = height;
                format.fmt.pix_mp.pixelformat = wanted; format.fmt.pix_mp.field = V4L2_FIELD_ANY;
            } else {
                format.fmt.pix.width = width; format.fmt.pix.height = height;
                format.fmt.pix.pixelformat = wanted; format.fmt.pix.field = V4L2_FIELD_ANY;
            }
            if (request(fd_, VIDIOC_S_FMT, &format) != 0) continue;
            const auto negotiated_format = multiplanar ? format.fmt.pix_mp.pixelformat : format.fmt.pix.pixelformat;
            if (negotiated_format != wanted) continue;
            const auto negotiated_width = multiplanar ? format.fmt.pix_mp.width : format.fmt.pix.width;
            const auto negotiated_height = multiplanar ? format.fmt.pix_mp.height : format.fmt.pix.height;
            const auto planes = multiplanar ? format.fmt.pix_mp.num_planes : 1;
            // Reject unusable driver results before allocating buffers and try the next pixel format.
            if (negotiated_width < 2 || negotiated_height < 2 || (negotiated_width & 1) || (negotiated_height & 1)
                    || negotiated_width > 1920 || negotiated_height > 1080) {
                negotiation_error = "Camera resolution must be even and within 1920x1080";
                continue;
            }
            if (planes != 1) {
                negotiation_error = "Camera format must use one packed buffer plane";
                continue;
            }
            const auto bytesperline = multiplanar ? format.fmt.pix_mp.plane_fmt[0].bytesperline : format.fmt.pix.bytesperline;
            const auto colorspace = multiplanar ? format.fmt.pix_mp.colorspace : format.fmt.pix.colorspace;
            const auto raw_encoding = multiplanar ? format.fmt.pix_mp.ycbcr_enc : format.fmt.pix.ycbcr_enc;
            const auto raw_quantization = multiplanar ? format.fmt.pix_mp.quantization : format.fmt.pix.quantization;
            const auto encoding = raw_encoding == V4L2_YCBCR_ENC_DEFAULT
                ? V4L2_MAP_YCBCR_ENC_DEFAULT(colorspace) : raw_encoding;
            const auto quantization = raw_quantization == V4L2_QUANTIZATION_DEFAULT
                ? V4L2_MAP_QUANTIZATION_DEFAULT(false, colorspace, encoding) : raw_quantization;
            if (!infrared && wanted != V4L2_PIX_FMT_MJPEG && encoding != V4L2_YCBCR_ENC_601 && encoding != V4L2_YCBCR_ENC_709) {
                negotiation_error = "Camera YUV matrix must be BT.601 or BT.709";
                continue;
            }
            width_ = negotiated_width;
            height_ = negotiated_height;
            format_ = wanted;
            stride_ = bytesperline ? bytesperline : width_ * (wanted == V4L2_PIX_FMT_YUYV ? 2 : 1);
            range_ = quantization == V4L2_QUANTIZATION_FULL_RANGE ? HIFACE_YUV_RANGE_FULL : HIFACE_YUV_RANGE_VIDEO;
            matrix_ = encoding == V4L2_YCBCR_ENC_709 ? HIFACE_YUV_MATRIX_BT709 : HIFACE_YUV_MATRIX_BT601;
            supported = true; break;
        }
        require(supported, negotiation_error);
        v4l2_streamparm parameters{}; parameters.type = type_;
        parameters.parm.capture.timeperframe = {1, static_cast<uint32_t>(fps)};
        request(fd_, VIDIOC_S_PARM, &parameters); // Driver may select another rate. / 驱动可能选择其他帧率。
        v4l2_streamparm negotiated{}; negotiated.type = type_;
        const bool has_rate = request(fd_, VIDIOC_G_PARM, &negotiated) == 0
            && negotiated.parm.capture.timeperframe.numerator && negotiated.parm.capture.timeperframe.denominator;
        v4l2_requestbuffers allocation{};
        allocation.count = 4; allocation.type = type_; allocation.memory = V4L2_MEMORY_MMAP;
        cameraCheck(request(fd_, VIDIOC_REQBUFS, &allocation) == 0, "Allocate camera buffers");
        require(allocation.count >= 2 && allocation.count <= 32, "Invalid camera buffer count");
        buffers_.reserve(allocation.count);
        for (uint32_t i = 0; i < allocation.count; ++i) {
            v4l2_buffer buffer{}; buffer.type = allocation.type; buffer.memory = allocation.memory; buffer.index = i;
            v4l2_plane plane{};
            if (multiplanar) { buffer.m.planes = &plane; buffer.length = 1; }
            cameraCheck(request(fd_, VIDIOC_QUERYBUF, &buffer) == 0, "Query camera buffer");
            const auto length = multiplanar ? plane.length : buffer.length;
            const auto offset = multiplanar ? plane.m.mem_offset : buffer.m.offset;
            require(length > 0 && length <= 32 * 1024 * 1024, "Invalid camera buffer length");
            auto* bytes = mmap(nullptr, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, offset);
            cameraCheck(bytes != MAP_FAILED, "Map camera buffer");
            v4l2_exportbuffer exported{};
            exported.type = allocation.type; exported.index = i; exported.flags = O_CLOEXEC;
            // Optional: ISP buffers can feed RGA directly without pinning and
            // flushing the entire mapped NV12 input on every preview frame.
            //
            // 可选地将 ISP 缓冲直接交给 RGA，避免每个预览帧都固定并刷新整份映射的 NV12 输入。
            const int dma_fd = request(fd_, VIDIOC_EXPBUF, &exported) == 0 ? exported.fd : -1;
            buffers_.push_back({bytes, length, dma_fd});
            cameraCheck(request(fd_, VIDIOC_QBUF, &buffer) == 0, "Queue camera buffer");
        }
        cameraCheck(request(fd_, VIDIOC_STREAMON, &type_) == 0, "Start camera");
        streaming_ = true;
        description_ = device + "  " + std::to_string(width_) + "x" + std::to_string(height_) +
            (format_ == V4L2_PIX_FMT_GREY ? " GREY" : format_ == V4L2_PIX_FMT_YUYV ? " YUYV" : format_ == V4L2_PIX_FMT_MJPEG ? " MJPEG" :
                format_ == V4L2_PIX_FMT_NV12 ? " NV12" : " NV21");
        if (has_rate) description_ += " " + std::to_string(double(negotiated.parm.capture.timeperframe.denominator)
            / negotiated.parm.capture.timeperframe.numerator) + " FPS";
        else description_ += " (requested " + std::to_string(fps) + " FPS)";
        if (rotation_ == Rotation::half) description_ += " CW180";
        else if (rotation_ != Rotation::none)
            description_ += " -> " + std::to_string(height_) + "x" + std::to_string(width_) +
                (rotation_ == Rotation::counter_clockwise ? " CCW90" : " CW90");
    } catch (...) { close(); throw; }
}
bool Camera::read(CameraFrame& frame, int timeout_ms) {
    return waitForFrame(timeout_ms) && readFrame(&frame, 0, 0, false);
}
bool Camera::readAnalysis(CameraFrame& frame) { return waitForFrame(0) && readFrame(&frame, 0, 0, true); }
bool Camera::readRaw(RawCameraFrame& frame) { return streaming_ && readFrame(nullptr, 0, 0, true, &frame); }
void Camera::decodeAnalysis(const RawCameraFrame& raw, CameraFrame& frame) {
    convertCameraFrame(raw.bytes.data(), raw.bytes.size(), raw.width, raw.height, raw.stride, raw.format,
        raw.range, raw.matrix, raw.infrared, raw.rotation, frame, FrameUse::paired_analysis);
    frame.monotonic_timestamp_ms = raw.monotonic_timestamp_ms;
}
void CameraFrame::expandInfraredRgba() {
    rgba.resize(gray.size() * 4);
    auto* pixel = rgba.data();
    for (const auto intensity : gray) {
        pixel[0] = pixel[1] = pixel[2] = intensity;
        pixel[3] = 255;
        pixel += 4;
    }
}
void Camera::decodePreview(const RawCameraFrame& raw, CameraFrame& frame) {
    // Prefer RGA for paired previews. A new capture thread retries hardware after reopening.
    thread_local bool use_rga = rgaPreview().available();
    if (use_rga && !raw.infrared && (raw.format == V4L2_PIX_FMT_NV12 || raw.format == V4L2_PIX_FMT_NV21)) {
        const bool swap = raw.rotation == 90 || raw.rotation == 270;
        try {
            rgaPreview().convert(raw.bytes.data(), raw.bytes.size(), -1, raw.width, raw.height, raw.stride,
                raw.format == V4L2_PIX_FMT_NV21, raw.range, raw.matrix,
                swap ? raw.height : raw.width, swap ? raw.width : raw.height, raw.rotation, frame);
            frame.monotonic_timestamp_ms = raw.monotonic_timestamp_ms;
            return;
        } catch (const RgaConversionError& error) {
            use_rga = false;
            std::fprintf(stderr, "[RGA] paired preview using CPU: %s\n", error.message.c_str());
        }
    }
    convertCameraFrame(raw.bytes.data(), raw.bytes.size(), raw.width, raw.height, raw.stride, raw.format,
        raw.range, raw.matrix, raw.infrared, raw.rotation, frame, FrameUse::preview);
    if (raw.infrared) frame.expandInfraredRgba();
    frame.monotonic_timestamp_ms = raw.monotonic_timestamp_ms;
}
bool Camera::readPreview(CameraFrame& frame, int output_width, int output_height, int timeout_ms) {
    return waitForFrame(timeout_ms) && readFrame(&frame, output_width, output_height, false);
}
unsigned Camera::waitForFrames(const Camera& rgb, const Camera& ir, int timeout_ms) {
    pollfd streams[] = {{rgb.fd_, POLLIN, 0}, {ir.fd_, POLLIN, 0}};
    const int count = poll(streams, 2, timeout_ms);
    if (count < 0 && errno == EINTR) return 0;
    if (count < 0) cameraCheck(false, "Wait for RGB/IR cameras");
    if (streams[0].revents & (POLLERR | POLLHUP | POLLNVAL)) throw DemoError{"RGB camera disconnected"};
    if (streams[1].revents & (POLLERR | POLLHUP | POLLNVAL)) throw DemoError{"IR camera disconnected"};
    return (streams[0].revents & POLLIN ? 1u : 0u) | (streams[1].revents & POLLIN ? 2u : 0u);
}
bool Camera::waitForFrame(int timeout_ms) {
    if (!streaming_) return false;
    pollfd descriptor{fd_, POLLIN, 0};
    const int polled = poll(&descriptor, 1, timeout_ms);
    if (polled < 0 && errno == EINTR) return false;
    cameraCheck(polled >= 0 && !(descriptor.revents & (POLLERR | POLLHUP | POLLNVAL)), "Camera disconnected");
    return polled > 0;
}
bool Camera::requestFrameRate(int fps) {
    if (!streaming_ || fps <= 0) return false;
    v4l2_streamparm parameters{}; parameters.type = type_;
    if (request(fd_, VIDIOC_G_PARM, &parameters) < 0 ||
        !(parameters.parm.capture.capability & V4L2_CAP_TIMEPERFRAME)) return false;
    parameters.parm.capture.timeperframe = {1, static_cast<uint32_t>(fps)};
    return request(fd_, VIDIOC_S_PARM, &parameters) == 0;
}
bool Camera::readFrame(CameraFrame* frame, int preview_width, int preview_height, bool analysis_only, RawCameraFrame* raw) {
    const bool multiplanar = type_ == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    v4l2_buffer buffer{}; buffer.type = type_; buffer.memory = V4L2_MEMORY_MMAP;
    v4l2_plane plane{};
    if (multiplanar) { buffer.m.planes = &plane; buffer.length = 1; }
    if (request(fd_, VIDIOC_DQBUF, &buffer) < 0) {
        if (errno == EAGAIN) return false;
        cameraCheck(false, "Read camera buffer");
    }
    // Inference can take longer than one camera interval. Discard queued older
    // buffers and analyze the newest available frame instead of building lag.
    //
    // 推理可能超过一个相机周期；丢弃排队旧缓冲，分析最新帧，避免累积延迟。
    for (size_t i = 1; i < buffers_.size(); ++i) {
        v4l2_buffer newer{}; newer.type = buffer.type; newer.memory = buffer.memory;
        v4l2_plane newer_plane{};
        if (multiplanar) { newer.m.planes = &newer_plane; newer.length = 1; }
        if (request(fd_, VIDIOC_DQBUF, &newer) < 0) {
            if (errno == EAGAIN) break;
            request(fd_, VIDIOC_QBUF, &buffer);
            cameraCheck(false, "Drain camera queue");
        }
        cameraCheck(request(fd_, VIDIOC_QBUF, &buffer) == 0, "Return stale camera frame");
        buffer = newer;
        if (multiplanar) { plane = newer_plane; buffer.m.planes = &plane; }
    }
    require(buffer.index < buffers_.size(), "Camera returned invalid buffer index");
    if (buffer.flags & V4L2_BUF_FLAG_ERROR) {
        cameraCheck(request(fd_, VIDIOC_QBUF, &buffer) == 0, "Return damaged camera frame");
        return false;
    }
    const auto bytesused = multiplanar ? plane.bytesused : buffer.bytesused;
    const auto offset = multiplanar ? plane.data_offset : 0;
    const bool valid_payload = bytesused > offset && bytesused <= buffers_[buffer.index].size;
    if (raw && !valid_payload) {
        cameraCheck(request(fd_, VIDIOC_QBUF, &buffer) == 0, "Return truncated camera frame");
        return false;
    }
    try {
        if (!valid_payload) throw DemoError{"Truncated camera buffer"};
        const auto* pixels = static_cast<const uint8_t*>(buffers_[buffer.index].data) + offset;
        const auto payload = bytesused - offset;
        const int64_t timestamp =
            (buffer.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) == V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC
            ? static_cast<int64_t>(buffer.timestamp.tv_sec) * 1000 + buffer.timestamp.tv_usec / 1000 : 0;
        if (raw) {
            raw->bytes.assign(pixels, pixels + payload);
            raw->width = width_;
            raw->height = height_;
            raw->stride = stride_;
            raw->rotation = static_cast<int>(rotation_);
            raw->format = format_;
            raw->infrared = infrared_;
            raw->range = range_;
            raw->matrix = matrix_;
            raw->monotonic_timestamp_ms = timestamp;
        } else if (!infrared_ && preview_width > 0 && preview_height > 0) {
            require(format_ == V4L2_PIX_FMT_NV12 || format_ == V4L2_PIX_FMT_NV21,
                "RGA preview requires an NV12 or NV21 camera stream");
            rgaPreview().convert(pixels, payload, offset ? -1 : buffers_[buffer.index].dma_fd, width_, height_, stride_,
                format_ == V4L2_PIX_FMT_NV21, range_, matrix_, preview_width, preview_height, static_cast<int>(rotation_), *frame);
        } else {
            convertCameraFrame(pixels, payload, width_, height_, stride_, format_, range_, matrix_,
                infrared_, static_cast<int>(rotation_), *frame,
                (!analysis_only || format_ == V4L2_PIX_FMT_MJPEG) ? FrameUse::preview : FrameUse::analysis);
        }
        if (frame) frame->monotonic_timestamp_ms = timestamp;
    } catch (...) { request(fd_, VIDIOC_QBUF, &buffer); throw; }
    cameraCheck(request(fd_, VIDIOC_QBUF, &buffer) == 0, "Return camera buffer");
    return true;
}
}
