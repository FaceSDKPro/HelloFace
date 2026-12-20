#include "hiface/frame.hpp"
#include <algorithm>
#include <stdexcept>

namespace hiface {
HiFaceYuv420FrameV1 CameraFrame::view() const {
    if (width <= 0 || height <= 0 || (width & 1) || (height & 1)
        || std::max(width, height) > static_cast<int>(HIFACE_MAX_CAMERA_FRAME_LONG_SIDE)
        || std::min(width, height) > static_cast<int>(HIFACE_MAX_CAMERA_FRAME_SHORT_SIDE)
        || (range != HIFACE_YUV_RANGE_VIDEO && range != HIFACE_YUV_RANGE_FULL)
        || (matrix != HIFACE_YUV_MATRIX_BT601 && matrix != HIFACE_YUV_MATRIX_BT709)
        || (rotation_degrees != 0 && rotation_degrees != 90 && rotation_degrees != 180 && rotation_degrees != 270)
        || nv12.size() != static_cast<size_t>(width) * height * 3 / 2)
        throw std::runtime_error("Invalid NV12 frame geometry, size or color specification");
    // NV12 stores interleaved UV: both views use pixel stride 2; V starts one byte after U.
    // Views borrow nv12, which must stay alive for the entire SDK call.
    //
    // NV12 的 UV 交错存储，像素步长均为 2；V 比 U 晚一字节，底层数据须存活至调用结束。
    const size_t y_bytes = static_cast<size_t>(width) * height;
    HiFaceYuv420FrameV1 result{};
    result.struct_size = sizeof(result);
    result.width = width; result.height = height;
    result.rotation_degrees = rotation_degrees;
    result.range = range; result.matrix = matrix;
    result.y = {nv12.data(), y_bytes, width, 1};
    result.u = {nv12.data() + y_bytes, y_bytes / 2, width, 2};
    result.v = {nv12.data() + y_bytes + 1, y_bytes / 2 - 1, width, 2};
    return result;
}

// One NV12 chroma pair serves a 2x2 block. Write directly in display order
// so rotation and mirroring need no second full-frame allocation or copy.
static Image convertPreview(const HiFaceYuv420FrameV1& frame, int rotation, bool mirror) {
    const int width = frame.width, height = frame.height;
    const bool quarter = rotation == 90 || rotation == 270;
    Image out{quarter ? height : width, quarter ? width : height,
              std::vector<uint8_t>(static_cast<size_t>(width) * height * 4)};
    // Destination pixel strides for one step right or down in the input.
    int dx = quarter ? out.width : 1, dy = quarter ? -1 : out.width;
    if (rotation >= 180) { dx = -dx; dy = -dy; }
    if (mirror) { if (quarter) dy = -dy; else dx = -dx; }
    const int origin = (dx < 0 ? (1 - width) * dx : 0) + (dy < 0 ? (1 - height) * dy : 0);
    const bool video = frame.range == HIFACE_YUV_RANGE_VIDEO;
    const bool bt709 = frame.matrix == HIFACE_YUV_MATRIX_BT709;
    const int y_scale = video ? 298 : 256;
    const int rv = video ? (bt709 ? 459 : 409) : (bt709 ? 403 : 359);
    const int gu = video ? (bt709 ? 55 : 100) : (bt709 ? 48 : 88);
    const int gv = video ? (bt709 ? 136 : 208) : (bt709 ? 120 : 183);
    const int bu = video ? (bt709 ? 541 : 516) : (bt709 ? 475 : 454);
    auto channel = [](int value) { return static_cast<uint8_t>(std::clamp((value + 128) >> 8, 0, 255)); };
    for (int y = 0; y < height; y += 2) {
        const auto* uv = frame.u.data + (y / 2) * width;
        for (int x = 0; x < width; x += 2) {
            const int u = int(uv[x]) - 128, v = int(uv[x + 1]) - 128;
            const int blue = bu * u, green = -gu * u - gv * v, red = rv * v;
            for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
                const int luma = y_scale * (int(frame.y.data[(y + j) * width + x + i]) - (video ? 16 : 0));
                auto* pixel = out.rgba.data() + 4 * (origin + (x + i) * dx + (y + j) * dy);
                pixel[0] = channel(luma + blue);
                pixel[1] = channel(luma + green);
                pixel[2] = channel(luma + red);
                pixel[3] = 255;
            }
        }
    }
    return out;
}

std::vector<uint8_t> CameraFrame::previewBgra() const {
    return convertPreview(view(), 0, false).rgba;
}

Image CameraFrame::displayBgra(bool mirror) const {
    return convertPreview(view(), rotation_degrees, mirror);
}
}
