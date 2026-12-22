#include "camera.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif
namespace hiface_linux_demo {
namespace {
// Limit the number of destination rows touched together when transposing portrait frames.
template<class Pixel>
void writePlane(uint8_t* out, int width, int height, int rotation, Pixel pixel) {
    if (rotation == 90 || rotation == 270) {
        constexpr int block = 32;
        for (int left = 0; left < width; left += block) {
            const int right = std::min(left + block, width);
            for (int y = 0; y < height; ++y) {
                const int column = rotation == 90 ? height - 1 - y : y;
                for (int x = left; x < right; ++x) {
                    const int row = rotation == 90 ? x : width - 1 - x;
                    out[row * height + column] = pixel(x, y);
                }
            }
        }
        return;
    }
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const int index = y * width + x;
        out[rotation == 180 ? width * height - 1 - index : index] = pixel(x, y);
    }
}

size_t nv12LumaBytes(const uint8_t* bytes, size_t size, int width, int height, int stride) {
    require(bytes && width >= 2 && height >= 2 && !(width & 1) && !(height & 1)
        && width <= 1920 && height <= 1080 && stride >= width &&
        size >= static_cast<size_t>(stride) * (height + height / 2 - 1) + width, "Invalid NV12/NV21 frame");
    return static_cast<size_t>(stride) * height;
}

uint8_t clip(double value) { return static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 255L)); }
// Expand planar Y/U/V into an RGBA display copy using the frame's declared range and color matrix.
void preview(CameraFrame& frame) {
    const size_t count = static_cast<size_t>(frame.width) * frame.height;
    frame.rgba.resize(count * 4);
    for (int y = 0; y < frame.height; ++y) for (int x = 0; x < frame.width; ++x) {
        const size_t offset = static_cast<size_t>(y) * frame.width + x;
        const size_t chroma = static_cast<size_t>(y / 2) * (frame.width / 2) + x / 2;
        const double luma = frame.range == HIFACE_YUV_RANGE_VIDEO
            ? (frame.i420[offset] - 16) * (255.0 / 219) : frame.i420[offset];
        const double u = (frame.i420[count + chroma] - 128) *
            (frame.range == HIFACE_YUV_RANGE_VIDEO ? 255.0 / 224 : 1);
        const double v = (frame.i420[count * 5 / 4 + chroma] - 128) *
            (frame.range == HIFACE_YUV_RANGE_VIDEO ? 255.0 / 224 : 1);
        const bool bt709 = frame.matrix == HIFACE_YUV_MATRIX_BT709;
        frame.rgba[offset * 4] = clip(luma + (bt709 ? 1.5748 : 1.402) * v);
        frame.rgba[offset * 4 + 1] = clip(luma - (bt709 ? .187324 : .344136) * u - (bt709 ? .468124 : .714136) * v);
        frame.rgba[offset * 4 + 2] = clip(luma + (bt709 ? 1.8556 : 1.772) * u);
        frame.rgba[offset * 4 + 3] = 255;
    }
}
void rotatePlane90(const uint8_t* source, int source_width, int source_height,
                   uint8_t* destination, bool clockwise) {
    for (int source_y = 0; source_y < source_height; ++source_y)
        for (int source_x = 0; source_x < source_width; ++source_x) {
            const int destination_x = clockwise ? source_height - 1 - source_y : source_y;
            const int destination_y = clockwise ? source_x : source_width - 1 - source_x;
            destination[static_cast<size_t>(destination_y) * source_height + destination_x] =
                source[static_cast<size_t>(source_y) * source_width + source_x];
        }
}
void rotateRgba90(const uint8_t* source, int source_width, int source_height,
                  uint8_t* destination, bool clockwise) {
    for (int source_y = 0; source_y < source_height; ++source_y)
        for (int source_x = 0; source_x < source_width; ++source_x) {
            const int destination_x = clockwise ? source_height - 1 - source_y : source_y;
            const int destination_y = clockwise ? source_x : source_width - 1 - source_x;
            std::memcpy(destination + (static_cast<size_t>(destination_y) * source_height + destination_x) * 4,
                source + (static_cast<size_t>(source_y) * source_width + source_x) * 4, 4);
        }
}
// Rotate each populated representation together so SDK coordinates and the preview stay aligned.
void rotateFrame90(CameraFrame& frame, bool clockwise) {
    require(frame.width >= 2 && frame.height >= 2 && !(frame.width & 1) && !(frame.height & 1),
        "Camera rotation requires even dimensions");
    const int source_width = frame.width, source_height = frame.height;
    const size_t count = static_cast<size_t>(source_width) * source_height;
    require(frame.i420.empty() || frame.i420.size() == count * 3 / 2, "Invalid I420 frame for camera rotation");
    require(frame.rgba.empty() || frame.rgba.size() == count * 4, "Invalid RGBA preview for camera rotation");
    require(!frame.i420.empty() || !frame.rgba.empty(), "Empty camera frame for rotation");
    const auto i420_source = std::move(frame.i420);
    const auto rgba_source = std::move(frame.rgba);
    frame.i420.resize(i420_source.size());
    if (!rgba_source.empty()) frame.rgba.resize(rgba_source.size());
    if(!i420_source.empty()) {
        rotatePlane90(i420_source.data(), source_width, source_height, frame.i420.data(), clockwise);
        rotatePlane90(i420_source.data() + count, source_width / 2, source_height / 2,
            frame.i420.data() + count, clockwise);
        rotatePlane90(i420_source.data() + count * 5 / 4, source_width / 2, source_height / 2,
            frame.i420.data() + count * 5 / 4, clockwise);
    }
    if (!rgba_source.empty())
        rotateRgba90(rgba_source.data(), source_width, source_height, frame.rgba.data(), clockwise);
    frame.width = source_height;
    frame.height = source_width;
}
}
HiFaceYuv420FrameV1 CameraFrame::view() const {
    // Packed I420 stores full-size Y followed by quarter-size U and V planes.
    if (width < 2 || height < 2 || (width & 1) || (height & 1)
            || std::max(width, height) > static_cast<int>(HIFACE_MAX_CAMERA_FRAME_LONG_SIDE)
            || std::min(width, height) > static_cast<int>(HIFACE_MAX_CAMERA_FRAME_SHORT_SIDE))
        throw DemoError{"Invalid camera analysis dimensions"};
    const size_t count = static_cast<size_t>(width) * height;
    if (i420.size() < count + count / 2) throw DemoError{"Missing or truncated camera analysis planes"};
    HiFaceYuv420FrameV1 frame{};
    frame.struct_size = sizeof(frame); frame.width = width; frame.height = height;
    frame.y = {i420.data(), count, width, 1};
    frame.u = {i420.data() + count, count / 4, width / 2, 1};
    frame.v = {i420.data() + count * 5 / 4, count / 4, width / 2, 1};
    frame.range = range; frame.matrix = matrix;
    return frame;
}
void infraredFrame(const uint8_t* bytes, size_t size, int width, int height, int stride,
                   bool yuyv, int rotation, CameraFrame& frame) {
    const int pixel_stride = yuyv ? 2 : 1;
    require(bytes && width >= 2 && height >= 2 && !(width & 1) && !(height & 1)
        && width <= 1920 && height <= 1080 && stride >= width * pixel_stride
        && size >= static_cast<size_t>(stride) * (height - 1) + width * pixel_stride,
        "Invalid infrared frame");
    require(rotation >= 0 && rotation <= 270 && rotation % 90 == 0, "Unsupported infrared rotation");
    const bool swap = rotation == 90 || rotation == 270;
    frame.width = swap ? height : width;
    frame.height = swap ? width : height;
    frame.i420.clear();
    frame.rgba.clear();
    frame.gray.resize(static_cast<size_t>(width) * height);
    if (!rotation && !yuyv) {
        for (int y = 0; y < height; ++y)
            std::memcpy(frame.gray.data() + y * width, bytes + static_cast<size_t>(y) * stride, width);
        return;
    }
    writePlane(frame.gray.data(), width, height, rotation, [&](int x, int y) {
        return bytes[static_cast<size_t>(y) * stride + x * pixel_stride];
    });
}
void rotateFrame180(CameraFrame& frame) {
    const size_t count = static_cast<size_t>(frame.width) * frame.height;
    require(frame.width>=2 && frame.height>=2 && !(frame.width&1) && !(frame.height&1) &&
        (frame.i420.empty() || frame.i420.size() == count * 3 / 2) && (frame.rgba.empty() || frame.rgba.size() == count * 4) &&
        (!frame.i420.empty() || !frame.rgba.empty()),
        "Invalid camera frame for rotation");
    if(!frame.i420.empty()) {
        auto y = frame.i420.begin(), u = y + count, v = u + count / 4;
        std::reverse(y, u);std::reverse(u, v);std::reverse(v, frame.i420.end());
    }
    if (!frame.rgba.empty())
        for (size_t i = 0; i < count / 2; ++i)
            std::swap_ranges(frame.rgba.begin() + 4 * i, frame.rgba.begin() + 4 * (i + 1),
                frame.rgba.begin() + 4 * (count - 1 - i));
}
void yuyvFrame(const uint8_t* bytes, size_t size, int width, int height, int stride,
              HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix, CameraFrame& frame, bool make_preview) {
    require(bytes && width >= 2 && height >= 2 && !(width & 1) && !(height & 1)
        && width <= 1920 && height <= 1080 && stride >= width * 2
        && size >= static_cast<size_t>(stride) * (height - 1) + width * 2, "Invalid YUYV frame");
    frame.width = width; frame.height = height; frame.range = range; frame.matrix = matrix;
    frame.x11_bgrx = false;
    const size_t count = static_cast<size_t>(width) * height;
    frame.i420.resize(count * 3 / 2);
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; x += 2) {
        const auto* input = bytes + static_cast<size_t>(y) * stride + x * 2;
        frame.i420[static_cast<size_t>(y) * width + x] = input[0];
        frame.i420[static_cast<size_t>(y) * width + x + 1] = input[2];
        if (!(y & 1)) {
            const size_t uv = static_cast<size_t>(y / 2) * (width / 2) + x / 2;
            frame.i420[count + uv] = (unsigned(input[1]) + input[stride + 1] + 1) / 2;
            frame.i420[count * 5 / 4 + uv] = (unsigned(input[3]) + input[stride + 3] + 1) / 2;
        }
    }
    if (make_preview) preview(frame); else frame.rgba.clear();
}
void nv12Frame(const uint8_t* bytes, size_t size, int width, int height, int stride, bool nv21,
              HiFaceYuvRangeV1 range, HiFaceYuvMatrixV1 matrix, CameraFrame& frame, bool make_preview) {
    const size_t y_bytes = nv12LumaBytes(bytes, size, width, height, stride);
    frame.width = width; frame.height = height; frame.range = range; frame.matrix = matrix;
    frame.x11_bgrx = false;
    const size_t count = static_cast<size_t>(width) * height;
    frame.i420.resize(count * 3 / 2);
    for (int y = 0; y < height; ++y)
        std::memcpy(frame.i420.data() + static_cast<size_t>(y) * width,
            bytes + static_cast<size_t>(y) * stride, width);
    const auto* chroma = bytes + y_bytes;
    for (int y = 0; y < height / 2; ++y) for (int x = 0; x < width; x += 2) {
        const auto* pair = chroma + static_cast<size_t>(y) * stride + x;
        const size_t index = static_cast<size_t>(y) * (width / 2) + x / 2;
        frame.i420[count + index] = pair[nv21 ? 1 : 0];
        frame.i420[count * 5 / 4 + index] = pair[nv21 ? 0 : 1];
    }
    if (make_preview) preview(frame); else frame.rgba.clear();
}
void pairedNv12Preview(const RawCameraFrame& raw, bool nv21, CameraFrame& frame) {
    const auto* y_plane = raw.bytes.data();
    const auto* uv = y_plane + nv12LumaBytes(y_plane, raw.bytes.size(), raw.width, raw.height, raw.stride);
    require(raw.rotation >= 0 && raw.rotation <= 270 && raw.rotation % 90 == 0, "Invalid paired preview rotation");
    const bool swap = raw.rotation == 90 || raw.rotation == 270;
    frame.width = swap ? raw.height : raw.width;
    frame.height = swap ? raw.width : raw.height;
    frame.x11_bgrx = true;
    frame.range = HIFACE_YUV_RANGE_FULL;
    frame.matrix = raw.matrix;
    frame.i420.clear();
    frame.gray.clear();
    frame.rgba.resize(size_t(frame.width) * frame.height * 4);

    // Map the source origin and its two unit steps to the upright destination.
    int origin = 0, dx = 1, dy = frame.width;
    switch (raw.rotation) {
        case 90:  origin = frame.width - 1; dx = frame.width; dy = -1; break;
        case 180: origin = frame.width * frame.height - 1; dx = -1; dy = -frame.width; break;
        case 270: origin = (frame.height - 1) * frame.width; dx = -frame.width; dy = 1; break;
    }
    // Same matrix as preview(), in fixed point. Share one chroma calculation per
    // 2x2 block and write straight into the reusable X11 buffer.
    constexpr int scale = 1 << 13;
    const bool video = raw.range == HIFACE_YUV_RANGE_VIDEO;
    const bool hd = raw.matrix == HIFACE_YUV_MATRIX_BT709;
    const int cy = int(std::lround(scale * (video ? 255.0 / 219 : 1)));
    const int bias = scale / 2 - (video ? 16 * cy : 0);
    const auto chroma = [video](double coefficient) {
        return int(std::lround(coefficient * scale * (video ? 255.0 / 224 : 1)));
    };
    const int bu = chroma(hd ? 1.8556 : 1.772), rv = chroma(hd ? 1.5748 : 1.402);
    const int gu = chroma(hd ? .187324 : .344136), gv = chroma(hd ? .468124 : .714136);
    auto* out = frame.rgba.data();
    const size_t stride = raw.stride;
#if defined(__aarch64__) && defined(__ARM_NEON)
    // Both T92P formats consist of complete 8x8 tiles. Rotate luma in registers
    // and reuse the four chroma samples for each pair of destination rows.
    if (swap && raw.width % 8 == 0 && raw.height % 8 == 0) {
        const bool cw = raw.rotation == 90;
        const uint8x16_t y90 = {56,48,40,32,24,16,8,0, 57,49,41,33,25,17,9,1};
        const uint8x16_t y270 = {7,15,23,31,39,47,55,63, 6,14,22,30,38,46,54,62};
        const uint8x16_t uv90 = {24,24,16,16,8,8,0,0, 25,25,17,17,9,9,1,1};
        const uint8x16_t uv270 = {6,6,14,14,22,22,30,30, 7,7,15,15,23,23,31,31};
        const auto uv_order = veorq_u8(cw ? uv90 : uv270, vdupq_n_u8(nv21));
        const auto load = [stride](const uint8_t* p) {
            return vcombine_u8(vld1_u8(p), vld1_u8(p + stride));
        };
        const auto centered = [](uint8x8_t v) {
            return vreinterpretq_s16_u16(vsubl_u8(v, vdup_n_u8(128)));
        };
        for (int y = 0; y < raw.height; y += 8) for (int x = 0; x < raw.width; x += 8) {
            const auto* y0 = y_plane + y * stride + x;
            const auto* uv0 = uv + y / 2 * stride + x;
            const uint8x16x4_t ys = {{load(y0), load(y0 + 2 * stride), load(y0 + 4 * stride), load(y0 + 6 * stride)}};
            const uint8x16x2_t uvs = {{load(uv0), load(uv0 + 2 * stride)}};
            const int start = cw ? x * frame.width + raw.height - y - 8 : (raw.width - x - 8) * frame.width + y;
            for (int i = 0; i < 8; i += 2) {
                const auto delta = vdupq_n_u8(uint8_t(cw ? i : -i));
                const auto lum = vqtbl4q_u8(ys, vaddq_u8(cw ? y90 : y270, delta));
                const auto chroma_pair = vqtbl2q_u8(uvs, vaddq_u8(uv_order, delta));
                const auto u = centered(vget_low_u8(chroma_pair)), v = centered(vget_high_u8(chroma_pair));
                const auto store = [&](int row, uint8x8_t brightness) {
                    const auto l = vreinterpretq_s16_u16(vmovl_u8(brightness));
                    const auto lo = vmlal_n_s16(vdupq_n_s32(bias), vget_low_s16(l), cy);
                    const auto hi = vmlal_high_n_s16(vdupq_n_s32(bias), l, cy);
                    const auto pack = [](int32x4_t a, int32x4_t b) {
                        return vqmovn_u16(vcombine_u16(vqshrun_n_s32(a, 13), vqshrun_n_s32(b, 13)));
                    };
                    uint8x8x4_t pixels;
                    pixels.val[0] = pack(vmlal_n_s16(lo, vget_low_s16(u), bu), vmlal_high_n_s16(hi, u, bu));
                    pixels.val[1] = pack(vmlsl_n_s16(vmlsl_n_s16(lo, vget_low_s16(u), gu), vget_low_s16(v), gv),
                                         vmlsl_high_n_s16(vmlsl_high_n_s16(hi, u, gu), v, gv));
                    pixels.val[2] = pack(vmlal_n_s16(lo, vget_low_s16(v), rv), vmlal_high_n_s16(hi, v, rv));
                    pixels.val[3] = vdup_n_u8(255);
                    vst4_u8(out + (start + row * frame.width) * 4, pixels);
                };
                store(i, vget_low_u8(lum));
                store(i + 1, vget_high_u8(lum));
            }
        }
        return;
    }
#endif
    const int tile = swap ? 32 : raw.width;
    for (int left = 0; left < raw.width; left += tile) {
        const int right = std::min(left + tile, raw.width);
        for (int y = 0; y < raw.height; y += 2) {
            const auto* top = y_plane + y * stride;
            const auto* row = uv + (y / 2) * stride;
            for (int x = left; x < right; x += 2) {
                const int u = row[x + nv21] - 128, v = row[x + !nv21] - 128;
                const int b = bias + bu * u, g = bias - gu * u - gv * v, r = bias + rv * v;
                const auto put = [&](int pixel, int value) {
                    const int l = value * cy;
                    auto* p = out + pixel * 4;
                    p[0] = uint8_t(std::clamp(l + b, 0, 255 * scale) / scale);
                    p[1] = uint8_t(std::clamp(l + g, 0, 255 * scale) / scale);
                    p[2] = uint8_t(std::clamp(l + r, 0, 255 * scale) / scale);
                    p[3] = 255;
                };
                const int start = origin + x * dx + y * dy;
                put(start, top[x]);
                put(start + dx, top[x + 1]);
                put(start + dy, top[stride + x]);
                put(start + dx + dy, top[stride + x + 1]);
            }
        }
    }
}

