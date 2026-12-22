#pragma once
#include "hiface/error.hpp"
#include <cstdint>
#include <array>
#include <vector>

namespace hiface {
using Feature = std::array<float, HIFACE_FACE_FEATURE_DIMENSION>;
struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};
struct CameraFrame {
    int width = 0, height = 0;
    HiFaceYuvRangeV1 range = HIFACE_YUV_RANGE_VIDEO;
    HiFaceYuvMatrixV1 matrix = HIFACE_YUV_MATRIX_BT601;
    std::vector<uint8_t> nv12;
    int rotation_degrees = 0;
    HiFaceYuv420FrameV1 view() const;

    /// 按需取当前整帧的独立 RGBA，原分辨率、已旋转、未镜像，坐标与检测一致。
    Image toRgba() const {
        const auto input = view();
        Image image;
        image.rgba.resize(static_cast<size_t>(input.width) * input.height * 4);
        uint32_t w = 0, h = 0;
        check(hiface_yuv420_to_rgba_v1(&input, image.rgba.data(), image.rgba.size(), &w, &h),
              "convert input frame");
        image.width = static_cast<int>(w);
        image.height = static_cast<int>(h);
        return image;
    }

    /// 按需编码原分辨率整帧 JPEG，质量为 1..100。
    std::vector<uint8_t> toJpeg(int quality) const {
        const auto input = view();
        std::vector<uint8_t> output;
        check(hiface_yuv420_to_jpeg_v1(&input, quality,
                [](const uint8_t* jpeg, size_t size, uint32_t, uint32_t, void* context) -> int32_t {
            try {
                static_cast<std::vector<uint8_t>*>(context)->assign(jpeg, jpeg + size);
                return 1;
            } catch (...) { return 0; }
        }, &output), "encode input frame");
        return output;
    }

    // Display conversion only. Enrollment and inference use the Core YUV path.
    //
    // 仅供显示转换；录入与推理使用 Core 的 YUV 路径。
    std::vector<uint8_t> previewBgra() const;
    Image displayBgra(bool mirror) const;
};
}
