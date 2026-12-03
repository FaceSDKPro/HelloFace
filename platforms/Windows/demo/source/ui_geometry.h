#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace hiface_demo {
// Device-pixel geometry shared by drawing, pointer hit testing and scrolling.
// Keeping this independent of HWND also allows layout regressions to run on the host.
//
// 绘制、指针命中测试和滚动共用设备像素几何；独立于 HWND，便于在宿主执行布局回归。
struct UiRect {
    int left = 0, top = 0, right = 0, bottom = 0;
    int width() const { return std::max(0, right - left); }
    int height() const { return std::max(0, bottom - top); }
    bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// Expand both sides by the same rounded number of preview pixels.
inline std::pair<int, int> cameraSearchHorizontalBounds(double face_x, double face_width, int source_width,
                                                        int preview_width, double scale, bool mirror) {
    const double left = mirror ? source_width - face_x - face_width : face_x;
    const int padding = std::lround(face_width * scale / 10.0);
    const int start = std::clamp(int(std::lround(left * scale)) - padding, 0, preview_width);
    const int end = std::clamp(int(std::lround((left + face_width) * scale)) + padding, 0, preview_width);
    return {start, end};
}
// Action-selection state controlling recognition-card challenge rows and helper text; geometry uses
// logical pixels before DPI scaling.
//
// 控制识别卡片动作行及说明文字的动作选择状态，几何在 DPI 缩放前使用逻辑像素。
enum class RecognitionActions { Disabled, Selected, Empty };

// Logical rectangles for one verification/liveness options card, including reference strip and action
// controls.
//
// 单张验证/活体选项卡的逻辑矩形，含基准列表及动作控件。
struct RecognitionCardLayout {
    static constexpr int tile_width = 104, tile_step = 112;
    UiRect bounds, title, passive, action_toggle, choices[4], hint;
    UiRect start, album_reference, add_reference, reference_help, strip, strip_scroll;