void halfNv12Frame(const RawCameraFrame& raw, bool nv21, CameraFrame& frame) {
    const auto* bytes = raw.bytes.data();
    const auto* chroma = bytes + nv12LumaBytes(bytes, raw.bytes.size(), raw.width, raw.height, raw.stride);
    require(raw.width % 4 == 0 && raw.height % 4 == 0 && raw.rotation >= 0 &&
        raw.rotation <= 270 && raw.rotation % 90 == 0, "Invalid paired NV12/NV21 geometry");
    const int width = raw.width / 2, height = raw.height / 2;
    const bool swap = raw.rotation == 90 || raw.rotation == 270;
    frame.width = swap ? height : width;
    frame.height = swap ? width : height;
    frame.range = raw.range;
    frame.matrix = raw.matrix;
    frame.x11_bgrx = false;
    frame.rgba.clear();
    const int count = width * height;
    frame.i420.resize(count * 3 / 2);
    // Average the same 2x2 blocks as planar I420, directly into the final upright planes.
    const auto reduce = [&](const uint8_t* source, int step, int w, int h, uint8_t* dest) {
        writePlane(dest, w, h, raw.rotation, [&](int x, int y) {
            const auto* top = source + static_cast<size_t>(2 * y) * raw.stride + 2 * x * step;
            const auto* bottom = top + raw.stride;
            return (top[0] + top[step] + bottom[0] + bottom[step] + 2) / 4;
        });
    };
    reduce(bytes, 1, width, height, frame.i420.data());
    reduce(chroma + (nv21 ? 1 : 0), 2, width / 2, height / 2, frame.i420.data() + count);
    reduce(chroma + (nv21 ? 0 : 1), 2, width / 2, height / 2, frame.i420.data() + count * 5 / 4);
}
void rgbaFrame(const Image& image, CameraFrame& frame, bool make_preview) {
    const int width = image.width, height = image.height;
    require(width >= 2 && height >= 2 && width <= 1920 && height <= 1080 && !(width & 1) && !(height & 1)
        && image.rgba.size() == static_cast<size_t>(width) * height * 4, "Unsupported camera image size");
    frame.width = width; frame.height = height; frame.x11_bgrx = false;
    frame.range = HIFACE_YUV_RANGE_FULL; frame.matrix = HIFACE_YUV_MATRIX_BT601;
    if (make_preview) frame.rgba = image.rgba; else frame.rgba.clear();
    const size_t count = static_cast<size_t>(width) * height;
    frame.i420.resize(count * 3 / 2);
    for (int y = 0; y < height; y += 2) for (int x = 0; x < width; x += 2) {
        double us = 0, vs = 0;
        for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx) {
            const size_t index = static_cast<size_t>(y + dy) * width + x + dx;
            const auto* pixel = image.rgba.data() + index * 4;
            const double r = pixel[0], g = pixel[1], b = pixel[2];
            frame.i420[index] = clip(.299 * r + .587 * g + .114 * b);
            us += -.168736 * r - .331264 * g + .5 * b + 128;
            vs += .5 * r - .418688 * g - .081312 * b + 128;
        }
        const size_t index = static_cast<size_t>(y / 2) * (width / 2) + x / 2;
        frame.i420[count + index] = clip(us / 4);
        frame.i420[count * 5 / 4 + index] = clip(vs / 4);
    }
}
void rotateFrameCounterClockwise(CameraFrame& frame) {
    rotateFrame90(frame, false);
}
void rotateFrameClockwise(CameraFrame& frame) {
    rotateFrame90(frame, true);
}
}
