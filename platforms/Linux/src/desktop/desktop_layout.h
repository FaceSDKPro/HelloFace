#pragma once
#include "scene.h"
#include <algorithm>
#include <cmath>

namespace hiface_linux_demo {
// Paint and hit-testing sample the same pixel centres, including fractional DPI scales.
//
// 绘制和命中测试使用相同像素中心，避免小数倍 DPI 下边界点击偏移。
struct ScaledDisplayTransform {
    DisplayTransform scene;
    double scale = 1;
    std::array<double,9> inverseMatrix() const {
        const auto source=scene.inverseMatrix();std::array<double,9> result{};
        for(int i=0;i<9;++i)result[i]=source[i]/(i%3<2?scale:1);
        return result;
    }
    std::pair<int,int> logicalPoint(int x,int y) const {
        const auto m=inverseMatrix();
        return {int(std::floor(m[0]*(x+.5)+m[1]*(y+.5)+m[2])),
                int(std::floor(m[3]*(x+.5)+m[4]*(y+.5)+m[5]))};
    }
};
// Normalized display dimensions used by desktop/embedded layout decisions.
//
// 桌面/嵌入式布局判断使用的归一化显示尺寸。
struct DesktopSize { int width, height; };
inline DesktopSize landscapeSize(int width, int height, int available_width, int available_height, double scale = 1) {
    const int max_width = std::max(1, available_width), max_height = std::max(1, available_height);
    width = std::clamp(width, std::min(int(960 * scale), max_width), max_width);
    const int limit = std::min(max_height, std::max(1, width * 2 / 3));
    height = std::clamp(height, std::min(int(600 * scale), limit), limit);
    return {width, height};
}
// Responsive home-grid geometry with embedded single-column mode and bounded scroll positions.
//
// 包含嵌入式单列模式及受限滚动位置的响应式首页网格几何。
struct HomeLayout {
    static constexpr int gap = 14;
    Rect viewport;
    int columns, rows, step, card_height;
    HomeLayout(int width, int height, int entries, bool embedded = false)
        : columns(embedded || width < 720 ? 1 : width < 1080 ? 2 : 3), rows((entries + columns - 1) / columns) {
        const int margin = embedded ? 20 : 28;
        const int content_width = std::clamp(width - 2 * margin, 1, embedded ? 680 : 1160);
        viewport = {(width - content_width) / 2, 112, content_width, std::max(1, height - 190)};
        // Leave room for wrapped descriptions on narrow cards.
        const int card_width = (content_width - gap * (columns - 1)) / columns;
        const int minimum_height = card_width < 320 ? 132 : card_width < 400 ? 96 : 76;
        card_height = embedded ? minimum_height : std::clamp((viewport.h - gap * (rows - 1)) / rows, minimum_height, 184);
        step = card_height + gap;
    }
    int maxScroll() const { return std::max(0, rows * step - gap - viewport.h); }
    Rect card(int index, int scroll) const {
        const int usable_width = viewport.w - gap * (columns - 1);
        const int column = index % columns;
        const int left = column * usable_width / columns;
        const int right = (column + 1) * usable_width / columns;
        const int offset = columns == 1 ? 0 : std::clamp((viewport.h - rows * step + gap) / 3, 0, 72);
        return {viewport.x + left + column * gap, viewport.y + offset + (index / columns) * step - scroll,
                right - left, card_height};
    }
    int reveal(int index, int scroll) const {
        const Rect tile = card(index, 0);
        const int top = tile.y - viewport.y;
        const int bottom = top + std::min(tile.h, viewport.h);
        return std::clamp(std::clamp(scroll, bottom - viewport.h, top), 0, maxScroll());
    }
};
}
