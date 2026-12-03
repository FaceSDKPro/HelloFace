#pragma once
#include "sdk_helpers.h"
#include <string>
#include <vector>
namespace hiface_linux_demo {
struct CameraDevice {
    std::string id, name, path;
};
struct CameraFrame {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba, i420;
    std::vector<uint8_t> gray; // Only populated by an explicitly opened IR stream.
    int64_t monotonic_timestamp_ms = 0; // Zero if the V4L2 driver did not supply a monotonic timestamp.
    HiFaceYuvRangeV1 range = HIFACE_YUV_RANGE_VIDEO;
    HiFaceYuvMatrixV1 matrix = HIFACE_YUV_MATRIX_BT601;
    // Rockchip's BGRX byte order matches the little-endian X11 0x00RRGGBB
    // visual and can be uploaded without a per-pixel CPU channel swap.
    //
    // Rockchip BGRX 字节序与小端 X11 的 0x00RRGGBB 视觉格式一致，可直接上传而无需 CPU 逐像素交换通道。
    bool x11_bgrx = false;
    // Create a borrowed SDK frame view over this CameraFrame's vectors for a synchronous call. Keep the
    // CameraFrame alive and its buffers unchanged until the SDK returns; the view does not extend storage
    // lifetime.
    //
    // 基于当前 CameraFrame 的向量创建借用的 SDK 帧视图，用于同步调用；SDK 返回前须保持对象存活且缓冲不变，视图本身不延长存储寿命。
    HiFaceYuv420FrameV1 view() const;
    void expandInfraredRgba();
};
// Owns a copy of one V4L2 payload. It stays valid after the MMAP buffer is requeued.
struct RawCameraFrame {
    std::vector<uint8_t> bytes;
    int width = 0, height = 0, stride = 0, rotation = 0;
    uint32_t format = 0;
    bool infrared = false;
    HiFaceYuvRangeV1 range = HIFACE_YUV_RANGE_VIDEO;
    HiFaceYuvMatrixV1 matrix = HIFACE_YUV_MATRIX_BT601;
    int64_t monotonic_timestamp_ms = 0;
};
// Pixel adapters only; all face analysis and flow decisions remain in Core.
//
// 仅适配像素；所有人脸分析和流程判定仍由 Core 完成。
void yuyvFrame(const uint8_t* bytes, size_t size, int width, int height, int stride,
              HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix, CameraFrame& output,
              bool make_preview = true);
void nv12Frame(const uint8_t* bytes, size_t size, int width, int height, int stride, bool nv21,
              HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix, CameraFrame& output,
              bool make_preview = true);
void rgbaFrame(const Image& image, CameraFrame& output, bool make_preview = true);
void rotateFrameCounterClockwise(CameraFrame& frame);
void rotateFrameClockwise(CameraFrame& frame);
void rotateFrame180(CameraFrame& frame);
void infraredFrame(const uint8_t* bytes, size_t size, int width, int height, int stride,
                   bool yuyv, int rotation, CameraFrame& frame);
enum class RgbIrCameraRole { rgb, infrared };
// Owner of one V4L2 stream and its MMAP buffers, used by the capture thread. Expose owned raw/decoded
// frames for downstream work; preview conversion and SDK analysis stay separate. Clear imaging is
// required; face search recommends wide dynamic range above 105 dB.
//
// 采集线程使用的单路 V4L2 流及 MMAP 缓冲持有者；向下游交付独立原始/解码帧，预览转换与 SDK 分析分离。相机须清晰成像，人脸搜索建议宽动态大于 105 dB。
class Camera {
public:
    Camera() = default;
    ~Camera();
    Camera(const Camera&) = delete;
    Camera& operator=(const Camera&) = delete;
    void open(const std::string& device, int width = 640, int height = 360, int fps = 30, bool prefer_mjpeg = false, int rotation = -1);
    // Configured streams pass degrees. A negative value keeps the CLI rotation environment variables.
    void openRgbIr(const std::string& device, RgbIrCameraRole role, int rotation);
    static void verifyDistinct(const Camera& rgb, const Camera& ir);
    // Stop streaming and release the camera's V4L2/MMAP resources on its owner thread. RawCameraFrame and
    // decoded CameraFrame objects already copied out of driver buffers retain their own storage.
    //
    // 在持有线程停止流并释放 V4L2/MMAP 资源；此前已从驱动复制出的 RawCameraFrame 及已解码 CameraFrame 继续持有独立存储。
    void close() noexcept;
    bool read(CameraFrame& frame, int timeout_ms = 0);
    bool readAnalysis(CameraFrame& frame);
    // Copy one V4L2 payload into owned bytes before requeueing its MMAP buffer. This separates device
    // capture from later preview/analysis decoding; callers must use only a successfully returned frame.
    //
    // 归还 MMAP 缓冲前，将一份 V4L2 负载复制到独立字节存储；设备采集与后续预览/分析解码由此分离，调用方仅可使用成功返回的帧。
    bool readRaw(RawCameraFrame& frame);
    // Decode an owned raw payload into SDK analysis pixels without accessing the live V4L2 handle. The raw
    // payload must remain available for this synchronous conversion; output owns its decoded buffers.
    //
    // 不访问实时 V4L2 句柄地，将独立原始负载解码为 SDK 分析像素；同步转换期间保留原始负载，output 独立持有解码缓冲。
    static void decodeAnalysis(const RawCameraFrame& frame, CameraFrame& output);
    static void decodePreview(const RawCameraFrame& frame, CameraFrame& output);
    static unsigned waitForFrames(const Camera& rgb, const Camera& ir, int timeout_ms); // Bit 0 RGB, bit 1 IR.
    // Convert a native NV12/NV21 frame directly into the final X11 BGRX
    // preview size with Rockchip RGA. Recognition uses readAnalysis().
    //
    // 使用 Rockchip RGA 将原生 NV12/NV21 帧直接转换成最终 X11 BGRX 预览尺寸；识别仍使用 readAnalysis()。
    bool readPreview(CameraFrame& frame, int output_width, int output_height, int timeout_ms = 0);
    const std::string& description() const { return description_; }
    bool ready() const { return streaming_; }
    bool requestFrameRate(int fps); // Best effort, without restarting the stream.
private:
    enum class Rotation { none = 0, clockwise = 90, half = 180, counter_clockwise = 270 };
    struct Buffer { void* data; size_t size; int dma_fd = -1; };
    int fd_ = -1, width_ = 0, height_ = 0, stride_ = 0, type_ = 0;
    uint32_t format_ = 0;
    bool streaming_ = false, infrared_ = false;
    Rotation rotation_ = Rotation::none;
    HiFaceYuvRangeV1 range_ = HIFACE_YUV_RANGE_VIDEO;
    HiFaceYuvMatrixV1 matrix_ = HIFACE_YUV_MATRIX_BT601;
    std::vector<Buffer> buffers_;
    std::string description_;
    void openStream(const std::string& device, int width, int height, int fps, bool prefer_mjpeg, bool infrared,
                    int rotation = -1);
    bool waitForFrame(int timeout_ms);
    bool readFrame(CameraFrame* frame, int preview_width, int preview_height, bool analysis_only,
                   RawCameraFrame* raw = nullptr);
};
}
