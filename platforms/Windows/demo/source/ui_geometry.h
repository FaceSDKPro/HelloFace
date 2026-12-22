#pragma once
#include <algorithm>
#include <array>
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

// Precision wheels can send a fraction of a 120-unit detent. Keep the remainder for this view.
struct WheelMotion {
    int remainder = 0;
    int travel(int delta, int distance) {
        const int64_t total = int64_t(delta) * distance + remainder;
        remainder = static_cast<int>(total % 120);
        return static_cast<int>(total / 120);
    }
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
    UiRect bounds, title, passive, action_toggle, choices[4], hint, record_video, video_hint;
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
        title = place(36, verification ? 9 : 2);
        passive = place(verification ? 44 : 72, 4);
        action_toggle = place(44, 6);
        if (actions != RecognitionActions::Disabled) {
            const int columns = right-left >= 504 ? 4 : 2;
            const auto choice_row = place(columns==4 ? 42 : 92, 8);
            constexpr int gap = 8;
            const int available = choice_row.width() - (columns-1)*gap;
            for (int i = 0; i < 4; ++i) {
                const int column=i%columns, top=choice_row.top+(i/columns)*50;
                choices[i] = {left+column*available/columns+column*gap,top,
                    left+(column+1)*available/columns+column*gap,top+42};
            }
        }
        if (actions != RecognitionActions::Selected) hint = place(52, 10);
        record_video = place(44, 0);
        video_hint = place(right - left < 310 ? 62 : 44, 8);
        if (verification) {
            reference_help = place(has_references ? 52 : 32, 4);
            if (has_references) {
                strip = place(112, 4);
                strip_scroll = place(20, 6);
            }
            const auto sources = place(44, 0);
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
        const int inset=std::max(24,(width-1120)/2);
        viewport = {inset, 102, width-inset, std::max(103,height-52)};
        const bool wide = viewport.width() >= 860;
        // Measure again if a scrollbar narrows the action rows.
        const int measured_width=wide?(viewport.width()-gap)/2:viewport.width();
        int verify_height = RecognitionCardLayout(0,0,measured_width,true,verify_actions,has_references).bounds.height();
        int live_height = RecognitionCardLayout(0,0,measured_width,false,live_actions).bounds.height();
        int cards_height = wide ? std::max(verify_height, live_height) : verify_height + gap + live_height;
        content_height = cards_height + (has_result ? gap + result_height : 0);
        if (content_height > viewport.height()) {
            scrollbar = {viewport.right - 20, viewport.top, viewport.right, viewport.bottom};
            viewport.right = scrollbar.left - 8;
            const int narrowed=wide?(viewport.width()-gap)/2:viewport.width();
            verify_height=RecognitionCardLayout(0,0,narrowed,true,verify_actions,has_references).bounds.height();
            live_height=RecognitionCardLayout(0,0,narrowed,false,live_actions).bounds.height();
            cards_height=wide?std::max(verify_height,live_height):verify_height+gap+live_height;
            content_height=cards_height+(has_result?gap+result_height:0);
        }
        const int card_width = wide ? (viewport.width() - gap) / 2 : viewport.width();
        const int result_top = viewport.top - clampScroll(scroll);
        const int top = result_top + (has_result ? result_height+gap : 0);
        verification = {viewport.left, top, card_width, true, verify_actions, has_references};
        liveness = {wide ? verification.bounds.right + gap : viewport.left,
            wide ? top : verification.bounds.bottom + gap, card_width, false, live_actions};
        if(wide){verification.bounds.bottom=top+cards_height;liveness.bounds.bottom=top+cards_height;}
        if (has_result) {
            result = {viewport.left,result_top,viewport.right,result_top+result_height};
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
// Shared device-pixel geometry keeps photo hit targets and native actions aligned at every DPI.
// The result footer has a fixed height so displaying a score never moves either photo.
//
// 共用设备像素几何，确保各 DPI 下图片命中区域与原生操作对齐；结果区固定高度，显示分数不挤动图片。
struct ComparisonLayout {
    UiRect cards[2], titles[2], files[2], slots[2], errors[2], choose[2], clear[2];
    UiRect footer, summary, note, threshold_hint, primary;
    bool stacked = false;
    ComparisonLayout(const UiRect& area, int dpi = 96) {
        const auto px = [dpi](int n) { return n * dpi / 96; };
        const bool compact = area.height() < px(400) || area.width() < px(480);
        const int gap = px(compact ? 10 : 16), inset = px(compact ? 10 : 16);
        const int hint_height = px(24), card_bottom = area.bottom - px(compact ? 90 : 120) - hint_height;
        footer = {area.left,card_bottom + gap,area.right,area.bottom};
        threshold_hint = {area.left+inset,area.bottom-hint_height,area.right-inset,area.bottom-px(2)};
        const int action_width = std::min(px(180),area.width()/3);
        const int action_top = footer.top+(footer.height()-hint_height-px(44))/2;
        primary = {area.right-inset-action_width,action_top,area.right-inset,action_top+px(44)};
        summary = {area.left+inset,footer.top+px(6),primary.left-gap,footer.top+px(36)};
        note = {summary.left,summary.bottom,summary.right,threshold_hint.top-px(3)};
        stacked = area.width() < px(720) && card_bottom-area.top >= px(620);
        for (int i = 0; i < 2; ++i) {
            const int w = stacked ? area.width() : (area.width()-gap)/2;
            const int h = stacked ? (card_bottom-area.top-gap)/2 : card_bottom-area.top;
            const int x = area.left+(stacked?0:i*(w+gap)), y = area.top+(stacked?i*(h+gap):0);
            cards[i] = {x,y,x+w,y+h};
            titles[i] = {x+inset,y+px(compact?4:10),x+w-inset,y+px(compact?28:36)};
            files[i] = {x+inset,titles[i].bottom,x+w-inset,titles[i].bottom+px(24)};
            clear[i] = {x+w-inset-std::min(px(84),w/3),y+h-px(50),x+w-inset,y+h-px(10)};
            errors[i] = {x+inset,clear[i].top-px(compact?40:46),x+w-inset,clear[i].top-px(4)};
            slots[i] = {x+inset,files[i].bottom+px(4),x+w-inset,errors[i].top-px(4)};
            choose[i] = {x+inset,clear[i].top,clear[i].left-px(8),clear[i].bottom};
        }
    }
    int slotAt(int x,int y) const { for(int i=0;i<2;++i)if(slots[i].contains(x,y))return i;return -1; }
};
// Reserve four pixels below the guide for every five above, with a cap for short frames.
//
// 圆框上下留白按 5:4 分配，矮画面优先保留取景空间。
struct CaptureGuideLayout {
    UiRect prompt, opening;

    static int captionWidth(UiRect preview, int dpi) {
        const int margin = std::min(12 * dpi / 96, preview.width() / 4);
        return preview.width() - 2 * margin;
    }

    CaptureGuideLayout(UiRect preview, int dpi, int text_height) {
        const auto px = [dpi](int value) { return value * dpi / 96; };
        const int inset = std::min({px(4), preview.width()/4, preview.height()/8});
        const int gap = std::min(px(10), preview.height()/8);
        const int available = preview.height() - 2*inset - gap;
        const int prompt_height = std::min(std::max(px(28), text_height), available - std::min(px(24), available/2));
        const int above = inset + prompt_height + gap;
        const int below = std::min(above * 4 / 5, (preview.height() - above) / 3);
        const int diameter = std::min(preview.width() - 2*inset, preview.height() - above - below);
        if (diameter < 2 || prompt_height < 1) return;

        const int left = preview.left + (preview.width() - diameter)/2;
        const int space = preview.height() - diameter;
        const int top = preview.top + std::max(above, space - space * 4 / 9);
        opening = {left, top, left + diameter, top + diameter};
        const int caption_width = captionWidth(preview, dpi);
        const int caption_left = preview.left + (preview.width() - caption_width)/2;
        prompt = {caption_left, top - gap - prompt_height, caption_left + caption_width, top - gap};
    }
};

inline ImageFit fitImage(int width, int height, const UiRect& area) {
    ImageFit fit;
    if (width < 1 || height < 1 || !area.width() || !area.height()) return fit;
    fit.scale = std::min(double(area.width()) / width, double(area.height()) / height);
    fit.width = static_cast<int>(std::lround(width * fit.scale));
    fit.height = static_cast<int>(std::lround(height * fit.scale));
    fit.x = area.left + (area.width() - fit.width) / 2;
    fit.y = area.top + (area.height() - fit.height) / 2;
    return fit;
}
inline UiRect cameraViewfinder(UiRect stage, int inset, int width, int height) {
    inset = std::max(0, std::min({inset, (stage.width() - 1) / 2, (stage.height() - 1) / 2}));
    const auto fit = fitImage(width, height,
        {stage.left + inset, stage.top + inset, stage.right - inset, stage.bottom - inset});
    return {fit.x, fit.y, fit.x + fit.width, fit.y + fit.height};
}
inline UiRect liveCameraViewfinder(UiRect stage, int inset, int width, int height) {
    auto frame = cameraViewfinder(stage, inset, width, height);
    // Favor the upper part of a tall window when the frame is limited by its width.
    const int lift = std::max(0, frame.top - stage.top - inset) / 3;
    frame.top -= lift;
    frame.bottom -= lift;
    return frame;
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
            const int panel=(count||notice)?std::min(px(320),width/3):0;
            const int right=width-px(12),left=right-panel;
            photo={px(12),px(64),panel?left-px(12):right,height-px(12)};
            details={left,px(64),right,panel?std::min(height-px(12),px(188)):px(64)};
            strip={left,details.bottom+px(8),right,count?height-px(12):details.bottom+px(8)};
        }else{
            const int strip_height=count?px(height>=px(460)?140:height>=px(340)?116:96):0;
            const int detail_height=count?px(height>=px(400)?96:74):notice?px(74):0;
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
enum class HomeMove { Left, Right, Up, Down, First, Last, PreviousPage, NextPage };
struct HomeLayout {
    UiRect header, about, logs, viewport, footer;
    int count,columns,rows,card_height,step;
    HomeLayout(int width,int height,int entries) : count(std::max(0,entries)),
        columns(width>=900?3:width>=600?2:1),rows((count+columns-1)/columns),card_height(124),step(card_height+16) {
        const int margin=columns==1?20:32, available=std::max(1,width-2*margin);
        const int body_width=std::min(1040,available),left=(width-body_width)/2;
        const int top=std::max(28,(height-80-content()-(columns==1?136:92))/2);
        header={left,top,left+body_width,top+64};
        logs={header.right-76,top+2,header.right,top+40};
        const int about_right=logs.left-12;
        about={about_right-104,logs.top,about_right,logs.bottom};
        viewport={left,top+80,left+body_width,
            std::max(top+80,std::min(top+80+content(),height-(columns==1?148:104)))};
        footer={left,viewport.bottom+20,left+body_width,viewport.bottom+(columns==1?116:88)};
    }
    int content()const{return rows?rows*step-16:0;}
    int clampScroll(int scroll)const{return std::clamp(scroll,0,std::max(0,content()-viewport.height()));}
    UiRect card(int index,int scroll)const{
        const int available=viewport.width()-16*(columns-1),column=index%columns;
        const int left=viewport.left+column*available/columns+column*16;
        const int right=viewport.left+(column+1)*available/columns+column*16;
        const int top=viewport.top+(index/columns)*step-clampScroll(scroll);
        return {left,top,right,top+card_height};
    }
    UiRect visible(int index,int scroll)const{auto r=card(index,scroll);r.top=std::max(r.top,viewport.top);r.bottom=std::max(r.top,std::min(r.bottom,viewport.bottom));return r;}
    int reveal(int index,int scroll)const{const auto r=card(index,0);if(r.top-scroll<viewport.top)scroll=r.top-viewport.top;else if(r.bottom-scroll>viewport.bottom)scroll=r.bottom-viewport.bottom;return clampScroll(scroll);}
    int focus(int index,HomeMove move)const{
        if(!count)return -1;
        index=std::clamp(index,0,count-1);
        if(move==HomeMove::First)return 0;
        if(move==HomeMove::Last)return count-1;
        const int row=index/columns,column=index%columns;
        if(move==HomeMove::Left)return column?index-1:index;
        if(move==HomeMove::Right)return column+1<columns&&index+1<count?index+1:index;
        const int page=std::max(1,(viewport.height()+16)/step);
        const int delta=move==HomeMove::Up?-1:move==HomeMove::Down?1:move==HomeMove::PreviousPage?-page:page;
        const int next_row=std::clamp(row+delta,0,rows-1);
        return std::min(next_row*columns+column,count-1);
    }
};
// Restored window dimensions are independently clamped to the monitor work area.
struct WindowSize{int width,height;};
inline WindowSize standardWindowSize(int width,int height,int available_width,int available_height){
    const int maximum_width=std::max(1,available_width),maximum_height=std::max(1,available_height);
    return {std::clamp(width,std::min(960,maximum_width),maximum_width),
        std::clamp(height,std::min(600,maximum_height),maximum_height)};
}
inline WindowSize responsiveWindowSize(int width,int height,int available_width,int available_height){
    const int maximum_width=std::max(1,available_width),maximum_height=std::max(1,available_height);
    return {std::clamp(width,std::min(640,maximum_width),maximum_width),
        std::clamp(height,std::min(480,maximum_height),maximum_height)};
}
// Wide media pages retain a centered working column instead of stretching controls to screen edges.
struct ContentFrame {
    int width,offset;
    ContentFrame(int window_width,bool bounded,int maximum=1680):
        width(bounded?std::min(window_width,maximum+48):window_width),offset((window_width-width)/2){}
};
inline bool searchSettingsOnly(int width,int height,bool open){return open&&(width<1120||height<600);}
// Toolbar controls wrap as a unit; native combobox popup height is independent.
//
// 工具栏控件整体换行；原生组合框弹出列表的高度独立处理。
struct ToolbarLayout {
    static constexpr int control_height = 40, gap = 8;
    int left, right, x, y;
    ToolbarLayout(int start, int end, int top) : left(start), right(end), x(start), y(top) {}
    UiRect place(int width, int following = 0) {
        if (x > left && x + width + following > right) { x = left; y += control_height + gap; }
        UiRect area{x, y, std::min(right, x + width), y + control_height}; x += width + gap; return area;
    }
};
// Detection puts the toolbar above the preview to leave room for the shutter below it.
struct CameraPageLayout {
    static constexpr int header_height = 64, single_line_header_height = 48;
    int toolbar_top, preview_top, preview_bottom;
    CameraPageLayout(int bottom, int toolbar_height, bool detection = false, int header = header_height)
        : toolbar_top(detection ? header : bottom - toolbar_height),
          preview_top(detection ? header + toolbar_height + 8 : header),
          preview_bottom(detection ? bottom : toolbar_top - 10) {}
};
// Keep the camera controls together. Page-specific actions and settings wrap below them as needed.
struct CameraToolbarLayout {
    UiRect device, refresh, camera, actions, parameters;
    int height;
    CameraToolbarLayout(int width, bool chinese, bool settings_only, int actions_width, int measured_parameters) {
        constexpr int left = 24, row_height = ToolbarLayout::control_height, gap = ToolbarLayout::gap;
        const int right = width-left, available = right-left;
        const int parameter_width = std::max(chinese ? 112 : 144, measured_parameters);
        int y = 0;
        if (!settings_only) {
            const int refresh_width = chinese ? 68 : 88, camera_width = chinese ? 120 : 136;
            const int device_width = width >= 1100 ? 224 : 180;
            const int camera_buttons = refresh_width + camera_width + 2*gap;
            const int links = actions_width + (actions_width ? gap : 0) + parameter_width;
            const bool single = device_width + camera_buttons + 24 + links <= available;
            device = {left,y,left+(single ? device_width : std::max(1,available-camera_buttons)),y+row_height};
            refresh = {device.right+gap,y,device.right+gap+refresh_width,y+row_height};
            camera = {refresh.right+gap,y,refresh.right+gap+camera_width,y+row_height};
            if (!single) y += row_height + gap;
            if (actions_width) {
                const bool separate = links > available;
                const int end = separate ? right : right-parameter_width-gap;
                actions = {std::max(left,end-actions_width),y,end,y+row_height};
                if (separate) y += row_height + gap;
            }
        }
        parameters = {right-parameter_width,y,right,y+row_height};
        height = parameters.bottom;
    }
};
struct SearchToolbarLayout : CameraToolbarLayout {
    UiRect enroll, gallery;
    SearchToolbarLayout(int width, bool chinese, bool settings_only, int measured_parameters=0)
        : CameraToolbarLayout(width,chinese,settings_only,chinese ? 208 : 240,measured_parameters) {
        if (!settings_only) {
            const int middle = actions.left + actions.width()/2;
            enroll = {actions.left,actions.top,middle-4,actions.bottom};
            gallery = {middle+4,actions.top,actions.right,actions.bottom};
        }
    }
};
// Library controls share one bounded content column; short views retain a usable row.
struct GalleryLayout {
    UiRect query,find,clear,menu,card,title,count,hint,list,add,edit,remove,copy,status;
    int row_height=52;
    GalleryLayout(int width,int height){
        const int left=std::max(24,(width-1560)/2),right=width-left;
        const bool wrapped=right-left<560;
        query={left,86,wrapped?right:right-270,126};
        const int top=wrapped?134:86;
        find={right-258,top,right-186,top+40};clear={right-178,top,right-108,top+40};menu={right-100,top,right,top+40};
        const bool action_wrap=right-left<488;
        const int actions=height-90-(action_wrap?44:0);
        add={left,actions,left+132,actions+40};edit={left+144,actions,left+232,actions+40};
        remove={left+244,actions,left+332,actions+40};copy={right-124,actions+(action_wrap?44:0),right,actions+(action_wrap?84:40)};
        const bool compact=height<420;
        card={left,top+(compact?46:54),right,actions-12};
        const int heading=card.top+(compact?4:10);
        title={left+16,heading,right-186,heading+26};count={right-174,heading,right-16,heading+26};
        if(height>=620)hint={left+16,title.bottom+4,right-16,title.bottom+28};
        list={left+8,hint.height()?hint.bottom+8:title.bottom+(compact?4:8),right-8,card.bottom-8};
        status={left,height-40,right,height-14};
        row_height=height<420?36:52;
    }
    static std::array<int,4> columns(int available){
        // Reserve native scrollbar space before distributing the flexible ID column.
        available=std::max(520,available);
        const int time=available>=900?180:160,flexible=available-time;
        const int group=std::max(96,flexible*22/100),tag=std::max(104,flexible*22/100);
        return {flexible-group-tag,group,tag,time};
    }
};
struct ImportPanelLayout {
    UiRect heading, details, progress, action;
    explicit ImportPanelLayout(UiRect area) {
        const int width = std::min(760,area.width() - 24), height = std::min(220,area.height());
        const int left = area.left + (area.width() - width) / 2, right = left + width;
        const int top = area.top + (area.height() - height) / 2, bottom = top + height - 4;
        action = {right - 156, bottom - 40, right, bottom};
        progress = {left, action.top - 22, right, action.top - 12};
        heading = {left, top + 4, right, top + 34};
        details = {left, heading.bottom + 4, right, std::max(heading.bottom + 4, progress.top - 8)};
    }
};
struct MetadataLayout {
    UiRect id_label,id,group_label,group,tag_label,tag,save,cancel;
    MetadataLayout(int width,int height){
        const int right=width-24, first=height<310?10:16, row=height<310?70:80;
        const bool wide=width>=600;const int middle=width/2;
        id_label={24,first,right,first+24};id={24,id_label.bottom+2,right,id_label.bottom+42};
        group_label={24,first+row,wide?middle-8:right,first+row+24};
        group={24,group_label.bottom+2,group_label.right,group_label.bottom+42};
        const int tag_top=first+(wide?row:2*row);
        tag_label={wide?middle+8:24,tag_top,right,tag_top+24};
        tag={tag_label.left,tag_label.bottom+2,right,tag_label.bottom+42};
        save={right-204,height-56,right-108,height-16};cancel={right-96,height-56,right,height-16};
    }
};
// Camera controls and flow options wrap as complete groups.
struct FaceFlowToolbarLayout : CameraToolbarLayout {
    FaceFlowToolbarLayout(int width,bool chinese,bool verification,bool settings_only,int measured_parameters=0)
        : CameraToolbarLayout(width,chinese,settings_only,verification ? (width>=1100 ? 260 : 224) : 0,measured_parameters) {}
};
// Guidance and actions sit below the full-width preview on live camera pages.
struct FaceFlowLayout {
    UiRect preview,badge,message,primary,cancel;
    explicit FaceFlowLayout(UiRect area) {
        int info_right = area.right;
        int info_bottom = area.bottom;
        if (area.width() >= 780) {
            const int primary_width = std::clamp(area.width()/7, 184, 208);
            const int cancel_width = std::clamp(area.width()/9, 152, 176);
            cancel = {area.right-cancel_width, area.bottom-46, area.right, area.bottom-2};
            primary = {cancel.left-8-primary_width, cancel.top, cancel.left-8, cancel.bottom};
            info_right = primary.left-12;
        } else {
            const int middle = (area.left+area.right)/2;
            primary = {area.left, area.bottom-44, middle-6, area.bottom};
            cancel = {middle+6, primary.top, area.right, area.bottom};
            info_bottom = primary.top-8;
        }
        badge = {info_right-140, info_bottom-40, info_right, info_bottom-8};
        message = {area.left+4, info_bottom-48, badge.left-12, info_bottom};
        preview = {area.left, area.top, area.right, message.top-8};
    }
};
// Search results stay below the video. Wide footers show settings and matches side by side.
struct CameraSearchLayout {
    UiRect preview, results, title, badge, summary, details, copy, primary, notice;
    explicit CameraSearchLayout(UiRect area) {
        const bool compact=area.height()<360;
        const int gap=compact?8:12;
        if (area.width() >= 720) {
            const int action_width = std::clamp(area.width()/6, 176, 192);
            const int top = area.bottom - 100;
            primary = {area.right-action_width, area.bottom-44, area.right, area.bottom};
            copy = {primary.left, top, primary.right, top+40};
            results = {area.left, top, copy.left-12, area.bottom};
            const int split = results.left + std::clamp(results.width()*44/100, 244, 432);
            title = {results.left+12, top+8, split-140, top+36};
            badge = {split-132, title.top, split, title.bottom};
            summary = {title.left, title.bottom+4, split, results.bottom-8};
            details = {split+16, top+8, results.right-12, results.bottom-38};
            notice = {details.left, details.bottom+2, details.right, results.bottom-6};
            preview = {area.left, area.top, area.right, results.top-gap};
            return;
        }
        const int button_width=std::min(200,std::max(144,(area.width()-12)/2));
        primary={area.right-button_width,area.bottom-(compact?40:44),area.right,area.bottom};
        notice={area.left,primary.top,primary.left-16,primary.bottom};
        const bool short_columns=area.width()>=520 && area.height()<300;
        const int result_height=short_columns?80:area.width()<520?(compact?156:184):(compact?126:148);
        results={area.left,primary.top-gap-result_height,area.right,primary.top-gap};
        preview={area.left,area.top,area.right,results.top-gap};
        if(preview.height()<32){preview={};results.top=area.top;}
        copy={results.right-116,results.top+8,results.right-12,results.top+38};
        const bool inline_badge=results.width()>=520;
        badge=inline_badge?UiRect{copy.left-138,copy.top,copy.left-12,copy.bottom}:
            UiRect{results.left+12,results.top+44,results.left+158,results.top+68};
        title={results.left+16,results.top+8,inline_badge?badge.left-12:copy.left-12,results.top+38};
        const int summary_top=inline_badge?44:76;
        if (short_columns) {
            const int middle = (results.left+results.right)/2;
            summary = {results.left+12, results.top+summary_top, middle-6, results.bottom-6};
            details = {middle+6, summary.top, results.right-12, summary.bottom};
            return;
        }
        summary={results.left+12,results.top+summary_top,results.right-12,results.top+summary_top+36};
        details={summary.left,summary.bottom+8,summary.right,results.bottom-10};
        if(!preview.height()&&results.height()<140){
            summary={};details={results.left+12,results.top+(inline_badge?44:76),results.right-12,results.bottom-10};
        }
    }
};
}