    RecognitionCardLayout(int x, int y, int width, bool verification, RecognitionActions actions, bool has_references = false) {
        const int left = x + 16, right = x + width - 16;
        double row = y + 12;
        auto place = [&](int height, int gap) {
            // Round at placement so that small gaps accumulate across the card.
            const int top = static_cast<int>(std::lround(row));
            const UiRect area{left, top, right, top + height};
            row += height + gap * 1.1;
            return area;
        };
        title = place(32, verification ? 9 : 2);
        passive = place(verification ? 42 : 60, 4);
        action_toggle = place(42, 6);
        if (actions != RecognitionActions::Disabled) {
            const auto choice_row = place(42, 8);
            constexpr int gap = 8;
            const int available = choice_row.width() - 3 * gap;
            for (int i = 0; i < 4; ++i) {
                choices[i] = {left + i * available / 4 + i * gap, choice_row.top,
                    left + (i + 1) * available / 4 + i * gap, choice_row.bottom};
            }
        }
        if (actions != RecognitionActions::Selected) hint = place(42, 10);
        if (verification) {
            reference_help = place(36, 4);
            if (has_references) {
                strip = place(112, 4);
                strip_scroll = place(20, 6);
            }
            const auto sources = place(38, 0);
            const int middle = left + sources.width() / 2;
            album_reference = {left, sources.top, middle - 8, sources.bottom};
            add_reference = {middle + 8, sources.top, right, sources.bottom};
        } else {
            start = place(46, 0);
        }
        bounds = {x, y, x + width, static_cast<int>(std::lround(row)) + (verification ? 6 : 14)};
    }
};

// Scrollable recognition-page geometry combining verification, liveness, and optional inline-result
// cards.
//
// 组合验证、活体及可选行内结果卡片的可滚动识别页几何。
struct RecognitionLayout {
    UiRect viewport, scrollbar, result, result_summary, result_frame;
    RecognitionCardLayout verification{0, 0, 240, true, RecognitionActions::Disabled};
    RecognitionCardLayout liveness{0, 0, 240, false, RecognitionActions::Disabled};
    int content_height = 0;
    RecognitionLayout(int width, int height, bool has_result, RecognitionActions verify_actions, RecognitionActions live_actions,
        bool has_references, int scroll = 0, int image_width = 0, int image_height = 0, int summary_height = 72) {
        constexpr int gap = 12;
        const int result_height = std::max(summary_height, image_width > 0 && image_height > 0 ? 146 : 72);
        viewport = {12, 72, width - 12, std::max(73, height - 54)};
        const bool wide = width >= 900;
        const int verify_height = RecognitionCardLayout(0, 0, 240, true, verify_actions, has_references).bounds.height();
        const int live_height = RecognitionCardLayout(0, 0, 240, false, live_actions).bounds.height();
        const int cards_height = wide ? std::max(verify_height, live_height) : verify_height + gap + live_height;
        content_height = cards_height + (has_result ? gap + result_height : 0);
        if (content_height > viewport.height()) {
            scrollbar = {viewport.right - 20, viewport.top, viewport.right, viewport.bottom};
            viewport.right = scrollbar.left - 8;
        }
        const int card_width = wide ? (viewport.width() - gap) / 2 : viewport.width();
        const int top = viewport.top - clampScroll(scroll);
        verification = {viewport.left, top, card_width, true, verify_actions, has_references};
        liveness = {wide ? verification.bounds.right + gap : viewport.left,
            wide ? top : verification.bounds.bottom + gap, card_width, false, live_actions};
        if (has_result) {
            result = {viewport.left, top + cards_height + gap, viewport.right, top + content_height};
            constexpr int preview_width = 160, preview_height = 120, min_text_width = 152;
            const int left = result.left + 16;
            int text_right = result.right - 16;
            const int available = result.right - left - gap - min_text_width;
            if (image_width > 0 && image_height > 0 && available > result_height / 2) {
                double scale = std::min(double(preview_width) / image_width, double(preview_height) / image_height);
                // Reserve space for the fitted image and its right gap, which equals the vertical gap.
                const double width_minus_half_height = image_width - image_height / 2.0;
                if (width_minus_half_height > 0)
                    scale = std::min(scale, (available - result_height / 2) / width_minus_half_height);
                const int frame_width = static_cast<int>(image_width * scale);
                const int frame_height = static_cast<int>(image_height * scale);
                if (frame_width > 0 && frame_height > 0) {
                    const int inset = (result_height - frame_height) / 2;
                    const int right = result.right - inset;
                    const int frame_top = result.top + inset;
                    result_frame = {right - frame_width, frame_top, right, frame_top + frame_height};
                    text_right = result_frame.left - gap;
                }
            }
            result_summary = {left, result.top + 14, text_right, result.bottom - 14};
        }
    }
    int clampScroll(int scroll) const { return std::clamp(scroll, 0, std::max(0, content_height - viewport.height())); }
    UiRect visible(UiRect bounds) const {
        return {std::max(bounds.left, viewport.left), std::max(bounds.top, viewport.top),
            std::min(bounds.right, viewport.right), std::min(bounds.bottom, viewport.bottom)};
    }
};

// Reference-strip gesture state distinguishing horizontal drags from taps and computing the next visible
// offset.
//
// 区分基准条水平拖动与点击并计算下一显示偏移的手势状态。
struct ReferenceSwipe {
    int x, y, offset;
    bool moved = false, horizontal = false;

