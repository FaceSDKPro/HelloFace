#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace demo_zoom {
// A crop cannot show more than the entire captured frame.
inline constexpr int minimum = 100, maximum = 200;

// Centered crop in capture pixels for the preview and analysis frames.
struct Crop {
    int x, y, width, height;
};

inline Crop centered(int width, int height, int percent) {
    const int ratio = std::clamp(percent, minimum, maximum);
    if (ratio == minimum) return {0, 0, width, height};
    const int cropped_width = std::max(2, (width * minimum / ratio) & ~1);
    const int cropped_height = std::max(2, (height * minimum / ratio) & ~1);
    // Even offsets keep YUV 4:2:0 chroma samples aligned with luma.
    return {((width - cropped_width) / 2) & ~1, ((height - cropped_height) / 2) & ~1,
        cropped_width, cropped_height};
}

inline void compactPlane(uint8_t* destination, const uint8_t* first_row,
    int source_stride, int row_bytes, int rows) {
    for (int row = 0; row < rows; ++row) {
        std::memmove(destination + static_cast<std::size_t>(row) * row_bytes,
            first_row + static_cast<std::size_t>(row) * source_stride, static_cast<std::size_t>(row_bytes));
    }
}

inline void compactYuv420(uint8_t* pixels, int width, int height, Crop crop, bool interleaved_chroma) {
    const auto source_luma = static_cast<std::size_t>(width) * height;
    const auto target_luma = static_cast<std::size_t>(crop.width) * crop.height;
    const auto y = static_cast<std::size_t>(crop.y);
    compactPlane(pixels, pixels + y * width + crop.x, width, crop.width, crop.height);
    const int planes = interleaved_chroma ? 1 : 2;
    const auto offset = (y / 2) * (width / planes) + crop.x / planes;
    for (int plane = 0; plane < planes; ++plane) {
        compactPlane(pixels + target_luma + plane * (target_luma / (2 * planes)),
            pixels + source_luma + plane * (source_luma / (2 * planes)) + offset,
            width / planes, crop.width / planes, crop.height / 2);
    }
}
}