    int update(int current_x, int current_y, int drag_threshold, int tile_width) {
        const int dx = current_x - x, dy = current_y - y;
        if (!moved && (std::abs(dx) >= drag_threshold || std::abs(dy) >= drag_threshold)) {
            moved = true;
            horizontal = std::abs(dx) > std::abs(dy);
        }
        if (!horizontal) return offset;
        const int steps = (std::abs(dx) + tile_width / 2) / tile_width;
        return offset + (dx < 0 ? steps : -steps);
    }
};

// Fitted image rectangle and scale shared by photo drawing and hit testing.
//
// 照片绘制与命中测试共用的适配后图像矩形及缩放值。
struct ImageFit {
    int x = 0, y = 0, width = 0, height = 0;
    double scale = 0;
};
// DPI-aware two-photo slot/error geometry with hit testing for the selected slot.
//
// 适配 DPI 的双图片槽位/错误区域几何，提供槽位命中测试。
struct ComparisonLayout {
    UiRect slots[2], errors[2];
    ComparisonLayout(const UiRect& area, int dpi = 96) {
        const int gap = 16 * dpi / 96, caption = 52 * dpi / 96;
        const int side = std::max(1,std::min((area.width()-gap)/2,area.height()-caption));
        const int left = area.left + std::max(0,(area.width()-side*2-gap)/2);
        const int top = area.top + std::max(0,(area.height()-side-caption)/2);
        for(int i=0;i<2;++i){
            slots[i]={left+i*(side+gap),top,left+i*(side+gap)+side,top+side};
            errors[i]={slots[i].left,slots[i].bottom+4*dpi/96,slots[i].right,slots[i].bottom+caption};
        }
    }
    int slotAt(int x,int y) const { for(int i=0;i<2;++i)if(slots[i].contains(x,y))return i;return -1; }
};
inline ImageFit fitImage(int width, int height, const UiRect& area) {
    ImageFit fit;
    if (width < 1 || height < 1 || !area.width() || !area.height()) return fit;
    fit.scale = std::min(double(area.width()) / width, double(area.height()) / height);
    fit.width = static_cast<int>(width * fit.scale); fit.height = static_cast<int>(height * fit.scale);
    fit.x = area.left + (area.width() - fit.width) / 2; fit.y = area.top + (area.height() - fit.height) / 2;
    return fit;
}
inline UiRect cameraViewfinder(UiRect stage, int inset, int width, int height) {
    inset = std::max(0, std::min({inset, (stage.width() - 1) / 2, (stage.height() - 1) / 2}));
    const auto fit = fitImage(width, height,
        {stage.left + inset, stage.top + inset, stage.right - inset, stage.bottom - inset});
    return {fit.x, fit.y, fit.x + fit.width, fit.y + fit.height};
}
// Responsive photo-search layout choosing sidebar or stacked details and thumbnail-strip regions.
//
// 按尺寸选择侧栏或纵向资料/缩略图区域的响应式图片搜索布局。
struct PhotoLayout {
    UiRect client, photo, details, strip;
    int dpi = 96;
    bool sidebar = false;
    PhotoLayout(int width, int height, int count, bool notice, int scale = 96,bool prefer_sidebar=false) : client{0,0,width,height}, dpi(scale) {
        sidebar=prefer_sidebar||(width>=px(700)&&height>=px(340));
        if(sidebar){
            const int panel=(count||notice)?std::min(px(280),width/3):0;
            const int right=width-px(12),left=right-panel;
            photo={px(12),px(64),panel?left-px(12):right,height-px(12)};
            details={left,px(64),right,panel?std::min(height-px(12),px(176)):px(64)};
            strip={left,details.bottom+px(8),right,count?height-px(12):details.bottom+px(8)};
        }else{
            const int strip_height=count?px(height>=px(460)?140:height>=px(340)?116:96):0;
            const int detail_height=count?px(height>=px(400)?82:64):notice?px(64):0;
            strip={0,height-strip_height,width,height};
            details={px(12),strip.top-detail_height,std::max(px(12),width-px(12)),strip.top-px(8)};
            const int top=px(height>=px(280)?64:48);
            photo={px(12),top,std::max(px(12),width-px(12)),std::max(top,strip.top-detail_height-px(12))};
        }
    }
    int px(int value) const { return static_cast<int>((int64_t(value)*dpi+48)/96); }
    int viewport() const { return std::max(1,sidebar?strip.height()-px(12):client.width()-px(24)); }
    int content(int count) const { return count?(count-1)*px(sidebar?96:146)+px(sidebar?88:138):0; }
    int clampScroll(int position,int count) const { return std::clamp(position,0,std::max(0,content(count)-viewport())); }
    UiRect tile(int index,int scroll) const {
        if(sidebar){const int top=strip.top+px(6)+index*px(96)-scroll;return {strip.left+px(8),top,strip.right-px(8),top+px(88)};}
        const int left=px(12)+index*px(146)-scroll;return {left,strip.top+px(6),left+px(138),strip.bottom-px(6)};
    }
    int tileAt(int x,int y,int count,int scroll) const {
        if(!client.contains(x,y)||!strip.contains(x,y))return -1;
        for(int i=0;i<count;++i)if(tile(i,scroll).contains(x,y))return i;
        return -1;
    }
    int reveal(int index,int scroll,int count) const {
        const auto area=tile(index,0);
        const int first=sidebar?area.top-strip.top-px(6):area.left-px(12);
        const int last=sidebar?area.bottom-strip.top-px(6):area.right-px(12);
        if(first<scroll)scroll=first;else if(last>scroll+viewport())scroll=last-viewport();
        return clampScroll(scroll,count);
    }
};
// Home-card grid geometry and bounded scroll offsets derived from client size and feature count.
//
// 根据客户区大小及功能数量生成的首页卡片网格几何及受限滚动偏移。
struct HomeLayout {
    UiRect viewport;
    int count,columns,rows,card_height,step;
    HomeLayout(int width,int height,int entries) : viewport{32,112,width-32,std::max(112,height-88)},count(entries),columns(width>=1080?4:2),rows((entries+columns-1)/columns) {
        card_height=std::clamp((viewport.height()-16*(rows-1))/std::max(1,rows),84,148);step=card_height+16;
    }
    int content()const{return rows?rows*step-16:0;}
    int clampScroll(int scroll)const{return std::clamp(scroll,0,std::max(0,content()-viewport.height()));}
    UiRect card(int index,int scroll)const{
        const int width=(viewport.width()-16*(columns-1))/columns;
        const int left=viewport.left+(index%columns)*(width+16);
        const int top=viewport.top+std::max(0,(viewport.height()-content())/2)+(index/columns)*step-clampScroll(scroll);
        return {left,top,left+width,top+card_height};
    }
    UiRect visible(int index,int scroll)const{auto r=card(index,scroll);r.top=std::max(r.top,viewport.top);r.bottom=std::max(r.top,std::min(r.bottom,viewport.bottom));return r;}
    int reveal(int index,int scroll)const{const auto r=card(index,0);if(r.top-scroll<viewport.top)scroll=r.top-viewport.top;else if(r.bottom-scroll>viewport.bottom)scroll=r.bottom-viewport.bottom;return clampScroll(scroll);}
};
// Width/height result used when normalizing available display size to landscape layout.
//
// 将可用显示大小归一到横向布局时使用的宽/高结果。
struct LandscapeSize{int width,height;};
inline LandscapeSize landscapeSize(int width,int height,int available_width,int available_height){
    const int max_width=std::max(1,available_width),max_height=std::max(1,available_height);
    const int minimum_width=std::min(960,max_width),minimum_height=std::min({600,max_height,std::max(1,max_width*2/3)});
    width=std::clamp(width,minimum_width,max_width);
    height=std::clamp(height,std::min(minimum_height,std::max(1,width*2/3)),std::min(max_height,std::max(1,width*2/3)));
    return {width,height};
}
// Toolbar controls wrap as a unit; native combobox popup height is independent.
//
// 工具栏控件整体换行；原生组合框弹出列表的高度独立处理。
struct ToolbarLayout {
    int left, right, x, y;
    ToolbarLayout(int start, int end, int top) : left(start), right(end), x(start), y(top) {}
    UiRect place(int width) {
        if (x > left && x + width > right) { x = left; y += 42; }
        UiRect area{x, y, std::min(right, x + width), y + 34}; x += width + 8; return area;
    }
};
}
