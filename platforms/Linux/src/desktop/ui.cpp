#include "ui.h"
#include "desktop_layout.h"
#include <ctime>
#include <algorithm>
#include <clocale>
#include <cstdlib>
#include <cmath>
#include <iomanip>
#include <sys/utsname.h>
#include <sstream>
namespace hiface_linux_demo {
namespace {
constexpr uint32_t background = 0xf5f5f7, surface = 0xffffff, ink = 0x242029, muted = 0x69636f, border = 0xe1e5eb;
constexpr uint32_t accent = 0x077a63, tint = 0xe6f4ef, danger = 0xb33d37, dark = 0x172233;
constexpr uint32_t technology_green = 0x00f5a0;
constexpr int enrollment_button = 6;
constexpr int reference_tile_width = 80;
constexpr int reference_tile_step = reference_tile_width + 8;
namespace home_colors {
    // X11 draws opaque RGB: composite Android's white overlays over the same teal.
    constexpr uint32_t background = 0x023f42, text = 0xffffff;
    constexpr uint32_t whiteOverlay(uint32_t base, unsigned alpha) {
        return (((255 * alpha + ((base >> 16) & 255) * (255 - alpha) + 127) / 255) << 16) |
               (((255 * alpha + ((base >> 8) & 255) * (255 - alpha) + 127) / 255) << 8) |
               ((255 * alpha + (base & 255) * (255 - alpha) + 127) / 255);
    }
    constexpr uint32_t secondary = whiteOverlay(background, 191), surface = whiteOverlay(background, 38);
    constexpr uint32_t border = whiteOverlay(surface, 61), hover = whiteOverlay(surface, 38);
    constexpr uint32_t surface_secondary = whiteOverlay(surface, 191), hover_border = whiteOverlay(hover, 61);
    constexpr uint32_t arrow_surface = whiteOverlay(surface, 20), arrow = whiteOverlay(arrow_surface, 153);
}
constexpr char websiteUrl[] = "https://helloface.pages.dev/";
const std::string& deviceInfo() {
    static const std::string value = [] {
        struct utsname system{};
        return uname(&system) == 0 ? std::string(system.sysname) + " " + system.release + " / " + system.machine : std::string("Linux");
    }();
    return value;
}
bool sdkSetting(const std::string& key) { return key.rfind("camera_", 0) == 0 || key == "mirror" || key == "ui_rotation"; }
bool settingsPage(const std::string& page) { return page == "settings" || page == "camera-settings"; }
std::string trimText(const std::string& value) {
    const auto first = value.find_first_not_of(" \t\r\n\f\v");
    return first == std::string::npos ? "" : value.substr(first, value.find_last_not_of(" \t\r\n\f\v") - first + 1);
}
std::string number(double value, int decimals = 1) { std::ostringstream s; s << std::fixed << std::setprecision(decimals) << value; return s.str(); }
bool chineseLabels() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (!value || !*value) continue;
        const std::string language = value;
        return language == "zh" || language.rfind("zh_", 0) == 0 || language.rfind("zh-", 0) == 0;
    }
    return false;
}
const char* albumLabel() { return chineseLabels() ? u8"相册添加" : "Add from Album"; }
const char* modeName(char mode) {
    switch (mode) { case 'C': return "Capture"; case 'L': return "Liveness"; case 'V': return "Verify"; case 'E': return "Enroll"; case 'S': return "Search"; case 'P': return "Search paused"; default: return "Detection"; }
}
std::string friendly(const std::string& text) {
    if (text.find("LICENSE_") != std::string::npos) {
        if (auto message = accessMessage(statusInDiagnostic(text)); !message.empty()) return message;
    }
    if (text.find("IMAGE_NO_FACE") != std::string::npos) return "No face found. Choose a clear photo with a visible face.";
    if (text.find("IMAGE_FACE_TOO_SMALL") != std::string::npos) return "The face is too small. Choose a photo with a face at least 100 pixels wide and high.";
    if (text.find("ALREADY_EXISTS") != std::string::npos) return "This face ID already exists. Choose another ID or edit its entry in Face library.";
    return text;
}
}
DemoUi::DemoUi(Measure measure) : measure_(std::move(measure)) {
    for (const char* mode : {"verify", "live"}) {
        const std::string prefix=std::string("recognition:")+mode+":";
        values_[prefix+"enabled"]="1"; values_[prefix+"silent"]="1";
        for(int i=0;i<4;++i)values_[prefix+std::to_string(i)]=(i==0||i==3)?"1":"0";
    }
    if (!measure_) measure_ = [](const std::string& value, Font font) {
        const bool large = font == Font::Large || font == Font::LargeBold;
        int width = 0; for (unsigned char c : value) if ((c & 0xc0) != 0x80) width += c < 128 ? (font == Font::Result ? 15 : font == Font::Title ? 12 : large ? 10 : font == Font::Caption ? 9 : font == Font::Small || font == Font::Tiny ? 6 : 7) : (font == Font::Result ? 30 : font == Font::Title ? 22 : large ? 18 : font == Font::Caption ? 15 : font == Font::Tiny ? 12 : 14); return width;
    };
}
void DemoUi::text(int x, int y, std::string value, uint32_t color, int max_width, Font font, bool centered) {
    for (auto& c : value) if (static_cast<unsigned char>(c) < 32) c = ' ';
    if (max_width <= 0) return;
    if (measure_(value, font) > max_width) {
        if (measure_("...", font) > max_width) return;
        while (!value.empty() && measure_(value + "...", font) > max_width) {
            size_t end = value.size() - 1; while (end && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80) --end; value.resize(end);
        }
        value += "...";
    }
    const int measured = measure_(value, font);
    if (centered) x += (max_width - measured) / 2;
    scene_.text(x, y, value, color, font, measured);
}
int DemoUi::wrap(int x, int y, const std::string& value, uint32_t color, int width, int max_lines, Font font) {
    if (width <= 0 || max_lines <= 0) return 0;
    std::istringstream words(value); std::string word, line; std::vector<std::string> lines;
    while (words >> word) {
        if (!line.empty() && measure_(line + ' ' + word, font) > width) { lines.push_back(std::move(line)); line.clear(); }
        // IDs and paths may have no spaces. Split only at UTF-8 code point boundaries.
        //
        // ID 和路径可能不含空格，只能在 UTF-8 码点边界断行。
        while (measure_(word, font) > width && int(lines.size()) <= max_lines) {
            size_t end = 0, next = 0;
            while (next < word.size()) {
                ++next; while (next < word.size() && (static_cast<unsigned char>(word[next]) & 0xc0) == 0x80) ++next;
                if (measure_(word.substr(0, next), font) > width) break;
                end = next;
            }
            if (!end) end = next;
            lines.push_back(word.substr(0, end)); word.erase(0, end);
        }
        if (int(lines.size()) > max_lines) break;
        if (!line.empty()) line += ' '; line += word;
    }
    if (!line.empty()) lines.push_back(std::move(line));
    const bool truncated = int(lines.size()) > max_lines;
    const int step = font == Font::Large || font == Font::Title ? 26 : 19;
    for (int i = 0; i < std::min(max_lines, int(lines.size())); ++i)
        text(x, y + i * step, lines[i] + (truncated && i == max_lines - 1 ? "..." : ""), color, width, font);
    return std::min(max_lines, int(lines.size())) * step;
}
void DemoUi::card(Rect r) {
    scene_.box({r.x, r.y + 2, r.w, r.h}, 0xe9ecf0, 12); scene_.box(r, border, 12); scene_.box({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, surface, 11);
}
void DemoUi::button(Rect r, const std::string& label, const std::string& action, int style, bool enabled, Font font) {
    const auto bounds = r.intersect(scene_.clip);
    const bool hover = enabled && r.contains(pointer_x_, pointer_y_);
    const bool primary = style == 1, selected = style == 2, destructive = style == 3, navigation = style == 4;
    uint32_t fill = primary ? accent : selected ? tint : navigation ? 0x204438 : surface;
    uint32_t line = primary || navigation ? fill : selected ? accent : border;
    uint32_t color = primary || navigation ? text_on_dark : destructive ? danger : selected ? accent : ink;
    if (hover) fill = primary ? 0x05624f : navigation ? 0x2b574b : destructive ? 0xffefed : 0xedf5f1;
    if (!enabled) { fill = 0xf0f1f4; line = 0xe5e7ec; color = muted; }
    const bool home = style == 5;
    if (home) {
        fill = hover ? home_colors::hover : home_colors::surface;
        line = hover ? home_colors::hover_border : home_colors::border;
        color = enabled ? home_colors::text : home_colors::whiteOverlay(fill, 191);
    }
    if (page_ == RgbIrSearchPage::route) {
        fill = primary && enabled ? (hover ? 0x9aedd3 : 0x7fe4c3) : hover ? 0x25364a : 0x172233;
        line = primary && enabled ? fill : selected && enabled ? 0x7fe4c3 : 0x304156;
        color = enabled ? primary ? 0x0e1522 : text_on_dark : 0x8192a7;
    }
    if (style == enrollment_button) {
        if (enabled) color = home_colors::background;
        if (enabled && (hover || keyboard_focus_ == action))
            scene_.box({r.x + 9, r.y + r.h - 3, r.w - 18, 2}, color);
    } else {
        scene_.box(r, keyboard_focus_ == action ? (home ? home_colors::text : accent) : line, home ? 14 : 8);
        scene_.box({r.x + 1, r.y + 1, r.w - 2, r.h - 2}, fill, home ? 13 : 7);
    }
    const int label_width = measure_(label, font);
    const bool large = font == Font::Large || font == Font::LargeBold;
    text(r.x + std::max(9, (r.w - label_width) / 2), r.y + r.h / 2 + (large ? 6 : 5), label, color, r.w - 18, font);
    if (bounds.w > 0 && bounds.h > 0) controls_.push_back({bounds, action, "", enabled});
}
void DemoUi::field(Rect r, const std::string& key, const std::string& label, const std::string& initial, bool enabled, Font font) {
    auto& value = values_.emplace(key, initial).first->second;
    const bool large = font == Font::Large;
    const bool search_parameter = page_ == "settings" && settings_tab_ == "search";
    const bool uvc = key.rfind("uvc:", 0) == 0;
    text(r.x, r.y + (large ? 15 : 12), label, uvc ? secondary_on_dark : search_parameter ? ink : muted, r.w,
         search_parameter ? Font::Caption : large ? Font::Body : Font::Small);
    const Rect input{r.x, r.y + (large ? 24 : 21), r.w, large ? 42 : 34};
    scene_.box(input, invalid_field_ == key ? danger : focused_ == key ? accent : uvc ? 0x304156 : border, 7);
    scene_.box({input.x + 1, input.y + 1, input.w - 2, input.h - 2}, uvc ? 0x0e1522 : enabled ? surface : 0xf3f4f6, 6);
    auto shown = value; size_t shown_start = 0;
    if (focused_ == key) {
        auto position = std::min(cursor_, value.size()); shown.insert(position, "|");
        while (!shown.empty() && measure_(shown.substr(0, std::min(position + 1, shown.size())), font) > input.w - 22) {
            size_t end = 1; while (end < shown.size() && (static_cast<unsigned char>(shown[end]) & 0xc0) == 0x80) ++end; shown.erase(0, end); shown_start += end; position -= std::min(position, end);
        }
        while (!shown.empty() && measure_(shown, font) > input.w - 20) {
            size_t end = shown.size() - 1; while (end && (static_cast<unsigned char>(shown[end]) & 0xc0) == 0x80) --end; shown.resize(end);
        }
        if (select_all_) scene_.box({input.x + 5, input.y + 5, std::min(input.w - 10, measure_(shown, font) + 6), input.h - 10}, 0xc6e9dc, 3);
    }
    text(input.x + 10, input.y + (large ? 28 : 22), shown, uvc ? text_on_dark : enabled ? ink : muted, input.w - 20, font);
    const auto bounds = input.intersect(scene_.clip); if (bounds.w && bounds.h) controls_.push_back({bounds, "", key, enabled, shown_start, label, font});
}
void DemoUi::rotationButtons(Rect r, const std::string& selected, bool enabled, const std::string& action) {
    constexpr int gap = 8;
    const int width = (r.w - 3 * gap) / 4;
    for (int i = 0; i < 4; ++i) {
        const auto angle = std::to_string(i * 90);
        button({r.x + i * (width + gap), r.y, width, r.h}, angle + "°", action + angle,
               selected == angle ? 2 : 0, enabled, width < 60 ? Font::Small : Font::Body);
    }
}
void DemoUi::toggle(int x, int y, int width, const std::string& key, const std::string& label, bool enabled, Font font) {
    const bool on = values_[key] == "1";
    const bool large = font == Font::Large;
    text(x, y + (large ? 27 : 19), label, enabled ? ink : muted, width - (large ? 72 : 64), font);
    const Rect r{x + width - (large ? 54 : 48), y + (large ? 7 : 0), large ? 52 : 44, large ? 30 : 26};
    scene_.box(r, enabled ? on ? accent : 0xd5dae1 : 0xe9ecf0, 15);
    scene_.box({r.x + (on ? large ? 26 : 22 : 4), r.y + 4, large ? 22 : 18, large ? 22 : 18}, surface, 11);
    if (keyboard_focus_ == "toggle:" + key) scene_.box({x, y + (large ? 42 : 28), width, 2}, accent);
    const auto bounds=Rect{x,y,width,large?44:30}.intersect(scene_.clip);
    if(bounds.w&&bounds.h)controls_.push_back({bounds,"toggle:"+key,"",enabled});
}
void DemoUi::empty(Rect r, const std::string& title, const std::string& hint) {
    const bool preview = r.h > 150;
    scene_.box(r, 0x101a29, 8);
    if (preview) {
        scene_.box({r.x + r.w / 2 - 24, r.y + r.h / 2 - 56, 48, 40}, 0x293d51, 10);
        scene_.box({r.x + r.w / 2 - 10, r.y + r.h / 2 - 46, 20, 20}, 0x172638, 10);
    }
    text(r.x + std::max(12, (r.w - measure_(title, Font::Body)) / 2), r.y + r.h / 2 + 12, title, text_on_dark, r.w - 24);
    text(r.x + std::max(12, (r.w - measure_(hint, Font::Small)) / 2), r.y + r.h / 2 + 38, hint, secondary_on_dark, r.w - 24, Font::Small);
}
Rect DemoUi::fitImage(Rect frame, int width, int height, bool fill) {
    if (width <= 0 || height <= 0) return {};
    const double scale = fill ? std::max(double(frame.w) / width, double(frame.h) / height)
                             : std::min(double(frame.w) / width, double(frame.h) / height);
    const int w = std::max(fill ? frame.w : 1, int(width * scale));
    const int h = std::max(fill ? frame.h : 1, int(height * scale));
    return {frame.x + (frame.w - w) / 2, frame.y + (frame.h - h) / 2, w, h};
}
void DemoUi::picture(Rect r, const Image* image, const CameraFrame* camera, bool mirror, const std::vector<Box>& boxes, bool fill) {
    const int iw = image ? image->width : camera ? camera->width : 0, ih = image ? image->height : camera ? camera->height : 0;
    const auto* data = image ? &image->rgba : camera ? &camera->rgba : nullptr;
    if (!data || data->empty() || iw <= 0 || ih <= 0) { empty(r, "No image yet", "Choose a photo or capture a face"); return; }
    scene_.box(r, 0x101a29, 8);
    const double scale = fill ? std::max(double(r.w) / iw, double(r.h) / ih)
                             : std::min(double(r.w) / iw, double(r.h) / ih);
    const Rect image_rect = fitImage(r, iw, ih, fill);
    // Crop preview and face overlays together; keep the original camera aspect ratio.
    //
    // 预览与人脸叠加层共用裁切和坐标，保持原始比例，不拉伸画面或复制相机缓冲。
    const auto old_clip = scene_.clip; scene_.clip = scene_.clip.intersect(r);
    scene_.image(image_rect, data->data(), iw, ih, mirror, camera && camera->x11_bgrx);
    scene_.clip = scene_.clip.intersect(image_rect);
    const bool rgb_search = camera && page_ == "camera";
    for (const auto& box : boxes) {
        const bool detection = page_ == "detection";
        const uint32_t box_color = box.search_mark == SearchMark::Pending ? 0xa4b4c9 :
            box.search_mark == SearchMark::Rejected ? 0xff3c3c : box.search_mark == SearchMark::Matched ? 0x28dc64 : technology_green;
        if (!detection) {
            const double left = mirror ? iw - double(box.x) - box.width : box.x;
            int x = image_rect.x + int(left * scale);
            int bw = std::max(1, int(box.width * scale));
            if (rgb_search) {
                const int padding = std::lround(box.width * scale / 10.0);
                const int start = std::clamp(int(std::lround(left * scale)) - padding, 0, image_rect.w);
                const int end = std::clamp(int(std::lround((left + box.width) * scale)) + padding, 0, image_rect.w);
                x = image_rect.x + start;
                bw = end - start;
            }
            const int y = image_rect.y + int(box.y * scale), bh = std::max(1, int(box.height * scale));
            const auto visible = Rect{x, y, bw, bh}.intersect(scene_.clip);
            if (!visible.w || !visible.h) continue;
            const int stroke = std::min({bw, bh, box.selected ? 6 : 4});
            scene_.box({x, y, bw, stroke}, box_color);
            scene_.box({x, y + bh - stroke, bw, stroke}, box_color);
            scene_.box({x, y, stroke, bh}, box_color);
            scene_.box({x + bw - stroke, y, stroke, bh}, box_color);
            if (!box.label.empty()) {
                const int label_width = std::min(scene_.clip.w, std::max(bw, measure_(box.label, Font::Title) + 20));
                const int label_x = std::clamp(x, scene_.clip.x, scene_.clip.x + scene_.clip.w - label_width);
                const int label_y = std::max(scene_.clip.y, y - 36);
                scene_.box({label_x, label_y, label_width, 34}, rgb_search ? 0xe6e6e6 : dark, 5);
                text(label_x + 10, label_y + 25, box.label, rgb_search ? ink : text_on_dark,
                     label_width - 20, Font::Title);
            }
        } else {
            // Project selected Android contour edges through the same preview/mirror transform.
            for (int pass = 0; pass < 2; ++pass) for (const auto& line : box.contours) {
                const auto project = [&](const HiFacePointV1& point) {
                    return std::pair<int,int>{image_rect.x+int((mirror?iw-point.x:point.x)*scale),image_rect.y+int(point.y*scale)};
                };
                const auto from = project(line[0]), to = project(line[1]);
                scene_.line(from.first,from.second,to.first,to.second,pass ? 0x00bccd : 0x002d34,pass ? 2 : 4);
            }
        }
        const int point_size = detection ? 5 : 7;
        for (const auto& point : box.points) if (!rgb_search && point.x >= 0 && point.x < iw && point.y >= 0 && point.y < ih) {
            const int point_x = image_rect.x + int((mirror ? iw - point.x : point.x) * scale);
            const int point_y = image_rect.y + int(point.y * scale);
            scene_.dot(point_x, point_y, point_size, detection ? 0x9c27b0 : box_color);
        }
    }
    scene_.clip = old_clip;
}
DemoSettings DemoUi::faceFlowSettings(const ViewState& state, bool verification) const {
    auto result=state.settings;
    const std::string prefix=verification?"recognition:verify:":"recognition:live:";
    static constexpr HiFaceFlowActionV1 order[]={HIFACE_ACTION_BLINK,HIFACE_ACTION_MOUTH_OPEN,HIFACE_ACTION_SHAKE_HEAD,HIFACE_ACTION_NOD_HEAD};
    std::vector<HiFaceFlowActionV1> actions;
    if(values_.at(prefix+"enabled")=="1")for(int i=0;i<4;++i)
        if(values_.at(prefix+std::to_string(i))=="1")actions.push_back(order[i]);
    if(verification){result.verification_random_actions=false;result.verification_actions=std::move(actions);result.verification_liveness=values_.at(prefix+"silent")=="1";}
    else {result.random_actions=false;result.actions=std::move(actions);}
    return result;
}
void DemoUi::recognition(const ViewState& s, Rect b) {
    scene_.box(b,background);pageHeader(s,"Face Recognition",false);
    const bool wide=b.w>=900;
    const bool touch=embeddedDisplay();
    const bool verify_actions=values_["recognition:verify:enabled"]=="1",live_actions=values_["recognition:live:enabled"]=="1";
    const bool verify_empty = verify_actions && faceFlowSettings(s, true).verification_actions.empty();
    const bool live_empty = live_actions && faceFlowSettings(s, false).actions.empty();
    const int card_width=wide?(b.w-36)/2:b.w-24;
    // Keep larger touch targets on embedded displays.
    const int inset = touch ? 18 : 14;
    const bool chinese = chineseLabels();
    const std::string verify_title = chinese ? u8"1:1人脸验证+活体检测" : "1:1 Face Verification + Liveness";
    const int title_top = touch ? 28 : 24;
    const int options_top = touch ? 48 : 41;
    const int title_wrap = measure_(verify_title, Font::Large) > card_width - 2 * inset ? 26 : 0;
    const int verification_title_gap = 8;
    const int passive_step = touch ? 53 : 41;
    const int standalone_passive_step = touch ? 70 : 62;
    const int toggle_step = touch ? 51 : 39;
    const int choice_step = touch ? 51 : 35;
    const int hint_step = touch ? 59 : 45;
    const auto reference_font = touch ? Font::Body : Font::Small;
    const std::string reference_guide = chinese ? u8"点击头像开始验证，长按删除（左右滑动列表）"
        : "Tap a portrait to verify; hold to delete (swipe the list sideways)";
    const bool has_references = !s.captured_faces.empty();
    const bool guide_wraps = has_references && !s.failed && measure_(reference_guide, reference_font) > card_width - 2 * inset;
    const int reference_help_step = (touch ? 28 : 24) + (guide_wraps ? 19 : 0);
    const int enrollment_gap = 6, enrollment_height = touch ? 40 : 30;
    const int verification_bottom_padding = 6;
    const int start_gap = touch ? 6 : 4, start_height = touch ? 48 : 40;
    const int strip_height = has_references ? 96 : 0;
    const int strip_width = card_width - 28;
    reference_max_scroll_ = std::max(0, int(s.captured_faces.size()) * reference_tile_step - strip_width);
    const int pager_height = reference_max_scroll_ > 0 ? (touch ? 32 : 24) : 0;
    auto options_height = [&](bool verification, bool actions, bool empty) {
        return options_top + (verification ? title_wrap + verification_title_gap + passive_step : standalone_passive_step) + toggle_step
            + (actions ? choice_step : 0) + (!actions || empty ? hint_step : 0);
    };
    const int verify_height = options_height(true, verify_actions, verify_empty) + reference_help_step
        + strip_height + (pager_height ? pager_height + 2 : 0) + enrollment_gap + enrollment_height + verification_bottom_padding;
    const int live_height = options_height(false, live_actions, live_empty) + start_gap + start_height + inset;
    const int cards_height=wide?std::max(verify_height,live_height):verify_height+live_height+12;
    constexpr int result_gap = 12, text_left = 30, min_text_width = 206;
    constexpr int field_step = 26, reason_height = 62;
    constexpr int preview_width = 160, preview_height = 120;
    const int card_right = b.w - 12;
    const int width_limit = std::clamp(card_right - text_left - result_gap - min_text_width - 36,
        0, preview_width);
    const Image* frame = recognition_result_ ? recognition_result_->frame.get() : nullptr;
    const Rect fitted = frame && width_limit > 0
        ? fitImage({0, 0, width_limit, preview_height}, frame->width, frame->height) : Rect{};
    int result_height = 0;
    if (recognition_result_) {
        const auto& result = *recognition_result_;
        const int field_count = !result.reference_id.empty() + !result.similarity.empty() + !result.liveness.empty();
        const int summary_height = 64 + field_count * field_step + (result.reason.empty() ? 0 : reason_height);
        result_height = std::max(summary_height, fitted.h + 2 * result_gap);
    }
    // Align the fitted pixels on the right. Letterboxing inside the preview must not change the gap.
    const int preview_inset = (result_height - fitted.h) / 2;
    const int preview_right = card_right - preview_inset;
    const Rect viewport{12,64,b.w-24,std::max(1,b.h-136)};
    const int total = cards_height + (result_height ? result_height + result_gap : 0);
    recognition_max_scroll_=std::max(0,total-viewport.h);
    // Reveal the latest result after returning from the camera page.
    if (reveal_recognition_result_) recognition_scroll_ = cards_height + result_gap;
    reveal_recognition_result_ = false;
    recognition_scroll_=std::clamp(recognition_scroll_,0,recognition_max_scroll_);
    const auto old_clip=scene_.clip;scene_.clip=viewport;
    int top=viewport.y-recognition_scroll_;
    const Rect verify{12,top,card_width,verify_height},live{wide?24+card_width:12,wide?top:top+verify_height+12,card_width,live_height};
    const bool enabled=s.ready&&!s.busy&&!s.importing;
    auto options=[&](Rect area,bool verification,bool actions,bool empty){
        const std::string prefix=verification?"recognition:verify:":"recognition:live:";
        card(area);
        wrap(area.x+inset,area.y+title_top,verification?verify_title:chinese?u8"独立活体检测":"Liveness Detection",
            verification ? ink : accent,area.w-inset*2,2,Font::Large);
        int y=area.y+options_top;
        if(verification){
            y+=title_wrap+verification_title_gap;
            toggle(area.x+inset,y,area.w-inset*2,prefix+"silent","Passive liveness check",enabled,touch?Font::Large:Font::Body);
            y+=passive_step;
        } else {
            text(area.x+inset,y+(touch?23:18),chinese?u8"静默活体":"Passive liveness",
                ink,area.w-2*inset,touch?Font::Large:Font::Body);
            wrap(area.x+inset,y+(touch?43:37),chinese?u8"始终开启，无需指定动作即可检测是否为真人。"
                :"Always on. Checks for a live person without requiring an action.",muted,area.w-2*inset,2,
                touch?Font::Body:Font::Small);
            y+=standalone_passive_step;
        }
        toggle(area.x+inset,y,area.w-inset*2,prefix+"enabled","Action-guided challenge",enabled,touch?Font::Large:Font::Body);
        y+=toggle_step;
        if(actions){
            const char* labels[]={"Blink","Mouth","Shake","Nod"};
            const int gap=touch?6:2,w=(area.w-inset*2-gap*3)/4;
            for(int i=0;i<4;++i){
                const auto key=prefix+std::to_string(i);const bool checked=values_[key]=="1";
                button({area.x+inset+i*(w+gap),y,w,touch?42:30},
                    std::string(checked?"[x] ":"[ ] ")+labels[i],"toggle:"+key,checked?2:0,enabled,Font::Caption);
            }
            y+=choice_step;
        }
        if (!actions || empty) {
            scene_.box({area.x+inset,y,area.w-inset*2,touch?48:36},tint,10);
            const char* hint = empty ? "Choose at least one action."
                : verification && values_[prefix+"silent"]!="1" ? "Identity comparison only; liveness is off."
                : "Face the camera; no action is required.";
            wrap(area.x+inset+10,y+(touch?18:14),hint,empty?danger:muted,area.w-inset*2-20,2,touch?Font::Body:Font::Small);
            y+=hint_step;
        }
        return y;
    };
    int y=options(verify,true,verify_actions,verify_empty);
    const auto source_font = touch ? Font::Caption : Font::Small;
    const int help_y = y + (touch ? 18 : 16);
    if (!s.failed && has_references)
        wrap(verify.x+inset,help_y,reference_guide,muted,verify.w-2*inset,2,reference_font);
    else
        text(verify.x+inset,help_y,s.failed ? errorPresentation(s).summary : "No faces enrolled yet.",
            s.failed ? danger : muted,verify.w-2*inset,reference_font);
    y += reference_help_step;
    recognition_reference_area_={verify.x+14,y,strip_width,strip_height};
    reference_scroll_=std::clamp(reference_scroll_,0,reference_max_scroll_);
    const auto card_clip=scene_.clip;scene_.clip=scene_.clip.intersect(recognition_reference_area_);
    const int first_tile = reference_scroll_ / reference_tile_step;
    for (int i = first_tile; i < int(s.captured_faces.size()); ++i) {
        const int left = i * reference_tile_step - reference_scroll_;
        if (left >= strip_width) break;
        const Rect tile{recognition_reference_area_.x + left, y, reference_tile_width, 94};
        if(tile.intersect(scene_.clip).w==0)continue;
        button(tile,"","recognition-verify:"+std::to_string(i),0,enabled,Font::Small);
        const auto& row=s.captured_faces[i];const Rect portrait{tile.x+12,tile.y+5,56,56};
        if(row.photo)picture(portrait,row.photo.get(),nullptr,false,{});
        else {scene_.box(portrait,tint,16);scene_.dot(portrait.x+32,portrait.y+22,20,accent);scene_.box({portrait.x+16,portrait.y+36,32,23},accent,10);}
        text(tile.x+4,tile.y+80,row.id,ink,72,Font::Tiny,true);
    }
    scene_.clip=card_clip;
    y += strip_height;
    if (pager_height) {
        y += 2;
        button({verify.x+14,y,touch?48:44,pager_height},"<","recognition-prev",0,enabled&&reference_scroll_>0,source_font);
        button({verify.x+(touch?70:66),y,touch?48:44,pager_height},">","recognition-next",0,enabled&&reference_scroll_<reference_max_scroll_,source_font);
        y += pager_height;
    }
    y += enrollment_gap;
    const int gap = 16, w = (verify.w - 2 * inset - gap) / 2;
    button({verify.x+inset,y,w,enrollment_height},albumLabel(),"browse:reference-photo",enrollment_button,enabled,Font::LargeBold);
    button({verify.x+inset+w+gap,y,w,enrollment_height},chinese ? u8"相机录入" : "Use Camera","recognition-capture",enrollment_button,enabled,Font::LargeBold);
    y=options(live,false,live_actions,live_empty);
    button({live.x+inset,y+start_gap,live.w-2*inset,start_height},"Start liveness detection","recognition-liveness",1,enabled,touch?Font::Large:Font::Body);
    if (recognition_result_) {
        const auto& result = *recognition_result_;
        const int result_top = top + cards_height + result_gap;
        card({12, result_top, b.w - 24, result_height});
        const int text_right = fitted.w ? preview_right - fitted.w - result_gap : b.w - text_left;
        const auto color = result.outcome == DemoFlowOutcome::Passed ? accent :
            result.outcome == DemoFlowOutcome::Canceled ? muted : danger;
        const auto wash = result.outcome == DemoFlowOutcome::Passed ? tint :
            result.outcome == DemoFlowOutcome::Canceled ? 0xf0f1f4 : 0xffefed;
        const int text_width = text_right - text_left;
        const auto heading_font = measure_(result.message, Font::LargeBold) <= text_width - 8 ? Font::LargeBold : Font::Body;
        const int heading_width = std::min(text_width + 8, measure_(result.message, heading_font) + 24);
        scene_.box({text_left - 8, result_top + 12, heading_width, 36}, wash, 8);
        text(text_left, result_top + 37, result.message, color, text_width - 8, heading_font);
        int row = result_top + 68;
        const auto detail_font = touch ? Font::Body : Font::Small;
        const char* similarity_label = chinese ? u8"相似度" : "Similarity";
        const char* liveness_label = chinese ? u8"静默活体分数" : "Passive liveness score";
        const int label_width = std::max({result.reference_id.empty() ? 0 : measure_("Face ID", detail_font),
            result.similarity.empty() ? 0 : measure_(similarity_label, detail_font),
            result.liveness.empty() ? 0 : measure_(liveness_label, detail_font)});
        const int value_x = text_left + std::min(label_width + 12, text_width - 64);
        auto field = [&](const char* label, const std::string& value) {
            if (value.empty()) return;
            text(text_left, row, label, muted, value_x - text_left - 6, detail_font);
            text(value_x, row, value, ink, text_right - value_x, detail_font);
            row += field_step;
        };
        field("Face ID", result.reference_id);
        if (!result.reason.empty())
            row += wrap(text_left, row, result.reason, color, text_width, 3, detail_font) + 5;
        field(similarity_label, result.similarity);
        field(liveness_label, result.liveness);
        if (frame && fitted.w > 0)
            scene_.image({preview_right - fitted.w, result_top + preview_inset, fitted.w, fitted.h},
                frame->rgba.data(), frame->width, frame->height, false);
    }
    scene_.clip=old_clip;
    if(!notice_.empty())text(24,b.h-53,notice_,danger,b.w-48,touch?Font::Body:Font::Small);
    supportFooter(s,false);
}

void DemoUi::home(const ViewState& s, Rect b) {
    scene_.box(b, home_colors::background);
    text(28, 42, "HelloFace SDK", home_colors::text, b.w - 188, Font::Title);
    button({b.w - 142, 16, 114, 34}, "About", "website-about", 5);
    wrap(28, 70, "Offline | Private | Fast", home_colors::secondary, b.w - 56, 2);
    text(28, 94, deviceInfo(), home_colors::secondary, b.w - 300, Font::Small);
    if(!s.ready || s.busy)text(b.w-250,94,s.failed?"SDK unavailable":s.ready?"Preparing page...":"Starting SDK...",home_colors::secondary,222,Font::Small);
    const bool embedded=embeddedDisplay();const int entries=homePageCount(embedded);
    const HomeLayout layout(b.w, b.h, entries,embedded);
    home_max_scroll_ = layout.maxScroll();
    home_scroll_ = std::clamp(home_scroll_, 0, home_max_scroll_);
    const auto old_clip = scene_.clip;
    scene_.clip = layout.viewport;
    for (int i = 0; i < entries; ++i) {
        const auto& feature = homePageAt(i,embedded);
        const Rect r = layout.card(i, home_scroll_);
        if (!r.intersect(scene_.clip).h) continue;
        button(r, "", std::string("page:") + feature.route, 5, s.ready && !s.busy && !s.importing);
        const int arrow_x = r.x + r.w - 28, arrow_y = r.y + r.h / 2;
        const bool hover = s.ready && !s.busy && !s.importing && r.contains(pointer_x_, pointer_y_);
        const auto arrow_surface = hover ? home_colors::whiteOverlay(home_colors::hover, 20) : home_colors::arrow_surface;
        const auto arrow = hover ? home_colors::whiteOverlay(arrow_surface, 153) : home_colors::arrow;
        scene_.dot(arrow_x, arrow_y, 28, arrow_surface);
        scene_.line(arrow_x - 2, arrow_y - 4, arrow_x + 2, arrow_y, arrow, 2);
        scene_.line(arrow_x + 2, arrow_y, arrow_x - 2, arrow_y + 4, arrow, 2);
        if(layout.columns==1)text(r.x+14,r.y+27,feature.title,home_colors::text,r.w-60,Font::Large);
        else wrap(r.x+14,r.y+27,feature.title,home_colors::text,r.w-60,2,Font::Body);
        wrap(r.x + 14, r.y + (layout.columns == 1 ? 48 : 66), feature.description,
             hover ? home_colors::whiteOverlay(home_colors::hover, 191) : home_colors::surface_secondary,
             r.w - 60, layout.columns != 1 && layout.card_height < 110 ? 1 : 2, Font::Small);
    }
    scene_.clip = old_clip;
    supportFooter(s, true);
    if (!s.ready && s.failed) {
        button({b.w - 142, 56, 114, 34}, "Retry", "error-retry", 5);
        button({b.w - 266, 56, 114, 34}, "Details", "error-details", 5);
    }
    if (website_toast_visible_) {
        const char* locale = std::setlocale(LC_CTYPE, nullptr);
        const bool chinese = locale && std::string_view(locale).rfind("zh", 0) == 0;
        const std::string message = std::string(chinese ? "更多：" : "More: ") + websiteUrl;
        const int width = std::min(b.w - 32, measure_(message, Font::Body) + 32);
        const int x = (b.w - width) / 2;
        scene_.box({x, b.h - 160, width, 36}, dark, 8);
        text(x + 16, b.h - 137, message, surface, width - 32, Font::Body, true);
    }
}
void DemoUi::supportFooter(const ViewState& state, bool version_link) {
    const int width = scene_.width, bottom = scene_.height;
    const auto link_color = version_link ? home_colors::secondary : accent;
    if (version_link) {
        const std::string version = sdkLabel(state.runtime);
        const int exit_x = width - 142;
        const int version_width = std::min(std::max(40, exit_x - 144), measure_(version, Font::Small) + 24);
        button({16, bottom - 54, version_width, 34}, version, "website-version", 5, true, Font::Small);
        const int email_x = 16 + version_width + 12;
        text(email_x, bottom - 32, supportEmail, link_color, std::max(0, exit_x - email_x - 16), Font::Small, true);
        button({exit_x, bottom - 54, 114, 34}, "Exit Demo", "quit", 5);
        return;
    }
    const std::string version = "Demo " + state.runtime.demo + " | " + sdkLabel(state.runtime);
    text(28, bottom - 84, version, muted, width - 56, Font::Small);
    text(28, bottom - 58, supportEmail, link_color, width - 56, Font::Small);
    text(28, bottom - 30, projectUrl, link_color, width - 194, Font::Small);
    button({width - 142, bottom - 54, 114, 34}, "Exit Demo", "quit", version_link ? 5 : 0);
}
ErrorPresentation DemoUi::errorPresentation(const ViewState& state) const {
    if (!state.runtime.sdk_loaded) return {"SDK not loaded.", "Restore the complete SDK package, then retry.", "SDK_NOT_LOADED"};
    return presentError(state.failed || notice_.empty() ? state.status : notice_, state.initialization_status, state.system_error,
                        state.ready && cameraPage(page_) && state.initialization_status == HIFACE_STATUS_OK);
}
void DemoUi::startupFailure(const ViewState& state) {
    // The same compact view serves startup and runtime errors; support metadata
    // stays outside the card so even a short portrait screen keeps every link.
    //
    // 启动及运行错误共用紧凑页面；支持信息独立排布，短屏竖屏也不截断邮箱/链接。
    scene_.box({0, 0, scene_.width, scene_.height}, background);
    text(28, 42, state.runtime.app, ink, scene_.width - 56, Font::Title);
    const auto error = errorPresentation(state);
    const int w = std::min(scene_.width - 56, 660), x = (scene_.width - w) / 2;
    const int h = std::min(370, scene_.height - 210), y = std::max(78, (scene_.height - 110 - h) / 2);
    card({x, y, w, h});
    wrap(x + 24, y + 40, error.summary, danger, w - 48, 2, Font::Large);
    text(x + 24, y + 102, isAccessError(error.sdk_status) ? statusName(error.sdk_status) : error.code, danger, w - 48);
    wrap(x + 24, y + 144, error.advice, ink, w - 48, 2);
    if (error.clock) {
        text(x + 24, y + 208, deviceTime(), muted, w - 48, Font::Small);
        text(x + 24, y + 232, state.device_time_utc.empty() ? deviceTime(true) : state.device_time_utc, muted, w - 48, Font::Small);
    }
    const int gap = 10, bw = (w - 48 - gap * 2) / 3, by = y + h - 58;
    button({x + 24, by, bw, 38}, "Retry", "error-retry", 1);
    button({x + 24 + bw + gap, by, bw, 38}, "Back", "error-back", 0);
    button({x + 24 + (bw + gap) * 2, by, bw, 38}, "Copy diagnostics", "error-copy", 0);
    supportFooter(state, false);
}
void DemoUi::pageHeader(const ViewState& state, const std::string& title, bool camera_view) {
    const int width = scene_.width;
    const bool desktop=!embeddedDisplay();
    const int title_x=desktop?200:page_=="recognition"?104:118;
    if (camera_view && page_ == "camera") {
        // Float navigation over the preview; no header strip consumes camera space.
        //
        // 导航直接叠加在预览上，不再用整条标题底色遮挡相机画面。
        button({16, 12, 86, 36}, "< Back", "back", 4, state.ready && (!state.busy || state.importing));
        const int settings_width = measure_("Settings", Font::Body) + 24;
        button({width - 130 - settings_width, 12, settings_width, 36}, "Settings", "feature-settings", 4, content_enabled_);
        button({width - 122, 12, 106, 36}, camera_menu_ ? "Close menu" : "Menu", "camera-menu", 4,
               state.ready && !state.importing);
        return;
    }
    const int back_x=page_=="recognition"?8:16;
    button({back_x, 12, 86, 36}, "< Back", "back", camera_view ? 4 : 0,
           state.ready && (!state.busy || state.photo_search_busy || state.comparison_first_processing || state.comparison_second_processing || state.importing));
    const bool library_link = page_ == "image-search", library_menu = page_ == "gallery";
    const bool switch_camera = camera_view && page_ == "detection";
    if(desktop)button({110,12,74,36},"Home","go-home",0,state.ready && (!state.busy || state.can_cancel));
    text(title_x, 38, title, camera_view ? text_on_dark : ink, width-title_x-24-(library_link || library_menu || switch_camera ? 154 : 0), Font::Title);
    if (library_link) button({width - 154, 12, 138, 36}, "Face library", "page:gallery", 0, content_enabled_);
    if (library_menu) button({width-122,12,106,36},"Menu","library-menu",0,state.ready && !state.importing && !state.busy && !metadata_pending_);
    if (switch_camera) button({width - 154, 12, 138, 36}, "Switch camera", "next", 4, content_enabled_);
    if (!camera_view) {
        if (page_ == "recognition") return;
        if (page_ == "settings" && settings_tab_ == "search")
            text(24, 80, search_was_paused_ ? "Apply settings to return to paused search." : "Adjust the draft, then Apply to resume search.", muted, width - 48, Font::Body);
        else if (page_ != "gallery" && !(!embeddedDisplay() && (page_=="images" || page_=="image-search")))
            text(24, 80, demoPage(page_)->description, muted, width - 48, Font::Small);
        return;
    }
    if (page_ == "verification") {
        button({16, 60, 204, 34}, "Choose Face ID", "page:references", 4, content_enabled_);
        button({230, 60, 146, 34}, "Settings", "feature-settings", 4, content_enabled_);
        text(392, 82, state.reference.empty() ? "No Face ID selected" : state.reference, secondary_on_dark, width - 408, Font::Small);
    } else if (page_ == "detection" || page_ == "liveness") {
        button({16, 60, 146, 34}, "Settings", "feature-settings", 4, content_enabled_);
        text(180, 82, demoPage(page_)->description, secondary_on_dark, width - 196, Font::Small);
    } else text(16, 82, demoPage(page_)->description, secondary_on_dark, width - 32, Font::Small);
}
void DemoUi::camera(const ViewState& s, Rect b) {
    if (!embeddedDisplay()) { desktopCamera(s,b); return; }
    scene_.box(b, 0x101a29);
    const bool search_page = page_ == "camera";
    // Preserve the two caption rows; halve only the bottom padding (28 -> 14 px).
    //
    // 保留固定两行状态，仅将底部留白减半（28 -> 14 像素）。
    const int bottom_padding = search_page ? search_bottom_padding : 28;
    const int result_height = search_result_height + search_control_gap + search_button_height + bottom_padding;
    Rect preview = b;
    if (search_page) preview.h = std::max(80, b.h - result_height);
    static const std::vector<Box> no_boxes;
    if (!s.busy && s.image_first) picture(b, s.image_first.get(), nullptr, false, s.boxes);
    else if (s.frame && s.connected) picture(preview, nullptr, s.frame.get(), s.settings.mirror, !s.busy && (page_ == "camera" || page_ == "detection") ? s.liveBoxes() : no_boxes, search_page);
    else empty(b, "Connect a camera to begin", "Open Menu to choose a video device");

    const bool guided = page_ == "capture" || page_ == "enrollment" || page_ == "verification" || page_ == "liveness";
    if (guided) {
        const bool prompt_above = page_ == "verification" || page_ == "liveness";
        const int cx = b.w / 2;
        const int radius = std::max(40, std::min(b.w * 40 / 100, (b.h - 240) / 2));
        // Match Android's centered prompt above the ring. Reserve both header
        // rows in landscape so the instruction never overlaps navigation.
        //
        // 参考 Android，将提示居中放在圆框上方；横屏为两行导航预留空间，避免遮挡提示。
        const int cy = prompt_above ? std::max(b.h * 45 / 100, 144 + radius) : b.h * 45 / 100;
        const int top = cy - radius, bottom = cy + radius;
        scene_.box({0,0,b.w,std::max(0,top)},background);
        scene_.box({0,bottom,b.w,std::max(0,b.h-bottom)},background);
        for (int y = top; y < bottom; y += 2) {
            const double dy = y + 1 - cy;
            const int extent = int(std::sqrt(std::max(0.0, double(radius)*radius-dy*dy)));
            scene_.box({0,y,cx-extent,2},background); scene_.box({cx+extent,y,b.w-cx-extent,2},background);
            const auto guide_color = prompt_above ? accent : border;
            scene_.box({cx-extent,y,2,2},guide_color); scene_.box({cx+extent-2,y,2,2},guide_color);
        }
        button({16,12,86,40},"< Back","back",0,s.ready && !s.busy,Font::Caption);
        text(118,38,demoPage(page_)->title,ink,b.w-260,Font::Title);
        if (page_ == "liveness") button({b.w-150,12,134,40},"Switch camera","next",0,content_enabled_,Font::Caption);
        if (page_ == "verification") {
            button({16,60,204,40},"Choose Face ID","page:references",0,content_enabled_,Font::Caption);
            text(236,86,s.reference,muted,b.w-412,Font::Body);
            button({b.w-162,60,146,40},"Settings","feature-settings",0,content_enabled_,Font::Caption);
        } else if (page_ == "liveness") button({16,60,146,40},"Settings","feature-settings",0,content_enabled_,Font::Caption);
        const auto prompt = s.failed ? errorPresentation(s).summary : friendly(s.status);
        if (prompt_above) {
            scene_.box({24,top-48,b.w-48,38},s.failed?0xffefed:tint,12);
            text(36,top-22,prompt,s.failed?danger:accent,b.w-72,Font::Large,true);
        }
        else wrap(28,bottom+36,prompt,s.failed?danger:accent,b.w-56,b.h < 700 ? 2 : 3,Font::Large);
        if (s.mode == 'D' && !s.pending_enrollment && !s.flow_result_pending)
            button({16,b.h-64,150,46},"Try again","start-task",1,content_enabled_ && s.connected,Font::Caption);
        button({b.w-176,b.h-64,160,46},"Camera options","camera-menu",0,s.ready && !s.importing,Font::Caption);
    } else {
    // Camera feature pages share the kiosk renderer: the camera consumes the complete
    // portrait viewport and diagnostics stay in compact overlays.
    //
    // 各相机功能页共用全屏竖向渲染器，诊断信息放在紧凑叠加层中。
    if (!search_page) scene_.box({b.x, b.y, b.w, 160}, dark);
    pageHeader(s, demoPage(page_)->title, true);
    const int metric_width = std::max(70, (b.w - 32) / 4);
    const std::string metrics[] = {number(s.fps) + " FPS", number(s.analysis_fps) + " FPS",
        number(s.milliseconds) + " ms", std::to_string(page_ == "detection" ? s.liveBoxes().size() : s.count)};
    const char* metric_names[] = {"Preview", "Recognition", "Last analysis", page_ == "detection" ? "Faces" : "Library"};
    for (int i = 0; !search_page && i < 4; ++i) {
        const int x = b.x + 16 + i * metric_width;
        text(x, b.y + 124, metrics[i], i == 3 ? technology_green : text_on_dark, metric_width - 8, Font::Large);
        text(x, b.y + 147, metric_names[i], secondary_on_dark, metric_width - 8, Font::Body);
    }
    if (page_ == "capture" && s.aligned_preview && !s.busy) {
        const Rect preview{b.x + b.w - 190, b.y + b.h - 354, 168, 168};
        scene_.box(preview, dark, 8); picture(preview, s.aligned_preview.get(), nullptr, false, {});
        text(preview.x, preview.y - 8, "Aligned capture", text_on_dark, preview.w, Font::Small);
    }

    const int controls_y = b.y + b.h - bottom_padding - search_button_height;
    if (search_page) searchResults(s, {b.x, b.y + b.h - result_height, b.w, search_result_height});
    else {
        scene_.box({b.x, b.y + b.h - 164, b.w, 164}, dark);
        text(b.x + 18, b.y + b.h - 137, modeName(s.mode), technology_green, b.w - 36, Font::Large);
        wrap(b.x + 18, b.y + b.h - 108, friendly(s.status), text_on_dark, b.w - 36, 2, Font::Body);
    }
    if (search_page) {
        scene_.box({b.x, controls_y - 10, b.w, search_button_height + bottom_padding + 10}, dark);
        const bool reconnect = !s.connected || s.camera_stalled;
        const bool start_search = reconnect || s.mode != 'S';
        const int count = start_search ? 4 : 3, gap = 6;
        const int action_width = (b.w - 24 - gap * (count - 1)) / count;
        const Font font = start_search ? Font::Body : Font::Large;
        int x = b.x + 12;
        auto action = [&](const std::string& label, const std::string& id, bool enabled, int style = 4) {
            button({x, controls_y, action_width, search_button_height}, label, id, style, enabled, font);
            x += action_width + gap;
        };
        action("Enroll", "page:enrollment", content_enabled_);
        action("Face library", "page:gallery", content_enabled_);
        action(s.settings.mirror ? "Mirror on" : "Mirror off", "mirror", content_enabled_, s.settings.mirror ? 2 : 4);
        if (start_search) action(reconnect ? "Reconnect" : s.mode == 'P' ? "Resume" : "Start search", "start-task", content_enabled_);
    } else {
        const int action_width = (b.w - 48) / 3;
        button({b.x + 12, controls_y, action_width, 46}, "Try again", "start-task", 4,
            content_enabled_ && s.connected && s.mode == 'D' && !s.pending_enrollment && !s.flow_result_pending &&
            (selected_task_ != "V" || !s.reference.empty()), Font::Large);
        button({b.x + 24 + action_width, controls_y, action_width, 46}, s.settings.mirror ? "Mirror on" : "Mirror off", "mirror",
            s.settings.mirror ? 2 : 4, content_enabled_, Font::Large);
        button({b.x + 36 + action_width * 2, controls_y, action_width, 46}, camera_menu_ ? "Close menu" : "Menu", "camera-menu", 4,
            s.ready && !s.importing, Font::Large);
    }

    }
    if (!camera_menu_) return;
    const int menu_h = (page_ == "detection" || page_ == "capture" || page_ == "enrollment") ? 292 : 248;
    const int menu_y = search_page ? b.y + 60 : b.y + b.h - 86 - menu_h;
    scene_.box({b.x + 12, menu_y, b.w - 24, menu_h}, 0x253342, 14);
    text(b.x + 32, menu_y + 32, "Camera options", text_on_dark, b.w - 64, Font::Title);
    const int x = b.x + 32, w = b.w - 64;
    field({x, menu_y + 48, w - 224, 56}, "device", "Camera device", s.device, !s.busy && s.fixed_camera_device.empty());
    button({x + w - 212, menu_y + 69, 96, 34}, "Connect", "connect", 1, content_enabled_);
    button({x + w - 106, menu_y + 69, 106, 34}, "Next", "next", 0, content_enabled_ && s.fixed_camera_device.empty());
    text(x, menu_y + 126, s.camera, secondary_on_dark, w, Font::Small);
    button({x, menu_y + 148, w, 34}, s.failed ? "Error details" : "Stop this workflow",
           s.failed ? "error-details" : "mode:X", 0, s.failed || content_enabled_ && s.mode != 'D');
    if (page_ == "verification") {
        text(x, menu_y + 212, s.reference.empty() ? "Select a Face ID using Choose reference above." : "Reference: " + s.reference,
             secondary_on_dark, w - 96, Font::Small);
        button({x + w - 86, menu_y + 192, 86, 32}, "Clear", "clear-reference", 0, content_enabled_ && !s.reference.empty());
    }
    if (page_ == "detection" || page_ == "capture" || page_ == "enrollment")
        button({x, menu_y + 206, w, 34}, page_ == "detection" ? "Detect a photo" : page_ == "capture" ? albumLabel() : "Capture a photo for enrollment", "browse:feature-photo", 0, content_enabled_);

}
// Reuse the existing workflow/confirmation state; only rearrange the desktop controls.
//
// 继续复用原工作流和确认状态，仅为横屏桌面重新排布控件。
void DemoUi::desktopCamera(const ViewState& s, Rect b) {
    scene_.box(b,background);
    const bool recognition_flow = page_ == "verification" || page_ == "liveness";
    const bool guided=page_=="capture" || page_=="enrollment" || recognition_flow;
    const bool navigate=s.ready && !s.importing && !s.pending_enrollment && (!s.busy || s.can_cancel);
    button({16,12,86,36},"< Back","back",0,navigate);
    button({110,12,74,36},"Home","go-home",0,navigate);
    text(200,38,demoPage(page_)->title,ink,b.w-656,Font::Title);
    button({b.w-440,12,146,36},"Switch camera","next",0,content_enabled_ && s.fixed_camera_device.empty());
    button({b.w-282,12,124,36},"Settings","feature-settings",0,content_enabled_ && page_!="capture" && page_!="enrollment");
    button({b.w-146,12,130,36},camera_menu_?"Close menu":"Camera options","camera-menu",0,s.ready && !s.importing);
    const Rect stage{16,64,b.w-344,b.h-138}, side{b.w-312,64,296,b.h-138};
    const bool live = s.frame && s.connected;
    const bool photo = !s.busy && s.image_first;
    const bool portrait = s.settings.camera_rotation % 180 != 0;
    const int frame_width = photo ? s.image_first->width : live ? s.frame->width : portrait ? 3 : 4;
    const int frame_height = photo ? s.image_first->height : live ? s.frame->height : portrait ? 4 : 3;
    const Rect preview = fitImage({stage.x+10,stage.y+10,stage.w-20,stage.h-20},frame_width,frame_height);
    card(stage);card(side);
    scene_.box(preview,dark,8);
    static const std::vector<Box> no_boxes;
    if(!s.busy && s.image_first)picture(preview,s.image_first.get(),nullptr,false,s.boxes);
    else if(s.frame && s.connected)picture(preview,nullptr,s.frame.get(),s.settings.mirror,
        !s.busy && (page_=="detection" || page_=="camera")?s.liveBoxes():no_boxes);
    else empty(preview,"Camera unavailable",page_=="detection" || page_=="capture" || page_=="enrollment"?
        "Use Reconnect or Choose a photo to continue.":"Use Reconnect or Camera options to select a device.");
    if(guided && s.connected && !s.image_first) {
        const int radius=std::max(32,std::min(preview.w,preview.h)/2-24),cx=preview.x+preview.w/2,cy=preview.y+preview.h/2;
        for(int y=preview.y;y<preview.y+preview.h;y+=2){const double dy=y+1-cy;const int extent=std::abs(dy)<radius?int(std::sqrt(double(radius)*radius-dy*dy)):0;
            scene_.box({preview.x,y,cx-extent-preview.x,2},background);scene_.box({cx+extent,y,preview.x+preview.w-cx-extent,2},background);
            if(extent){
                const auto guide_color = recognition_flow ? accent : border;
                scene_.box({cx-extent,y,2,2},guide_color);scene_.box({cx+extent-2,y,2,2},guide_color);
            }}
    }
    const int x=side.x+16,w=side.w-32;
    const auto panel_y=[&](int offset){return side.y+int(offset*std::min(1.0,side.h/462.0));};
    text(x,panel_y(30),s.image_first?"Photo result":s.mode=='P'?"Search paused":demoPage(page_)->title,ink,w,Font::Large);
    const std::string dimensions = live ? std::to_string(s.frame->width)+" × "+std::to_string(s.frame->height)+" · " : "";
    if (recognition_flow) {
        const int prompt_top = panel_y(54);
        const int prompt_height = std::min(92, std::max(54, panel_y(242) - prompt_top));
        scene_.box({x,prompt_top,w,prompt_height},s.failed ? 0xffefed : tint,10);
        wrap(x+12,prompt_top+24,s.failed ? errorPresentation(s).summary : friendly(s.status),
            s.failed ? danger : accent,w-24,prompt_height >= 84 ? 4 : 2,Font::Body);
    } else {
        text(x,panel_y(64),"Preview: "+dimensions+number(s.fps)+" FPS",muted,w);
        text(x,panel_y(94),"Analysis: "+number(s.analysis_fps)+" FPS / "+number(s.milliseconds)+" ms",muted,w,Font::Small);
        text(x,panel_y(126),page_=="detection"?"Faces: "+std::to_string(s.liveBoxes().size()):"Library: "+std::to_string(s.count),accent,w);
        wrap(x,panel_y(168),s.failed?errorPresentation(s).summary:page_=="camera" && s.count==0?"Your library is empty. Enroll a face or import features from Face library.":friendly(s.status),s.failed?danger:accent,w,side.h<440?3:5,Font::Body);
    }
    if(page_=="camera") {
        const bool liveness=!s.settings.search_multi && s.settings.search_liveness;
        text(x,panel_y(280),s.settings.search_multi?"M:N | Liveness off":liveness?"1:N | Liveness on":"1:N | Liveness off",muted,w,Font::Small);
        if(!s.failed && s.connected && !s.camera_stalled && s.mode=='S') {
            const Box* best=nullptr;
            for(const auto& box:s.liveBoxes())if(box.similarity && std::isfinite(*box.similarity) && (!best || *box.similarity>*best->similarity))best=&box;
            if(best) {
                wrap(x,panel_y(316),best->matched?best->face_id:"No match",best->matched?accent:danger,w,2,Font::Large);
                text(x,panel_y(374),"Similarity: "+number(*best->similarity*100,2)+"%",ink,w);
                if(liveness && best->liveness)text(x,panel_y(408),"Liveness: "+number(*best->liveness*100,2)+"%",muted,w,Font::Small);
            }
        }
    }
    if(page_=="verification") {
        button({x,panel_y(278),w,36},"Choose Face ID","page:references",0,content_enabled_);
        wrap(x,panel_y(342),s.reference.empty()?"Select a captured Face ID.":"Face ID: "+s.reference,muted,w,2,Font::Small);
    }
    if(s.failed)button({x,side.y+side.h-46,w,32},"Error details","error-details",0);
    const int y=b.h-58;
    if(page_=="camera") {
        const bool reconnect=!s.connected || s.camera_stalled;
        button({16,y,160,42},reconnect?"Reconnect":s.mode=='S'?"Pause search":s.mode=='P'?"Resume search":"Start search",reconnect?"restart-camera":s.mode=='S'||s.mode=='P'?"pause":"start-task",1,content_enabled_);
        button({188,y,160,42},"Enroll","page:enrollment",0,content_enabled_);
        button({360,y,160,42},"Face library","page:gallery",0,content_enabled_);
    } else {
        const bool restart=bool(s.image_first) || !s.connected || s.camera_stalled || s.mode!='D' || page_=="detection";
        const std::string label=s.image_first?"Use camera":!s.connected || s.camera_stalled?"Reconnect":page_=="detection"?"Restart camera":s.mode=='D'?"Start again":"Restart workflow";
        button({16,y,160,42},label,restart?"restart-camera":"start-task",1,content_enabled_ && !s.pending_enrollment && !s.flow_result_pending);
        if(page_=="detection" || page_=="capture" || page_=="enrollment")button({188,y,200,42},page_=="capture"?albumLabel():"Choose a photo","browse:feature-photo",0,s.ready && !s.importing);
        if(guided)button({page_=="capture" || page_=="enrollment"?400:188,y,120,42},"Stop","mode:X",0,content_enabled_ && s.mode!='D');
    }
    button({b.w-200,y,184,42},s.settings.mirror?"Mirror on":"Mirror off","mirror",s.settings.mirror?2:0,content_enabled_ && !s.image_first);
    if(!camera_menu_)return;
    const Rect menu{std::max(16,b.w-620),60,std::min(604,b.w-32),250};card(menu);
    text(menu.x+20,menu.y+30,"Camera options",ink,menu.w-40,Font::Large);
    field({menu.x+20,menu.y+46,menu.w-256,56},"device","Camera device",s.device,!s.busy && s.fixed_camera_device.empty());
    button({menu.x+menu.w-224,menu.y+67,96,34},"Connect","connect",1,content_enabled_);
    button({menu.x+menu.w-116,menu.y+67,96,34},"Next","next",0,content_enabled_ && s.fixed_camera_device.empty());
    wrap(menu.x+20,menu.y+128,s.camera,muted,menu.w-40,2,Font::Small);
    button({menu.x+20,menu.y+180,menu.w-40,38},"Stop this workflow","mode:X",0,content_enabled_ && s.mode!='D');
}
void DemoUi::photos(const ViewState& s, Rect b) {
    const bool picker_enabled = s.ready && !s.importing;
    const int width = (b.w - 16) / 2;
    const int score_height = s.comparison_similarity ? 60 : 0;
    const int card_height = std::min(width + 82, b.h - 64 - score_height);
    const int side = std::max(40, std::min(width - 24, card_height - 102));
    for (int slot = 0; slot < 2; ++slot) {
        const int x = b.x + slot * (width + 16);
        card({x, b.y, width, card_height});
        text(x + 16, b.y + 28, slot ? "Photo 2" : "Photo 1", ink, width - 32);
        const Rect preview{x + (width - side) / 2, b.y + 48, side, side};
        const auto* image = slot ? s.image_second.get() : s.image_first.get();
        picture(preview, image, nullptr, false, {});
        const bool processing = slot ? s.comparison_second_processing : s.comparison_first_processing;
        const auto& error = slot ? s.comparison_second_error : s.comparison_first_error;
        wrap(x + 16, b.y + card_height - 34, processing ? "Processing photo..." : !error.empty() ? friendly(error) : image ? "Click to change photo" : "Click to choose photo",
             error.empty() ? muted : danger, width - 32, 2, Font::Small);
        controls_.push_back({preview, slot ? "browse:photo-b" : "browse:photo-a", "", picker_enabled});
    }
    if (s.comparison_similarity) {
        const std::string result = "Similarity " + number(*s.comparison_similarity * 100, 2) + "%";
        text(b.x + std::max(0, (b.w - measure_(result, Font::Large)) / 2), b.y + card_height + 36, result, accent, b.w, Font::Large);
    }
    button({b.x, b.y + b.h - 46, b.w, 46}, "Compare", "image:compare", 1,
           content_enabled_ && s.comparison_first_ready && s.comparison_second_ready);
}
void DemoUi::imageSearch(const ViewState& s, Rect b) {
    if (image_search_generation_ != s.photo_search_generation) { image_search_generation_ = s.photo_search_generation; selected_image_face_ = image_face_offset_ = 0;copied_=false; }
    const bool picker_enabled = s.ready && !s.importing && (!s.busy || s.photo_search_busy);
    card({b.x, b.y, b.w, 116});
    field({b.x + 16, b.y + 14, b.w - 326, 56}, "search-path", "Photo to search (Enter to search)", "", picker_enabled);
    button({b.x + b.w - 298, b.y + 35, 78, 34}, "Browse", "browse:search-path", values_["search-path"].empty() ? 1 : 0, picker_enabled);
    button({b.x + b.w - 210, b.y + 35, 98, 34}, "Search", "image-search", 1, picker_enabled && !values_["search-path"].empty());
    button({b.x + b.w - 102, b.y + 35, 86, 34}, "Cancel", "cancel-image-search", 0, s.photo_search_busy);
    text(b.x + 16, b.y + 96, "All groups | Top-1 " + number(HIFACE_DEFAULT_VERIFICATION_THRESHOLD, 2) + " | up to 10 faces | no liveness", muted, b.w - 188, Font::Small);
    if (embeddedDisplay() && b.w < 720 && scene_.height > scene_.width) {
        const int count = s.photo_search ? int(s.photo_search->faces.size()) : 0;
        const int top = b.y + 132, height = b.h - 132, strip = count ? 182 : 0;
        const Rect photo_card{b.x,top,b.w,height-strip}; card(photo_card);
        text(b.x+16,top+28,"Selected photo",ink,b.w-32);
        const Rect preview{b.x+12,top+44,b.w-24,photo_card.h-56};
        selected_image_face_ = std::clamp(selected_image_face_,0,std::max(0,count-1));
        std::vector<Box> boxes;
        if (s.search_photo) {
            for (int i=0;i<count;++i) {
                const auto& face = s.photo_search->faces[i];
                boxes.push_back({face.x,face.y,face.width,face.height,face.label,face.matched(),{},i==selected_image_face_});
            }
            picture(preview,s.search_photo.get(),nullptr,false,boxes);
        } else empty(preview,s.photo_search_busy?"Searching photo...":"Select a photo","Click here or Browse to choose a photo.");
        imagePhotoControls(preview,s,picker_enabled);
        if (count) {
            image_face_rows_ = std::max(1,(b.w-54)/122);
            image_face_offset_ = selected_image_face_/image_face_rows_*image_face_rows_;
            const int row_y=top+height-strip+14;
            image_result_area_={b.x,row_y,b.w,strip};
            for(int i=image_face_offset_;i<std::min(count,image_face_offset_+image_face_rows_);++i) {
                const auto& face=s.photo_search->faces[i];const Rect row{b.x+38+(i-image_face_offset_)*122,row_y,112,142};
                card(row);if(i==selected_image_face_)scene_.box({row.x+2,row.y+2,row.w-4,3},accent);
                if(!face.preview.rgba.empty())picture({row.x+20,row.y+8,72,72},&face.preview,nullptr,false,{});
                else {scene_.box({row.x+20,row.y+8,72,72},0xe9edf2,8);text(row.x+50,row.y+52,"?",muted,24,Font::Large);}
                wrap(row.x+6,row.y+100,face.label,face.matched()?accent:muted,row.w-12,2,Font::Small);
                controls_.push_back({row,"image-face:"+std::to_string(i),"",content_enabled_});
            }
            button({b.x,row_y+48,30,34},"<","image-faces-prev:"+std::to_string(image_face_rows_),0,content_enabled_&&image_face_offset_>0);
            button({b.x+b.w-30,row_y+48,30,34},">","image-faces-next:"+std::to_string(image_face_rows_),0,content_enabled_&&image_face_offset_+image_face_rows_<count);
        }
        return;
    }
    const int y = b.y + 132, h = b.h - 132, side = 260, w = b.w - side - 16, sx = b.x + w + 16;
    const int count = s.photo_search ? int(s.photo_search->faces.size()) : 0;
    const bool desktop = !embeddedDisplay();
    const int details_height = desktop && count ? 112 : 0;
    image_face_rows_ = std::max(desktop ? 1 : 2, std::min(10, (h - 94 - details_height) / 76));
    image_result_area_ = {sx, y + 48 + details_height, side, h - 48 - details_height};
    selected_image_face_ = std::clamp(selected_image_face_, 0, std::max(0, count - 1));
    image_face_offset_ = (selected_image_face_ / image_face_rows_) * image_face_rows_;
    card({b.x, y, w, h}); text(b.x + 16, y + 28, "Selected photo", ink, w - 138);
    button({b.x+w-134,y+8,118,28}, copied_?"Copied":"Copy result", "copy-result", copied_?2:0, count > 0 && !s.photo_search_busy, Font::Small);
    const Rect preview{b.x + 12, y + 48, w - 24, h - (count && !desktop ? 156 : 60)};
    std::vector<Box> boxes;
    if (count) for (int i = 0; i < count; ++i) {
        const auto& f = s.photo_search->faces[i];
        boxes.push_back({f.x, f.y, f.width, f.height, "#" + std::to_string(i+1), f.matched(), {}, i == selected_image_face_});
    }
    if (s.search_photo) picture(preview, s.search_photo.get(), nullptr, false, boxes);
    else empty(preview, s.photo_search_busy ? "Searching photo..." : "Choose a photo to search", "Browse to select a local photo. No camera needed.");
    imagePhotoControls(preview,s,picker_enabled);
    card({sx, y, side, h});
    if (count) {
        const auto& selected = s.photo_search->faces[selected_image_face_];
        const bool technical_error = (selected.capture_status != HIFACE_STATUS_OK && selected.capture_status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL) || selected.search_status != HIFACE_STATUS_OK;
        const uint32_t tone = selected.matched() ? accent : technical_error ? danger : 0x9b6b16;
        const int top = desktop ? y+44 : y+h-92, dx=desktop?sx+16:b.x+16, dw=desktop?side-32:w-32;
        if(!desktop)scene_.box({dx, top-5, dw, 1}, border);
        const std::string selected_status = selected.matched() ? "Matched" : technical_error ? "Error" : selected.capture_status == HIFACE_STATUS_IMAGE_FACE_TOO_SMALL ? "Small face" : "No match";
        text(dx, top+14, "Face " + std::to_string(selected_image_face_+1) + " of " + std::to_string(count) + "  /  " + selected_status, tone, dw, Font::Small);
        wrap(dx, top+38, selected.label, ink, dw, 2);
        const auto metadata = selected.matched() ? "Group: " + (selected.matches.front().group.empty() ? "-" : selected.matches.front().group) + "   Tag: " + (selected.matches.front().tag.empty() ? "-" : selected.matches.front().tag) : "Click a thumbnail or use arrow keys to select a face.";
        text(dx, top+77, metadata, muted, dw, Font::Small);
    }
    text(sx + 16, y + 28, "Faces: " + std::to_string(count), ink, 106);
    text(sx + 128, y + 28, "Matched: " + std::to_string(s.photo_search ? s.photo_search->matched : 0), accent, side - 144, Font::Small);
    if (!count) {
        wrap(sx + 16, y + 75, s.photo_search_busy ? "Detecting faces and searching the library. You can choose another photo or cancel." : s.photo_search ? "No faces found. Try a clear, upright photo." : "Choose one photo to search every detected face.", muted, side - 32, 5);
        if (s.photo_search && s.photo_search->library_count == 0) wrap(sx + 16, y + 186, "Your library is empty. Open Face library to enroll or import features.", 0x9b6b16, side - 32, 4, Font::Small);
        return;
    }
    for (int i = image_face_offset_; i < std::min(count, image_face_offset_ + image_face_rows_); ++i) {
        const auto& f = s.photo_search->faces[i]; const Rect row{sx + 12, y + 48 + details_height + (i-image_face_offset_) * 76, side - 24, 70};
        const bool selected = i == selected_image_face_;
        const bool failed = (f.capture_status != HIFACE_STATUS_OK && f.capture_status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL) || f.search_status != HIFACE_STATUS_OK;
        const uint32_t tone = f.matched() ? accent : failed ? danger : 0x9b6b16;
        scene_.box(row, selected || keyboard_focus_ == "image-face:" + std::to_string(i) ? accent : border, 8);
        scene_.box({row.x+1, row.y+1, row.w-2, row.h-2}, selected ? tint : row.contains(pointer_x_,pointer_y_) ? 0xf2f7f5 : surface, 7);
        if (!f.preview.rgba.empty()) picture({row.x+7, row.y+7, 56, 56}, &f.preview, nullptr, false, {});
        else { scene_.box({row.x+7, row.y+7, 56, 56}, 0xe9edf2, 6); text(row.x+29, row.y+42, "?", muted, 22); }
        text(row.x+73, row.y+20, "Face " + std::to_string(i+1), muted, 64, Font::Small);
        scene_.box({row.x+row.w-82,row.y+7,74,18}, f.matched() ? tint : failed ? 0xffeeeb : 0xfff4dc, 4);
        text(row.x+row.w-77,row.y+20,f.matched() ? "Matched" : failed ? "Error" : f.capture_status==HIFACE_STATUS_IMAGE_FACE_TOO_SMALL ? "Small face" : "No match",tone,64,Font::Small);
        wrap(row.x+73, row.y+40, f.label, tone, row.w-83, 2, Font::Small);
        controls_.push_back({row, "image-face:" + std::to_string(i), "", content_enabled_});
    }
    button({sx+12, y+h-36, 76, 26}, "Previous", "image-faces-prev:" + std::to_string(image_face_rows_), 0, content_enabled_ && image_face_offset_ > 0);
    text(sx+98, y+h-18, std::to_string(image_face_offset_+1) + "-" + std::to_string(std::min(count,image_face_offset_+image_face_rows_)) + " / " + std::to_string(count), muted, 68, Font::Small);
    button({sx+side-80, y+h-36, 68, 26}, "Next", "image-faces-next:" + std::to_string(image_face_rows_), 0, content_enabled_ && image_face_offset_+image_face_rows_ < count);
}
void DemoUi::library(const ViewState& s, Rect b) {
    if (s.gallery_revision != library_revision_) { library_revision_=s.gallery_revision;library_scroll_=0;library_more_pending_=library_clear_pending_=false; }
    if (library_more_pending_ && s.gallery_attempt > library_attempt_ && !s.busy) library_more_pending_=false;
    if (s.gallery_query_id.empty()) library_clear_pending_=false;
    if (library_menu_) {
        card({b.x+b.w-340,b.y,340,256});
        const int x=b.x+b.w-324;
        button({x,b.y+16,308,36},"Enroll a face","page:enrollment",1,content_enabled_);
        button({x,b.y+62,308,36},"Refresh","library-refresh",0,content_enabled_);
        button({x,b.y+108,308,36},"Import synthetic features (10k)","import-demo",0,content_enabled_ && !s.demo_features.empty());
        button({x,b.y+154,308,36},"Import local image folder","library-import-images",0,content_enabled_);
        button({x,b.y+200,308,36},"Import / export HF1 files","library:transfer",0,content_enabled_);
        return;
    }
    if (library_tab_ == "transfer") {
        card({b.x, b.y, b.w, b.h}); text(b.x + 20, b.y + 32, "Move your face library", ink, b.w - 40);
        wrap(b.x + 20, b.y + 57, "Import Android-compatible HF1 JSON or a local image folder. Export keeps the original HF1 features.", muted, b.w - 40, 2, Font::Small);
        field({b.x + 20, b.y + 94, b.w - 132, 56}, "exchange-path", "JSON file or image directory", s.data_directory + "/features.json", !s.importing && !s.busy);
        button({b.x + b.w - 96, b.y + 115, 76, 34}, "Browse", "browse:exchange-path", 0, content_enabled_);
        const bool path = !values_["exchange-path"].empty(); const int bw = (b.w - 56) / 3;
        button({b.x + 20, b.y + 172, bw, 36}, "Import HF1 JSON", "import-features", 1, content_enabled_ && path);
        button({b.x + 28 + bw, b.y + 172, bw, 36}, "Import image folder", "import-images", 0, content_enabled_ && path);
        button({b.x + 36 + bw * 2, b.y + 172, bw, 36}, "Export all JSON", "export", 0, content_enabled_ && path);
        const int py = b.y + 240; text(b.x + 20, py, s.importing ? "Import in progress" : "Import progress", ink, b.w - 40);
        const double fraction = s.import_total ? std::min(1.0, double(s.import_processed) / s.import_total) : 0;
        scene_.box({b.x + 20, py + 18, b.w - 40, 8}, 0xe9eef1, 4); if (fraction > 0) scene_.box({b.x + 20, py + 18, int((b.w - 40) * fraction), 8}, accent, 4);
        text(b.x + 20, py + 56, std::to_string(s.import_processed) + " / " + std::to_string(s.import_total) + " processed   |   Saved " + std::to_string(s.import_saved) + "   Skipped " + std::to_string(s.import_failed), muted, b.w - 40, Font::Small);
        button({b.x + 20, py + 76, 154, 34}, "Stop import", "cancel-import", 3, s.importing && !s.busy);
        if (!s.demo_features.empty()) button({b.x + 190, py + 76, 210, 34}, "Synthetic sample (10k)", "import-demo", 0, content_enabled_);
        if (b.h > 408) wrap(b.x + 20, b.y + b.h - 42, "Imports add or replace matching IDs; stopping preserves completed batches. Export writes the complete library, even during an ID lookup.", muted, b.w - 40, 2, Font::Small);
        return;
    }

    card({b.x,b.y,b.w,78});
    field({b.x+16,b.y+8,b.w-208,56},"query-id","Exact Face ID","",content_enabled_);
    button({b.x+b.w-184,b.y+29,72,34},"Clear","gallery-clear",0,content_enabled_ && !values_["query-id"].empty());
    button({b.x+b.w-104,b.y+29,88,34},"Find","gallery-load",1,content_enabled_);
    std::string summary=s.gallery_query_id.empty()?"Total: "+std::to_string(s.count)+" faces":"Exact ID lookup";
    if(!s.importing && s.status.rfind("Import ",0)==0)summary+=" | "+s.status;
    else if(s.status.rfind("Metadata updated:",0)==0)summary+=" | Metadata saved";
    else if(s.status.rfind("Deleted ",0)==0)summary+=" | "+s.status;
    text(b.x+12,b.y+101,s.busy ? "Loading faces..." : s.failed ? friendly(s.status) : summary,s.failed?danger:muted,b.w-24,Font::Small);
    library_area_={b.x,b.y+118,b.w,b.h-118};
    if (s.importing) {
        card({b.x,library_area_.y,b.w,112});
        text(b.x+16,library_area_.y+26,"Import in progress",ink,b.w-180);
        text(b.x+16,library_area_.y+52,std::to_string(s.import_processed)+" / "+std::to_string(s.import_total)+" processed; saved "+std::to_string(s.import_saved)+", skipped "+std::to_string(s.import_failed),muted,b.w-32,Font::Small);
        const int progress=s.import_total?int(double(b.w-32)*std::min(1.0,double(s.import_processed)/s.import_total)):0;
        scene_.box({b.x+16,library_area_.y+70,b.w-32,8},border,4);if(progress)scene_.box({b.x+16,library_area_.y+70,progress,8},accent,4);
        button({b.x+b.w-160,library_area_.y+14,144,34},"Stop import","cancel-import",3,!s.busy);
        library_area_.y+=124;library_area_.h-=124;
    }
    const bool table = !embeddedDisplay();
    const int row_step = table ? 52 : 98;
    const int id_width = (b.w-368)*40/100, group_width = (b.w-368)*28/100, tag_width = b.w-368-id_width-group_width;
    if (table) {
        text(b.x+12,library_area_.y+18,"Face ID",muted,id_width,Font::Small);
        text(b.x+12+id_width,library_area_.y+18,"Group",muted,group_width,Font::Small);
        text(b.x+12+id_width+group_width,library_area_.y+18,"Tag",muted,tag_width,Font::Small);
        text(b.x+b.w-344,library_area_.y+18,"Updated",muted,164,Font::Small);
        library_area_.y+=30;library_area_.h-=30;
    }
    gallery_rows_=std::max(1,(library_area_.h-38)/row_step);
    const int loaded=int(s.gallery.size()), max_scroll=std::max(0,loaded-gallery_rows_);
    library_scroll_=std::clamp(library_scroll_,0,max_scroll);
    if (!loaded) {
        const int y=library_area_.y+std::max(28,(library_area_.h-110)/2);
        text(b.x+24,y,s.busy?"Loading faces...":s.failed?"Unable to load the library":!s.gallery_query_id.empty()?"This ID was not found":"No faces yet",s.failed?danger:ink,b.w-48,Font::Large);
        wrap(b.x+24,y+38,s.failed?"Open Menu and Refresh to try again.":!s.gallery_query_id.empty()?"Check the full ID, or clear the search to see all faces.":"Enroll a face, import local photos, or use Menu for HF1 exchange.",muted,b.w-48,3);
        if(!s.busy && !s.failed && !s.importing && s.gallery_query_id.empty()) {
            button({b.x+24,y+110,180,38},"Enroll a face","page:enrollment",1,content_enabled_);
            button({b.x+216,y+110,200,38},"Import images","library-import-images",0,content_enabled_);
        }
    }
    for(int i=library_scroll_;i<std::min(loaded,library_scroll_+gallery_rows_);++i) {
        const auto& person=s.gallery[i];const Rect row{b.x,library_area_.y+(i-library_scroll_)*row_step,b.w,row_step-8};card(row);
        if (table) {
            if (person.photo) scene_.image({row.x+8,row.y+5,32,32},person.photo->rgba.data(),person.photo->width,person.photo->height,false);
            text(row.x+48,row.y+27,person.id,ink,id_width-48);
            text(row.x+12+id_width,row.y+27,person.group.empty()?"-":person.group,muted,group_width-12,Font::Small);
            text(row.x+12+id_width+group_width,row.y+27,person.tag.empty()?"-":person.tag,muted,tag_width-12,Font::Small);
            std::string updated="-";
            if(person.updated>0){const time_t seconds=person.updated/1000;std::tm date{};char buffer[32]{};if(localtime_r(&seconds,&date)&&std::strftime(buffer,sizeof(buffer),"%Y-%m-%d %H:%M",&date))updated=buffer;}
            text(row.x+row.w-344,row.y+27,updated,muted,164,Font::Small);
            button({row.x+row.w-170,row.y+6,72,32},"Edit","gallery-edit:"+person.id,0,content_enabled_);
            button({row.x+row.w-90,row.y+6,78,32},"Delete","gallery-delete:"+person.id,3,content_enabled_);
            continue;
        }
        if (person.photo) scene_.image({row.x+14,row.y+23,40,40},person.photo->rgba.data(),person.photo->width,person.photo->height,false);
        else {
            scene_.box({row.x+14,row.y+23,40,40},tint,20);
            scene_.box({row.x+28,row.y+31,12,12},accent,6);scene_.box({row.x+23,row.y+46,22,12},accent,6);
        }
        wrap(row.x+70,row.y+26,person.id,ink,row.w-248,2);
        const std::string metadata="Group: "+(person.group.empty()?"Ungrouped":person.group)+(person.tag.empty()?"":"  |  Tag: "+person.tag);
        text(row.x+70,row.y+72,metadata,muted,row.w-248,Font::Small);
        button({row.x+row.w-170,row.y+24,72,40},"Edit","gallery-edit:"+person.id,0,content_enabled_);
        button({row.x+row.w-90,row.y+24,78,40},"Delete","gallery-delete:"+person.id,3,content_enabled_);
    }
    if (loaded) text(b.x+12,library_area_.y+library_area_.h-12,std::to_string(loaded)+" loaded  |  Scroll or drag to browse",muted,b.w-174,Font::Small);
    if (s.gallery_has_more || library_more_pending_) button({b.x+b.w-150,library_area_.y+library_area_.h-34,150,30},library_more_pending_?"Loading...":"Load more","gallery-more",0,content_enabled_ && !library_more_pending_);
    if (max_scroll) {
        const int track=std::max(1,library_area_.h-40),thumb=std::max(24,track*gallery_rows_/loaded);
        scene_.box({b.x+b.w-4,library_area_.y+(track-thumb)*library_scroll_/max_scroll,3,thumb},0xb9c4c1,2);
    }
    if (!s.gallery_query_id.empty() && trimText(values_["query-id"]).empty() && !s.busy && !s.importing && !library_clear_pending_ && !metadata_dialog_ && !confirming_ && !browsing_) {
        library_clear_pending_=true;emit("gallery",{"0","","",""});
    } else if (loaded && library_scroll_+gallery_rows_>=loaded-10 && !s.failed) loadMoreGallery(s);
}
void DemoUi::references(const ViewState& s, Rect b) {
    card(b);
    if (s.captured_faces.empty()) {
        text(b.x + 24, b.y + 42, "Capture a face first", ink, b.w - 48, Font::Large);
        wrap(b.x + 24, b.y + 76, "Use Capture a face below. Confirm the preview, then select the saved Face ID to start verification.", muted, b.w - 48, 5);
        button({b.x+24,b.y+180,220,40},"Capture a face","capture-for-verification",1,content_enabled_);
        return;
    }
    text(b.x+20,b.y+32,"Choose a captured Face ID",ink,b.w-220);
    button({b.x+b.w-190,b.y+12,170,34},"Capture another","capture-for-verification",0,content_enabled_);
    const int rows = std::max(1, std::min(10, (b.h - 128) / 48));
    reference_offset_ = std::clamp(reference_offset_/rows,0,int(s.captured_faces.size()-1)/rows)*rows;
    for (int i = reference_offset_; i < std::min(int(s.captured_faces.size()), reference_offset_ + rows); ++i)
        button({b.x + 20, b.y + 60 + (i - reference_offset_) * 48, b.w - 40, 40}, s.captured_faces[i].id, "reference-pick:" + std::to_string(i), s.reference==s.captured_faces[i].id?2:0, content_enabled_);
    button({b.x + 20, b.y + b.h - 52, 100, 32}, "Previous", "references-prev:" + std::to_string(rows), 0, reference_offset_ > 0);
    button({b.x + b.w - 120, b.y + b.h - 52, 100, 32}, "Next", "references-next:" + std::to_string(rows), 0, reference_offset_ + rows < int(s.captured_faces.size()));
    text(b.x+140,b.y+b.h-30,std::to_string(reference_offset_+1)+"-"+std::to_string(std::min(int(s.captured_faces.size()),reference_offset_+rows))+" / "+std::to_string(s.captured_faces.size()),muted,b.w-280,Font::Small,true);
}
void DemoUi::resetDraft(const DemoSettings& settings) { for (const auto& f : settingsFields(settings)) values_["setting:" + f.key] = f.value; invalid_field_.clear(); }
bool DemoUi::settingVisible(const std::string& key) const {
    if (key == "camera_default_device") return false;
    if (page_ == "camera-settings") return key=="ui_rotation"?embeddedDisplay():sdkSetting(key);
    // The RGB/IR dialog can change the shared display angle. Camera and search
    // drafts are saved separately and must never be applied by this action.
    if (page_ == RgbIrSearchPage::route) return key == "ui_rotation";
    if (settings_tab_ == "detection") return key == "detection_faces" || key == "detailed";
    if (settings_tab_ == "search") return key.rfind("search_", 0) == 0 || key == "group" || key == "tag";
    return settings_tab_ == "verification" ? key.rfind("verification_", 0) == 0
        : key == "actions" || key == "allow_multiple" || key == "random_actions";
}
bool DemoUi::settingsDirty(const ViewState& state) const { for (const auto& f : settingsFields(state.settings)) { const auto it = values_.find("setting:" + f.key); if (settingVisible(f.key) && it != values_.end() && it->second != f.value) return true; } return false; }
void DemoUi::searchSettings(const ViewState& s, Rect b) {
    const bool multi = values_["setting:search_multi"] == "1";
    const bool enabled = !s.busy && !settings_pending_;
    const bool wide = b.w >= 900;
    const int gap = 28, column = wide ? (b.w - gap) / 2 : b.w;
    Rect mode{b.x, b.y, column, multi ? 316 : 232};
    Rect scope{b.x, mode.y + mode.h + gap, column, 180};
    Rect parameters{wide ? b.x + column + gap : b.x, wide ? b.y : scope.y + scope.h + gap,
                    column, 192};
    // Keep every parameter in the scrollable form, with more space between groups.
    //
    // 所有参数直接放入可滚动表单，参数分组之间增加留白。
    Rect more{parameters.x, parameters.y + parameters.h + 40, column, 192};
    search_settings_area_ = {b.x, b.y, b.w, std::max(80, b.h - 128)};
    const int content_height = std::max(scope.y + scope.h, more.y + more.h) - b.y;
    search_settings_max_scroll_ = std::max(0, content_height - search_settings_area_.h);
    search_settings_scroll_ = std::clamp(search_settings_scroll_, 0, search_settings_max_scroll_);
    // Keep the Android-style sections scrollable while Apply/Reset stay fixed.
    //
    // 分组表单参考 Android；仅滚动内容，应用/重置固定在底部，校验失败时定位到对应字段。
    if (!search_reveal_field_.empty()) {
        int top = (search_reveal_field_ == "search_threshold" ? parameters.y : more.y) + 72;
        if (search_reveal_field_ == "group" || search_reveal_field_ == "tag") top = scope.y + 96;
        if (search_reveal_field_ == "search_faces") top = mode.y + 232;
        if (top - search_settings_scroll_ < b.y)
            search_settings_scroll_ = top - b.y - 12;
        else if (top + 66 - search_settings_scroll_ > b.y + search_settings_area_.h)
            search_settings_scroll_ = top + 66 - b.y - search_settings_area_.h + 12;
        search_settings_scroll_ = std::clamp(search_settings_scroll_, 0, search_settings_max_scroll_);
        search_reveal_field_.clear();
    }
    mode.y -= search_settings_scroll_; scope.y -= search_settings_scroll_; parameters.y -= search_settings_scroll_; more.y -= search_settings_scroll_;
    const auto old_clip = scene_.clip; scene_.clip = old_clip.intersect(search_settings_area_);
    auto section = [&](Rect r, const std::string& title) {
        card(r); scene_.box({r.x + 20, r.y + 19, 4, 18}, accent, 2);
        text(r.x + 36, r.y + 33, title, ink, r.w - 56, Font::Large);
    };
    auto input = [&](const char* key, const char* label, int x, int y, int width) {
        field({x,y,width,66},std::string("setting:")+key,label,"",enabled,Font::Large);
    };
    section(mode, "Search mode");
    const int mx = mode.x + 20, mw = mode.w - 40, mode_width = (mw - 10) / 2;
    button({mx,mode.y+48,mode_width,48},"1:N Single face","search-single",multi?0:2,enabled,Font::Large);
    button({mx+mode_width+10,mode.y+48,mode_width,48},"M:N Multiple faces","search-multi",multi?2:0,enabled,Font::Large);
    wrap(mx,mode.y+122,multi?"Search several faces without pose or liveness checks.":
         "Match one face. Liveness is enabled by default.",muted,mw,2,Font::Body);
    toggle(mx,mode.y+172,mw,"setting:search_liveness",multi?"Liveness unavailable in M:N":"Passive liveness",enabled&&!multi,Font::Large);
    if (multi) input("search_faces","Maximum faces (1-5)",mx,mode.y+232,mw);

    section(scope, "Search scope");
    const int sx = scope.x + 20, sw = scope.w - 40, filter_width = (sw - 16) / 2;
    text(sx,scope.y+57,"Leave filters blank to search all faces.",muted,sw,Font::Body);
    input("group","Group (optional)",sx,scope.y+96,filter_width);
    input("tag","Tag (optional)",sx+filter_width+16,scope.y+96,filter_width);

    section(parameters, "Recognition settings");
    const int px = parameters.x + 20, pw = parameters.w - 40, half = (pw - 16) / 2;
    input("search_threshold","Similarity threshold",px,parameters.y+72,pw);
    text(px,parameters.y+164,"0.75-0.85. Higher values require a closer match.",muted,pw,Font::Body);
    section(more, "More parameters");
    input("search_interval","Success interval (ms)",px,more.y+72,half);
    input("search_timeout","Round timeout (ms)",px+half+16,more.y+72,half);
    text(px,more.y+164,"0-3000 ms",muted,half,Font::Body);
    text(px+half+16,more.y+164,"1000-3000 ms",muted,half,Font::Body);
    scene_.clip = old_clip;
    if (search_settings_max_scroll_) {
        const auto area = search_settings_area_;
        const int thumb = std::max(40,area.h*area.h/content_height);
        scene_.box({area.x+area.w-7,area.y+4,4,area.h-8},border,2);
        scene_.box({area.x+area.w-7,area.y+4+(area.h-8-thumb)*search_settings_scroll_/search_settings_max_scroll_,4,thumb},0x9ba8b0,2);
    }
    const Rect footer{b.x,b.y+b.h-112,b.w,112}; card(footer);
    const bool error = !notice_.empty() || s.failed;
    const bool dirty = settingsDirty(s);
    wrap(footer.x+16,footer.y+22,settings_pending_?"Saving settings...":!notice_.empty()?notice_:
         s.failed?errorPresentation(s).summary:dirty?"Unsaved changes":"Settings are saved",
         error?danger:dirty?0x9b6b16:muted,footer.w-(s.failed?150:32),2,Font::Body);
    if (s.failed) button({footer.x+footer.w-122,footer.y+8,106,34},"Details","error-details",0);
    const int action_width = (footer.w-48)/2;
    button({footer.x+16,footer.y+54,action_width,44},"Reset draft","settings-defaults",0,enabled,Font::Large);
    button({footer.x+32+action_width,footer.y+54,action_width,44},settings_pending_?"Saving...":"Apply settings",
           "settings-apply",1,content_enabled_&&!settings_pending_,Font::Large);
}
void DemoUi::settings(const ViewState& s, Rect b) {
    const std::string tab = page_ == "camera-settings" ? "camera" : settings_tab_;
    if (tab == "search") { searchSettings(s,b); return; }
    const Rect r{b.x, b.y, b.w, b.h - 62};card(r);
    int content_height = 320;
    feature_settings_area_ = r;
    feature_settings_max_scroll_ = std::max(0, content_height - r.h);
    feature_settings_scroll_=std::clamp(feature_settings_scroll_,0,feature_settings_max_scroll_);
    const auto old_clip=scene_.clip;scene_.clip=old_clip.intersect(r);
    const int x=r.x+20,y=r.y+22-feature_settings_scroll_,w=r.w-40,half=(w-20)/2;
    auto f = [&](const char* key, const char* label, int px, int py, int width, bool enabled = true) { field({px, py, width, 56}, std::string("setting:") + key, label, "", !s.busy && enabled); };
    auto t = [&](const char* key, const char* label, int py, bool enabled = true) { toggle(x, py, w, std::string("setting:") + key, label, !s.busy && enabled); };
    if (tab == "detection") {
        text(x, y + 12, "Face detection", ink, w); wrap(x, y + 39, "Show five landmarks and selected eye, nose, lip and face contours.", muted, w, 2, Font::Small);
        f("detection_faces", "Maximum faces (1..10)", x, y + 78, half); t("detailed", "Key facial contours", y + 170);
        wrap(x, y + 224, "Detailed analysis uses more CPU. Capture and liveness automatically prepare the capabilities they need.", muted, w, 3, Font::Small);
    } else if (tab == "flow" || tab == "verification") {
        const bool verification = tab == "verification";
        const std::string action_key = verification ? "verification_actions" : "actions";
        const std::string random_key = verification ? "verification_random_actions" : "random_actions";
        text(x, y + 12, tab == "verification" ? "Actions and verification" : "Liveness actions", ink, w); text(x, y + 39, "No actions = silent liveness. Up to four steps; repeats are allowed.", muted, w, Font::Small);
        const int aw = (w - 24) / 4; const char* actions[] = {"blink", "nod", "shake", "mouth"}; const char* names[] = {"Blink", "Nod head", "Shake head", "Open mouth"};
        const auto& sequence = values_["setting:" + action_key]; const int count = sequence.empty() ? 0 : 1 + std::count(sequence.begin(), sequence.end(), ',');
        for (int i = 0; i < 4; ++i) button({x + i * (aw + 8), y + 58, aw, 32}, names[i], std::string("add-action:") + actions[i], 0, !s.busy && count < 4);
        text(x, y + 120, values_["setting:" + random_key] == "1" ? (verification ? "Two distinct random actions per retry" : "Three distinct random actions per retry") : sequence.empty() ? "Sequence: silent liveness" : "Sequence: " + sequence, sequence.empty() ? muted : accent, w - 144);
        button({x + w - 130, y + 101, 60, 30}, "Undo", "actions-undo", 0, !s.busy && count > 0); button({x + w - 62, y + 101, 62, 30}, "Clear", "actions-clear", 0, !s.busy && count > 0);
        if (verification) {
            toggle(x, y + 156, half, "setting:verification_random_actions", "Random actions (2)", !s.busy);
            toggle(x + half + 20, y + 156, half, "setting:verification_allow_multiple", "Allow extra faces", !s.busy);
            toggle(x, y + 218, half, "setting:verification_liveness", "Silent liveness", !s.busy);
            f("verification_threshold", "Verification threshold (0..1)", x + half + 20, y + 202, half);
        } else {
            t("random_actions", "Random actions (3)", y + 156);
            t("allow_multiple", "Continue with the largest face", y + 202);
        }
    } else {
        text(x, y + 12, sdk_advanced_ ? "Advanced video settings" : "Camera resolution", ink, w);
        const bool embedded = embeddedDisplay();
        const auto& sizes = cameraPresets(embedded);
        const char* tiers[] = {"Low ", "Medium ", "High "};
        const char* guidance = chineseLabels() ? u8"根据你的业务场景，配置合适的摄像头支持的分辨率。"
                                              : "Choose a camera-supported resolution that suits your use case.";
        wrap(x, y + 35, sdk_advanced_ ? "Video formats and exact dimensions depend on the Linux camera driver."
             : embedded ? "Changes save automatically. UI rotation turns the camera and face overlays together." : guidance,
             muted, w, 2, Font::Small);
        const int preset = (w - 16) / 3;
        for (int i = 0; i < 3; ++i) {
            const auto width = std::to_string(sizes[i].width), height = std::to_string(sizes[i].height);
            const auto label = (embedded ? (i == 0 && !sdk_advanced_ ? "Default " : "") : tiers[i])
                + width + " x " + height;
            const bool selected = !sdk_advanced_ && (embedded || s.settings.hasCameraResolutionOverride())
                && values_["setting:camera_width"] == width && values_["setting:camera_height"] == height;
            button({x + i * (preset + 8), y + 70, preset, sdk_advanced_ ? 30 : 38}, label,
                "resolution:" + std::to_string(i), selected ? 2 : 0, !s.busy);
        }
        if (sdk_advanced_) {
            const int third = (w - 24) / 3; f("camera_width", "Width (even)", x, y + 112, third); f("camera_height", "Height (even)", x + third + 12, y + 112, third); f("camera_fps", "FPS (1..60)", x + third * 2 + 24, y + 112, third);
            t("camera_mjpeg", "Prefer MJPEG format", y + 180);
        } else {
            if (!embedded)
                wrap(x, y + 120, "Defaults: High for live face search, Low for other camera features.", muted, w, 2, Font::Small);
            t("mirror", "Mirror preview and face overlays", y + 142);
            text(x, y + 214, embedded ? "UI rotation" : "Camera rotation", ink, 108, Font::Small);
            rotationButtons({x + 120, y + 194, w - 120, 30}, values_[embedded ? "setting:ui_rotation" : "setting:camera_rotation"], !s.busy && !settings_pending_, embedded ? "ui-rotation:" : "camera-rotation:");
        }
        int advanced_y = y + 258;
        button({x,advanced_y,220,32},sdk_advanced_ ? "Back to SDK settings" : "Advanced video settings","sdk-advanced",0,!s.busy);
    }
    scene_.clip=old_clip;
    if(feature_settings_max_scroll_) {
        const int thumb=std::clamp(r.h*(r.h-8)/content_height, 1, std::max(1,r.h-8));
        scene_.box({r.x+r.w-7,r.y+4+(r.h-8-thumb)*feature_settings_scroll_/feature_settings_max_scroll_,3,thumb},0x9ba8b0,2);
    }
    button({b.x, b.y + b.h - 44, 170, 38}, settings_pending_ ? "Saving..." : tab == "camera" ? "Apply typed values" : "Apply settings", "settings-apply", 1, content_enabled_ && !settings_pending_ && (tab != "camera" || settingsDirty(s)));
    button({b.x + 182, b.y + b.h - 44, 154, 38}, "Reset draft", "settings-defaults", 0, !s.busy);
    text(b.x + 354, b.y + b.h - 20, settingsDirty(s) ? "Unsaved changes" : "Settings are saved", settingsDirty(s) ? 0x9b6b16 : muted, b.w - 354, Font::Small);
}
void DemoUi::emit(std::string type, std::vector<std::string> values) { commands_.push_back({std::move(type), std::move(values), {}}); notice_.clear(); invalid_field_.clear();copied_=false; }
std::vector<Command> DemoUi::takeCommands() { std::vector<Command> commands; commands.swap(commands_); return commands; }
void DemoUi::beginOverlay() {
    copied_=false;
    soft_keyboard_open_ = false;
    library_drag_active_ = false;
    overlay_return_focus_ = keyboard_focus_; focused_.clear(); select_all_ = false; notice_.clear(); invalid_field_.clear();
}
void DemoUi::dismissOverlay() {
    soft_keyboard_open_ = false;
    enrollment_saving_ = false;
    confirming_ = browsing_ = enrolling_ = result_dialog_ = metadata_dialog_ = false; notice_.clear(); invalid_field_.clear(); browser_error_.clear(); select_all_ = false;
    uvc_settings_open_ = false;
    keyboard_focus_ = overlay_return_focus_; focused_ = keyboard_focus_.rfind("field:", 0) == 0 ? keyboard_focus_.substr(6) : ""; cursor_ = values_[focused_].size();
}
void DemoUi::confirm(Command pending, const std::string& title, const std::string& message) {
    beginOverlay(); pending_ = std::move(pending); confirm_title_ = title; confirm_message_ = message; confirming_ = true; keyboard_focus_ = "cancel";
}
void DemoUi::selectImageFace(int index, const ViewState& state) {
    if (state.busy || state.importing || !state.photo_search || state.photo_search->faces.empty()) return;
    selected_image_face_ = std::clamp(index, 0, int(state.photo_search->faces.size()) - 1);
    copied_=false;
    image_face_offset_ = selected_image_face_ / image_face_rows_ * image_face_rows_;
    focused_.clear(); keyboard_focus_ = "image-face:" + std::to_string(selected_image_face_); select_all_ = false;
}
void DemoUi::imagePhotoControls(Rect preview, const ViewState& state, bool enabled) {
    controls_.push_back({preview,"image-photo","",enabled});
    if(embeddedDisplay() || !state.search_photo || !state.photo_search || !enabled)return;
    const auto image=fitImage(preview,state.search_photo->width,state.search_photo->height);
    if(!image.w || !image.h)return;
    // Register face hit targets after the photo so a face click selects, while blank space opens the picker.
    //
    // 人脸命中区位于照片控件之上；点击人脸只切换选择，点击空白区域仍可换图。
    const double sx=double(image.w)/state.search_photo->width,sy=double(image.h)/state.search_photo->height;
    for(size_t i=0;i<state.photo_search->faces.size();++i) {
        const auto& face=state.photo_search->faces[i];
        const Rect target=Rect{image.x+int(face.x*sx),image.y+int(face.y*sy),int(face.width*sx),int(face.height*sy)}.intersect(preview).intersect(image);
        if(target.w>0 && target.h>0)controls_.push_back({target,"image-face:"+std::to_string(i),"",true});
    }
}
void DemoUi::searchResults(const ViewState& s, Rect panel) {
    const bool liveness_enabled = !s.settings.search_multi && s.settings.search_liveness;
    const char* mode = s.settings.search_multi ? "M:N | Liveness off" :
        liveness_enabled ? "1:N | Liveness on" : "1:N | Liveness off";
    CameraSearchScores scores;
    if (!s.failed && s.connected && !s.camera_stalled && s.mode == 'S') {
        const Box* best = nullptr;
        for (const auto& box : s.liveBoxes()) {
            // The SDK supplies one frame-level liveness score in 1:N mode.
            if (liveness_enabled && box.liveness && std::isfinite(*box.liveness)) scores.liveness = box.liveness;
            if (!box.similarity || !std::isfinite(*box.similarity)) continue;
            if (!best || *box.similarity > *best->similarity) best = &box;
        }
        if (best) {
            scores.similarity = best->similarity;
            if (liveness_enabled)
                scores.liveness = best->liveness && std::isfinite(*best->liveness) ? best->liveness : std::nullopt;
            if (best->matched && best->search_mark == SearchMark::Matched) scores.face_id = best->face_id;
        }
    }
    if (scores.available()) {
        const auto threshold = liveness_enabled ? std::optional<float>(HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD) : std::nullopt;
        drawSearchScores(panel, mode, std::move(scores), s.settings.search_threshold, threshold);
    } else {
        drawSearchResults(panel, mode, s.failed ? errorPresentation(s).summary : friendly(s.status), s.failed);
    }
}
void DemoUi::drawSearchScores(Rect panel, const char* mode, CameraSearchScores scores,
                              float similarity_threshold, std::optional<float> liveness_threshold, Font mode_font) {
    // Keep the first eight UTF-8 characters of a matched ID without changing the stored ID.
    size_t end = 0;
    for (unsigned count = 0; count < 8 && end < scores.face_id.size(); ++count) {
        ++end;
        while (end < scores.face_id.size() && (static_cast<unsigned char>(scores.face_id[end]) & 0xc0) == 0x80) ++end;
    }
    scores.face_id.resize(end);
    drawSearchResults(panel, mode, scores.caption(liveness_threshold.has_value(), (chineseLabels() ? u8"最相似" : "MaxSim")),
        !scores.exceeds(similarity_threshold, liveness_threshold), mode_font);
}
void DemoUi::drawSearchResults(Rect panel, const char* mode, std::string summary, bool red, Font mode_font) {
    scene_.box(panel, dark);
    std::replace(summary.begin(), summary.end(), '\n', ' ');
    std::replace(summary.begin(), summary.end(), '\r', ' ');
    // Keep the two row baselines fixed, with a larger result line.
    //
    // 两行基线保持固定，结果行使用更大字号。
    text(panel.x + 18, panel.y + 24, mode, technology_green, panel.w - 36, mode_font);
    text(panel.x + 18, panel.y + 65, summary, red ? error_on_dark : text_on_dark,
         panel.w - 36, Font::Result);
}
void DemoUi::scroll(int steps, int x, int y, const ViewState& state) {
    if (soft_keyboard_open_) return;
    if(settingsPage(page_) && !(page_=="settings" && settings_tab_=="search") && !confirming_ && feature_settings_area_.contains(x,y)) {
        feature_settings_scroll_=std::clamp(feature_settings_scroll_+steps*48,0,feature_settings_max_scroll_);focused_.clear();keyboard_focus_.clear();return;
    }
    if (page_ == "settings" && settings_tab_ == "search" && !confirming_ && search_settings_area_.contains(x,y)) {
        search_settings_scroll_ = std::clamp(search_settings_scroll_ + steps*72,0,search_settings_max_scroll_);
        focused_.clear(); keyboard_focus_.clear(); return;
    }
    if(page_=="recognition" && !confirming_ && !browsing_ && !enrolling_) {
        if(recognition_reference_area_.contains(x,y)&&y>=104&&y<scene_.height-72)reference_scroll_=std::clamp(reference_scroll_+steps*96,0,reference_max_scroll_);
        else recognition_scroll_=std::clamp(recognition_scroll_+steps*72,0,recognition_max_scroll_);
        keyboard_focus_.clear();return;
    }
    if (page_=="home" && !confirming_ && !browsing_ && !enrolling_) { home_scroll_ = std::clamp(home_scroll_ + steps * 96, 0, home_max_scroll_); keyboard_focus_.clear(); return; }
    if (page_ == "image-search" && !confirming_ && !browsing_ && !enrolling_ && image_result_area_.contains(x,y)) selectImageFace(selected_image_face_ + steps, state);
    if (page_ == "gallery" && library_tab_ == "people" && !confirming_ && !browsing_ && !metadata_dialog_ && library_area_.contains(x,y)) {
        library_scroll_=std::clamp(library_scroll_+steps,0,std::max(0,int(state.gallery.size())-gallery_rows_));
        if (library_scroll_+gallery_rows_>=int(state.gallery.size())-10) loadMoreGallery(state);
    }
}
void DemoUi::drag(int x, int y, const ViewState& state) {
    if (reference_drag_active_ && !soft_keyboard_open_ && !confirming_ && !browsing_ && !enrolling_) {
        const int delta = reference_drag_origin_x_ - x;
        if (std::abs(delta) > 12)
            reference_scroll_ = std::clamp(reference_drag_origin_scroll_ + delta, 0, reference_max_scroll_);
        return;
    }
    if (!library_drag_active_ || soft_keyboard_open_ || metadata_dialog_ || confirming_ || browsing_) return;
    const int steps=(library_drag_y_-y)/48;
    if (steps) { scroll(steps,library_area_.x+8,library_area_.y+8,state);library_drag_y_-=steps*48; }
}
void DemoUi::releasePointer([[maybe_unused]] const ViewState* state) {
    library_drag_active_ = reference_drag_active_ = false;
}

void DemoUi::loadMoreGallery(const ViewState& state) {
    if (!state.gallery_has_more || state.busy || state.importing || library_more_pending_ || !state.gallery_query_id.empty() || metadata_dialog_ || confirming_ || browsing_) return;
    library_more_pending_=true;library_attempt_=state.gallery_attempt;
    emit("gallery-more",{std::to_string(state.gallery_next_offset),std::to_string(state.gallery_revision)});
}
void DemoUi::submitField(const ViewState& state) {
    if (browsing_) { handle("browser-go", state); return; }
    if (!state.ready || state.importing || (state.busy && !(page_ == "image-search" && state.photo_search_busy) && !(page_ == "images" && (state.comparison_first_processing || state.comparison_second_processing)))) return;
    const auto field = focused_;
    std::string action;
    if (enrolling_) action = "enrollment-start";
    else if (field == "search-path") action = "image-search";
    else if (field == "device") action = "connect";
    else if (field.rfind("query-",0) == 0) action = "gallery-load";
    else if (metadata_dialog_ && (field == "selected-group" || field == "selected-tag")) return;
    else if (uvc_settings_open_) action = "uvc-settings-apply";
    else if (field.rfind("setting:",0) == 0 && !settings_pending_ && settingsDirty(state)) action = "settings-apply";
    else if ((field == "photo-a" || field == "photo-b") && !values_[field].empty()) action = "preview:" + field;
    if (action.empty()) { focused_.clear(); return; }
    // Use current field values: typing and Enter can arrive before the next paint.
    //
    // 读取当前字段值，因为输入和回车可能先于下一次绘制到达。
    focused_.clear(); keyboard_focus_ = action; handle(action, state);
    if (!invalid_field_.empty()) { focused_ = invalid_field_; keyboard_focus_ = "field:" + focused_; cursor_ = values_[focused_].size(); }
}
void DemoUi::page(const std::string& next, const ViewState& state, bool force) {
    if (next == page_) return;
    const bool recognition_request = page_ == "recognition" && (next == "verification" || next == "liveness");
    if (state.importing || metadata_pending_ || enrollment_saving_ || settings_pending_ || (state.busy && !state.can_cancel && !state.photo_search_busy && !state.comparison_first_processing && !state.comparison_second_processing)) { notice_ = "Finish or stop the current operation before changing pages."; return; }
    if(page_=="home" && homePage(next,embeddedDisplay()))home_focus_="page:"+next;
    if (!force && next != page_ && settingsPage(page_) && settingsDirty(state)) {
        confirm({"ui-page", {next}, {}}, "Discard changes?", "Your settings have not been applied. Discard the draft and leave this page?"); return;
    }
    if (next != "home" && !pageAvailable(next,embeddedDisplay())) {
        notice_="This feature is available only in the embedded Demo.";return;
    }
    const bool returning = !page_history_.empty() && page_history_.back() == next;
    if (next == "verification" && page_ != "references" && !returning && !force) {
        page("references", state, true); return;
    }
    if (state.photo_search_busy) emit("cancel-image-search");
    if(page_=="camera" && (next=="settings" || next=="gallery" || next=="enrollment"))search_was_paused_=state.mode=='P';
    if(next=="camera" && !returning)search_was_paused_=false;
    if (next == "settings") { settings_tab_ = page_ == "detection" ? "detection" : page_ == "liveness" ? "flow" : page_ == "verification" ? "verification" : "search"; search_settings_scroll_ = 0; search_reveal_field_.clear(); }
    const bool restore_paused_search = next == "camera" && returning && search_was_paused_;
    if (!page_history_.empty() && page_history_.back() == next) page_history_.pop_back();
    else if (next == "home") page_history_.clear();
    else if (homePage(next,embeddedDisplay())) page_history_ = {"home"};
    else if (page_ == "home") page_history_ = next == "references" ? std::vector<std::string>{"home"} : std::vector<std::string>{"home", "camera"};
    else if (!(next == "verification" && page_ == "references" && !returning)) page_history_.push_back(page_);
    // X11 may relayout before the worker receives this navigation. Ignore the old snapshot's result.
    flow_result_generation_ = std::max(flow_result_generation_, state.flow_result_generation);
    if (recognition_request || (page_ == "recognition" && next == "home")) recognition_result_.reset();
    page_ = next; camera_menu_ = library_menu_ = soft_keyboard_open_ = false; focused_.clear(); keyboard_focus_.clear(); select_all_ = false;
    if(next=="home")keyboard_focus_=home_focus_;
    else if(next=="recognition")keyboard_focus_=state.captured_faces.empty()?"browse:reference-photo":"recognition-verify:0";
    feature_settings_scroll_=0;
    if (next == "gallery") {
        library_tab_ = "people";
        library_scroll_=0;library_more_pending_=library_clear_pending_=library_drag_active_=false;
        for (const char* key : {"query-id", "query-group", "query-tag", "selected-id", "selected-group", "selected-tag"}) values_[key].clear();
    }
    if (cameraPage(next)) selected_task_ = std::string(1, demoPage(next)->camera_mode);
    if (recognition_request) {
        Command command{"page", {page_}, settingsFields(faceFlowSettings(state,next=="verification"))};
        commands_.push_back(std::move(command));
    } else emit("page", restore_paused_search ? std::vector<std::string>{page_,"paused"} : std::vector<std::string>{page_});
    if (settingsPage(next)) resetDraft(state.settings);
    values_["photo-a"].clear(); values_["photo-b"].clear(); values_["feature-photo"].clear();
}
void DemoUi::back(const ViewState& state) {
    if (library_menu_) { library_menu_ = false; return; }
    if (page_ == "camera-settings" && sdk_advanced_) { sdk_advanced_ = false; return; }
    if (page_ == "home") return;
    if (page_ == "gallery" && library_tab_ == "transfer" && !state.importing) { library_tab_="people";return; }
    const std::string parent = page_history_.empty() ? "home" : page_history_.back();
    if (state.importing) {
        confirm({"ui-back", {parent}, {}}, "Stop import and go back?", "Completed batches are saved. Stop importing and return to the previous page?");
        return;
    }
    if (parent == "recognition" && (page_ == "verification" || page_ == "liveness")) {
        showFaceFlowResult(state, {chineseLabels() ? u8"检测已取消" : "Detection canceled", DemoFlowOutcome::Canceled, {}, {}, {}, {}, {}});
        return;
    }
    page(parent, state);
}

bool DemoUi::showFaceFlowResult(const ViewState& state, FaceFlowInlineResult result) {
    page("recognition", state, true);
    if (page_ != "recognition") return false;
    recognition_result_ = std::move(result);
    reveal_recognition_result_ = true;
    return true;
}
DemoUi::FaceFlowInlineResult DemoUi::faceFlowResult(const ViewState& state) const {
    const bool chinese = chineseLabels();
    if (state.failed)
        return {chinese ? u8"检测出错" : "Detection error", DemoFlowOutcome::Error, {}, {}, errorPresentation(state).summary, {}, {}};
    const auto status = state.flow_result_passed ? DemoFlowOutcome::Passed : DemoFlowOutcome::Rejected;
    FaceFlowInlineResult display{state.status, status, state.flow_result_frame, {}, {}, {}, {}};
    if (!state.recognition_result) return display;

    const auto& result = *state.recognition_result;
    if (result.verification) display.reference_id = result.reference_id;
    if (result.verification &&
        (result.outcome == HIFACE_FLOW_OUTCOME_PASSED || result.outcome == HIFACE_FLOW_OUTCOME_NOT_MATCHED)) {
        display.message = result.outcome == HIFACE_FLOW_OUTCOME_PASSED
            ? (chinese ? u8"验证通过" : "Verification passed") : (chinese ? u8"验证未通过" : "Verification failed");
        display.similarity = result.similarity ? number(*result.similarity * 100.f, 2) + "%" : u8"—";
    } else if (result.outcome == HIFACE_FLOW_OUTCOME_PASSED) {
        display.message = chinese ? u8"活体检测通过" : "Liveness detection passed";
    } else {
        display.message = chinese ? u8"活体检测未通过" : "Liveness detection failed";
        switch (result.outcome) {
            case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED:
                display.reason = chinese ? u8"疑似非真人" : "Suspected spoof"; break;
            case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT:
                display.reason = chinese ? u8"等待人脸超时" : "Timed out waiting for a face"; break;
            case HIFACE_FLOW_OUTCOME_FACE_LOST:
                display.reason = chinese ? u8"目标人脸已离开画面" : "The face left the frame"; break;
            case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES:
                display.reason = chinese ? u8"画面中出现多张人脸" : "Multiple faces detected"; break;
            case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT:
                display.reason = chinese ? u8"指定动作超时" : "Action timed out"; break;
            case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT:
                display.reason = chinese ? u8"最终采样未完成，请保持正脸并重试" : "Final capture incomplete. Keep your face forward and try again."; break;
            case HIFACE_FLOW_OUTCOME_NOT_MATCHED:
                display.message = chinese ? u8"验证未通过" : "Verification failed";
                display.reason = chinese ? u8"不是同一个人" : "Different people"; break;
            default: break;
        }
    }
    if (result.liveness) display.liveness = number(*result.liveness, 4);
    return display;
}
void DemoUi::requestClose(const ViewState& state) {
    if(!state.ready && state.failed){running_=false;return;}
    // A close event can arrive in the same batch as Save, before the worker snapshot becomes busy.
    //
    // 关闭事件可能与保存同批到达，不能只依赖尚未更新的 busy 快照判断写入是否完成。
    const bool queued_write=std::any_of(commands_.begin(),commands_.end(),writesData);
    if(enrollment_saving_ || settings_pending_ || queued_write || state.writes_pending || (state.busy && !state.can_cancel && !state.importing)) {
        notice_="Wait for the save to finish before closing.";return;
    }
    if (uvc_settings_pending_) return;
    if (uvc_settings_open_) dismissOverlay();
    if (metadata_pending_) { notice_="Wait for the metadata save to finish.";return; }
    if (confirming_ || browsing_ || enrolling_ || metadata_dialog_) dismissOverlay();
    if (state.importing) confirm({"ui-quit", {}, {}}, "Stop import and exit?", "Completed batches are already saved. The current batch will finish before the app closes.");
    else if (settingsPage(page_) && settingsDirty(state)) confirm({"ui-quit", {}, {}}, "Discard draft and exit?", "Your settings have not been applied. Saved face data will be kept.");
    else running_ = false;
}
void DemoUi::readDirectory() {
    browser_entries_.clear(); browser_offset_ = 0; browser_error_.clear(); std::error_code error;
    for (std::filesystem::directory_iterator it(browser_directory_, error), end; !error && it != end; it.increment(error)) {
        auto extension = it->path().extension().string(); std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return std::tolower(c); });
        std::error_code status;
        const bool selectable = browser_target_ == "exchange-path" ? extension == ".json" :
            browser_target_ != "image-folder" && (extension == ".jpg" || extension == ".jpeg" ||
            extension == ".png" || extension == ".bmp" || extension == ".ppm");
        if (it->is_directory(status) || (selectable && it->is_regular_file(status))) browser_entries_.push_back(*it);
    }
    if (error) { browser_entries_.clear(); browser_error_ = "Cannot read folder: " + error.message(); }
    std::sort(browser_entries_.begin(), browser_entries_.end(), [](const auto& a, const auto& b) { std::error_code ea, eb; const bool ad = a.is_directory(ea), bd = b.is_directory(eb); return ad != bd ? ad : a.path().filename().string() < b.path().filename().string(); });
    values_["browser-path"] = browser_directory_;
    keyboard_focus_="field:browser-path";focused_="browser-path";cursor_=browser_directory_.size();select_all_=true;
}
void DemoUi::browse(const std::string& target) {
    beginOverlay(); browser_target_ = target; browsing_ = true; const std::filesystem::path value = values_[target]; std::error_code error;
    if (std::filesystem::is_directory(value,error)) browser_directory_ = value.string();
    else if (value.has_parent_path() && std::filesystem::is_directory(value.parent_path(),error)) browser_directory_ = value.parent_path().string();
    else { const char* home_dir = std::getenv("HOME"); browser_directory_ = home_dir ? home_dir : "/"; }
    readDirectory(); focused_ = "browser-path"; keyboard_focus_ = "field:browser-path"; cursor_ = values_[focused_].size(); select_all_ = true;
}
void DemoUi::handle(const std::string& action, const ViewState& state) {
    if (action == "uvc-toggle") {
        if (embeddedDisplay() && page_ == RgbIrSearchPage::route && state.rgbir_available && !state.busy) emit(action, {});
        return;
    }
    if (action.rfind("uvc-", 0) == 0) { if(embeddedDisplay())handleUvcSettings(action, state); return; }
    if (action == "sdk-advanced") { sdk_advanced_ = !sdk_advanced_; feature_settings_scroll_=0;return; }
    if (action == "copy-result") { const auto text = resultText(state); if (!text.empty()) {emit("copy-text", {text});copied_=true;}return; }
    if (action == "copy-face-id") { emit("copy-text",{values_["selected-id"]});copied_=true;return; }
    if (action == "library-menu") { library_menu_ = !library_menu_; return; }
    if (action == "library-refresh") {
        library_menu_ = false; library_tab_ = "people";
        library_scroll_=0;library_clear_pending_=true;
        clearLibrarySelection();
        values_["query-id"].clear(); values_["query-group"].clear(); values_["query-tag"].clear();
        emit("gallery", {"0", "", "", ""}); return;
    }
    if (action == "library-import-images") { library_menu_ = false; browse("image-folder"); return; }
    if (action == "gallery-clear") { values_["query-id"].clear();handle("gallery-load",state);return; }
    if (action == "gallery-more") { loadMoreGallery(state);return; }
    if (action.rfind("gallery-edit:",0)==0) {
        const auto id=action.substr(13);
        const auto row=std::find_if(state.gallery.begin(),state.gallery.end(),[&](const GalleryEntry& value){return value.id==id;});
        if (row==state.gallery.end()) { notice_="This record changed. Refresh the library.";return; }
        beginOverlay();metadata_dialog_=true;metadata_pending_=metadata_error_=false;
        values_["selected-id"]=row->id;values_["selected-group"]=row->group;values_["selected-tag"]=row->tag;return;
    }
    if (action.rfind("gallery-delete:",0)==0) {
        const auto id=action.substr(15);
        confirm({"delete",{id},{}},"Delete this face?","Face ID: "+id+". This entry will be removed from the library.");return;
    }
    if (action == "camera-menu") { camera_menu_ = !camera_menu_; focused_.clear(); keyboard_focus_.clear(); return; }
    if (action == "back") { back(state); return; }
    if (action == "go-home") {
        if(state.importing)confirm({"ui-back",{"home"},{}},"Stop import and return Home?","Completed batches are saved. Stop importing before returning Home?");
        else page("home",state);return;
    }
    if (action == "restart-camera") { camera_menu_=false;emit("restart-camera");return; }
    if (action == "capture-for-verification") {
        const auto parents=page_history_;
        page("capture",state);if(page_=="capture"){page_history_=parents;page_history_.push_back("references");}return;
    }
    if (action == "result-close") { dismissOverlay(); back(state); return; }
    if (action == "result-retry") {
        if (!result_dialog_) return;
        dismissOverlay();
        if (page_ == "capture" && !state.connected && !values_["feature-photo"].empty()) browse("feature-photo");
        else emit("action", {selected_task_});
        return;
    }
    if (action == "replacement-cancel") { replacement_declined_ = true; return; }
    if (action == "replacement-confirm") { if (enrollment_saving_) return; enrollment_saving_ = true; enrollment_attempt_ = state.enrollment_attempt; emit("confirm-enrollment", {values_["enroll-id"], values_["enroll-group"], values_["enroll-tag"], "replace"}); return; }
    if (action.rfind("references-prev:", 0) == 0) { reference_offset_ = std::max(0, reference_offset_ - std::stoi(action.substr(16))); return; }
    if (action.rfind("references-next:", 0) == 0) { reference_offset_ += std::stoi(action.substr(16)); return; }
    if (action.rfind("reference-pick:", 0) == 0) {
        emit("capture-reference", {state.captured_faces.at(std::stoul(action.substr(15))).id});
        page("verification", state, true); return;
    }
    if (action.rfind("preview:", 0) == 0) {
        const auto field = action.substr(8); emit("preview-photo", {field == "photo-a" ? "first" : "second", values_[field]}); return;
    }
    if (action == "feature-settings") { page("settings", state); return; }
    if (action.rfind("image-face:", 0) == 0) { selectImageFace(std::stoi(action.substr(11)), state); return; }
    if (action.rfind("image-faces-prev:", 0) == 0) { selectImageFace(std::max(0, image_face_offset_ - image_face_rows_), state); return; }
    if (action.rfind("image-faces-next:", 0) == 0) { selectImageFace(image_face_offset_ + image_face_rows_, state); return; }
    if (action == "image-photo") { browse("search-path"); return; }
    if (action == "website-about" || action == "website-version") { emit("open-website", {websiteUrl}); return; }
    if (action == "error-details") { error_details_ = true; focused_.clear(); keyboard_focus_.clear(); return; }
    if (action == "error-copy") { emit("copy-text", {diagnosticText(state.runtime, errorPresentation(state))}); return; }
    if (action == "error-back") { error_details_ = false; startup_home_ = true; return; }
    if (action == "error-retry") {
        error_details_ = startup_home_ = false;
        const auto error = errorPresentation(state);
        if (!state.ready || error.sdk_status >= HIFACE_STATUS_LICENSE_MISSING || error.sdk_status == HIFACE_STATUS_MODEL_LOAD_FAILED) emit("restart");
        else if (cameraPage(page_)) handle(!state.connected || state.camera_stalled ? "connect" : "start-task", state);
        else if (page_ == "gallery") handle("gallery-load", state);
        else if (page_ == "image-search") {
            if (values_["search-path"].empty()) browse("search-path");
            else handle("image-search", state);
        } else if (page_ == "images") {
            bool retrying = false;
            for (const auto& slot : {std::pair{"photo-a", state.comparison_first_error},
                                     std::pair{"photo-b", state.comparison_second_error}}) {
                if (!slot.second.empty() && !values_[slot.first].empty()) {
                    handle("preview:" + std::string(slot.first), state); retrying = true;
                }
            }
            if (!retrying) {
                if (state.comparison_first_ready && state.comparison_second_ready) handle("image:compare", state);
                else browse(state.comparison_first_ready ? "photo-b" : "photo-a");
            }
        } else if (settingsPage(page_)) handle("settings-apply", state);
        else if (page_ == "references") emit("page", {"references"});
        return;
    }
    if (action == "quit") { requestClose(state); return; }
    if (action == "cancel") { if (metadata_pending_) return;const bool leaving_capture = enrolling_ && page_ != "recognition"; if (enrolling_) emit("action", {"X"}); dismissOverlay(); if (leaving_capture) back(state); return; }
    if (action == "confirm") {
        const auto command = pending_; dismissOverlay();
        if (command.type == "ui-quit") running_ = false;
        else if (command.type == "ui-page") page(command.values.at(0), state, true);
        else if (command.type == "ui-back") {
            if (state.importing) emit("cancel-import");
            auto stopped = state; stopped.importing = false;
            page(command.values.at(0), stopped, true);
        }
        else { if (command.type == "delete") clearLibrarySelection(); commands_.push_back(command); notice_.clear(); }
        return;
    }
    if (action.rfind("recognition-verify:",0)==0 || action=="recognition-liveness") {
        const bool verify=action!="recognition-liveness";
        const auto options=faceFlowSettings(state,verify);
        const std::string prefix=verify?"recognition:verify:":"recognition:live:";
        if(values_[prefix+"enabled"]=="1" && (verify?options.verification_actions:options.actions).empty()) {
            notice_="Choose at least one action.";return;
        }
        notice_.clear();
        if(verify) {
            const auto index=static_cast<size_t>(std::stoul(action.substr(19)));
            if(index>=state.captured_faces.size())return;
            emit("capture-reference",{state.captured_faces[index].id});
        }
        page(verify?"verification":"liveness",state,true);return;
    }
    if(action=="recognition-capture") {
        page("capture",state);return;
    }
    if(action=="recognition-prev" || action=="recognition-next") {
        reference_scroll_=std::clamp(reference_scroll_+(action=="recognition-next"?96:-96),0,reference_max_scroll_);return;
    }
    if (action.rfind("page:", 0) == 0) { page(action.substr(5), state); return; }
    if (action.rfind("browse:", 0) == 0) { browse(action.substr(7)); return; }
    if (action == "browser-go") { browser_directory_ = values_["browser-path"]; readDirectory(); return; }
    if (action == "browser-up") { browser_directory_ = std::filesystem::path(browser_directory_).parent_path().string(); if (browser_directory_.empty()) browser_directory_ = "/"; readDirectory(); return; }
    if (action == "browser-prev") { browser_offset_ = std::max(0, browser_offset_ - browser_rows_); return; }
    if (action == "browser-next") { if (browser_offset_ + browser_rows_ < int(browser_entries_.size())) browser_offset_ += browser_rows_; return; }
    if (action == "browser-directory") {
        const bool images=browser_target_=="image-folder";const auto path=browser_directory_;
        values_[browser_target_]=path;dismissOverlay();
        if(images)confirm({"import",{path,"images",""},{}},"Import image folder?","Use image filenames as Face IDs. Matching IDs will be replaced; unreadable images and missing faces are skipped. Completed batches remain if stopped.");
        return;
    }
    if (action.rfind("browser-row:", 0) == 0) {
        const auto& entry = browser_entries_.at(std::stoul(action.substr(12)));
        std::error_code error; const bool directory = entry.is_directory(error);
        if (error) { browser_entries_.clear(); browser_offset_ = 0; browser_error_ = "Cannot read file: " + error.message(); return; }
        if (directory) { browser_directory_ = entry.path().string(); readDirectory(); }
        else { const auto target = browser_target_; values_[target] = entry.path().string(); dismissOverlay();
            if (target == "reference-photo") emit("image", {"reference", values_[target], "", "", "", ""});
            else if (target == "search-path") emit("image-search", {values_[target]});
            else if (target == "photo-a" || target == "photo-b") emit("preview-photo", {target == "photo-a" ? "first" : "second", values_[target]});
            else if (target == "feature-photo") { camera_menu_ = false; emit("image", {page_ == "detection" ? "detect" : page_ == "capture" ? "reference" : "enroll", values_[target], "", "", "", ""}); }
        }
        return;
    }
    if (action.rfind("library:", 0) == 0) { library_menu_ = false; library_tab_ = action.substr(8); return; }
    if (action.rfind("toggle:", 0) == 0) {
        auto& value = values_[action.substr(7)]; value = value == "1" ? "0" : "1"; invalid_field_.clear();
        if (page_ == "camera-settings") handle("settings-apply", state);
        return;
    }
    if (action.rfind("task:", 0) == 0) { selected_task_ = action.substr(5); return; }
    if (action == "search-single" || action == "search-multi") {
        const bool multi = action == "search-multi"; values_["setting:search_multi"] = multi ? "1" : "0"; values_["setting:search_liveness"] = multi ? "0" : "1"; return;
    }
    if (action.rfind("resolution:", 0) == 0) {
        const bool embedded = embeddedDisplay();
        const auto size = cameraPresets(embedded).at(std::stoi(action.substr(11)));
        values_["setting:camera_width"] = std::to_string(size.width);
        values_["setting:camera_height"] = std::to_string(size.height);
        if (!embedded) values_["setting:camera_resolution_override"] = "1";
        handle("settings-apply", state); return;
    }
    if (action.rfind("camera-rotation:", 0) == 0) {
        if (state.busy || settings_pending_) return;
        values_["setting:camera_rotation"] = action.substr(16); handle("settings-apply", state); return;
    }
    if (action.rfind("ui-rotation:", 0) == 0) {
        if (!embeddedDisplay() || state.busy || settings_pending_) return;
        values_["setting:ui_rotation"] = action.substr(12); handle("settings-apply", state); return;
    }
    if (action.rfind("add-action:", 0) == 0) {
        const bool verification = settings_tab_ == "verification";
        values_[verification ? "setting:verification_random_actions" : "setting:random_actions"] = "0";
        auto& sequence = values_[verification ? "setting:verification_actions" : "setting:actions"]; if (!sequence.empty()) sequence += ','; sequence += action.substr(11); return;
    }
    if (action == "actions-clear" || action == "actions-undo") {
        const bool verification = settings_tab_ == "verification";
        values_[verification ? "setting:verification_random_actions" : "setting:random_actions"] = "0";
        auto& sequence = values_[verification ? "setting:verification_actions" : "setting:actions"];
        const auto comma = sequence.find_last_of(','); sequence = action == "actions-clear" || comma == std::string::npos ? "" : sequence.substr(0, comma); return;
    }
    if (action == "settings-defaults") {
        for (const auto& f : settingsFields(DemoSettings{}))
            if (settingVisible(f.key) && (f.key != "camera_default_device" || state.fixed_camera_device.empty()))
                values_["setting:" + f.key] = f.value;
        if (page_ == "camera-settings" && settingsDirty(state)) handle("settings-apply", state);
        return;
    }
    if (!state.ready) { notice_ = "The SDK is still loading. Please wait."; return; }
    if (action == "image-search" && values_["search-path"].empty()) { invalid_field_ = "search-path"; notice_ = "Choose a photo or enter its path before searching."; return; }
    if (action == "image-search" || action == "cancel-image-search") { emit(action, action == "image-search" ? std::vector<std::string>{values_["search-path"]} : std::vector<std::string>{}); return; }
    if (action == "image:search") { values_["search-path"] = values_["photo-a"]; page("image-search", state); emit("image-search", {values_["search-path"]}); return; }
    if (action == "start-task") { handle("mode:" + selected_task_, state); return; }
    if (action == "enrollment-start") {
        if (enrollment_saving_) return;
        for (const char* key : {"enroll-id", "enroll-group", "enroll-tag"}) values_[key] = trimText(values_[key]);
        const auto& id = values_["enroll-id"];
        if (values_["enroll-id"].find_first_not_of(" \t\r\n") == std::string::npos) { invalid_field_ = focused_ = "enroll-id"; keyboard_focus_ = "field:enroll-id"; cursor_ = 0; notice_ = "Enter a face ID before confirming enrollment."; return; }
        if (!state.duplicate_enrollment_id.empty() && state.duplicate_enrollment_id == id) { replacement_declined_ = false; return; }
        enrollment_saving_ = true; enrollment_attempt_ = state.enrollment_attempt;
        emit("confirm-enrollment", {values_["enroll-id"], values_["enroll-group"], values_["enroll-tag"]}); return;
    }
    if (action == "enrollment-retake") {
        emit("action", {"X"}); dismissOverlay();
        if (page_ == "recognition") browse("reference-photo");
        else if (state.image_first || !state.connected) browse("feature-photo");
        else emit("action", {selected_task_});
        return;
    }
    if (action == "mode:X" && (page_ == "verification" || page_ == "liveness") &&
        !page_history_.empty() && page_history_.back() == "recognition") back(state);
    else if (action.rfind("mode:", 0) == 0) emit("action", {action.substr(5)});
    else if (action == "connect") emit("connect", {values_["device"]});
    else if (action == "mirror" || action == "next" || action == "pause" || action == "cancel-import") emit(action);
    else if (action == "clear-reference") confirm({"clear-reference", {}, {}}, "Clear reference?", "Remove the saved verification reference. Face library entries and captured photos will be kept.");
    else if (action.rfind("image:", 0) == 0) emit("image", {action.substr(6), values_["photo-a"], values_["photo-b"], "", "", ""});
    else if (action == "gallery-load") {
        clearLibrarySelection();
        library_scroll_=0;library_clear_pending_=true;library_more_pending_=false;
        for (const char* key : {"query-id", "query-group", "query-tag"}) values_[key] = trimText(values_[key]);
        emit("gallery", {"0", values_["query-id"], "", ""});
    } else if (action == "reference") { emit("reference", {values_["selected-id"]}); if (!page_history_.empty() && page_history_.back() == "verification") back(state); }
    else if (action == "metadata") {
        if (metadata_pending_) return;
        values_["selected-group"] = trimText(values_["selected-group"]); values_["selected-tag"] = trimText(values_["selected-tag"]);
        for(const char* name:{"selected-group","selected-tag"})if(values_[name].size()>HIFACE_SEARCH_MAX_TEXT_BYTES){notice_="Metadata must be at most 1024 UTF-8 bytes.";invalid_field_=name;return;}
        metadata_pending_=true;metadata_attempt_=state.metadata_attempt;
        emit("metadata", {values_["selected-id"], values_["selected-group"], values_["selected-tag"]});
    }
    else if (action == "delete") confirm({"delete", {values_["selected-id"]}, {}}, "Delete this face?", "Face ID: " + values_["selected-id"] + ". This entry will be removed from the library.");
    else if (action == "export") emit("export", {values_["exchange-path"]});
    else if (action == "import-demo") { library_menu_ = false; confirm({"import", {state.demo_features, "features", ""}, {}}, "Import synthetic test data?", "10000 synthetic demo features for import and performance testing, not enrolled real users. Matching IDs are replaced; completed batches remain if stopped."); }
    else if (action == "import-features" || action == "import-images") confirm({"import", {values_["exchange-path"], action == "import-images" ? "images" : "features", values_["query-group"]}, {}}, "Import into your library?", "Entries with matching IDs will be replaced. Stopping the import keeps completed batches.");
    else if (action == "settings-apply") {
        Command command{"settings", {}, settingsFields(state.settings)};
        for (auto& f : command.fields) if (settingVisible(f.key)) {
            if (f.key == "group" || f.key == "tag") values_["setting:" + f.key] = trimText(values_["setting:" + f.key]);
            f.value = values_["setting:" + f.key];
        }
        try { parseSettings(command.fields); }
        catch (const DemoError& error) {
            notice_ = error.message;
            for (const auto& f : command.fields) if (error.message.find(f.key) != std::string::npos) {
                invalid_field_ = focused_ = "setting:" + f.key; keyboard_focus_ = "field:" + focused_; cursor_ = values_[focused_].size();
                if (page_ == "settings" && settings_tab_ == "search") search_reveal_field_ = f.key;
                if (f.key == "camera_width" || f.key == "camera_height" || f.key == "camera_fps") sdk_advanced_ = true;
                break;
            }
            return;
        }
        commands_.push_back(std::move(command)); settings_pending_ = true; settings_attempt_ = state.settings_attempt; notice_.clear(); focused_.clear();
    }
}
void DemoUi::clearLibrarySelection() {
    for (const char* key : {"selected-id", "selected-group", "selected-tag"}) values_[key].clear();
}
void DemoUi::edit(const std::string& text_value, const std::string& field) {
    if (field.empty()) return; auto& value = values_[field]; std::string clean;
    for (unsigned char c : text_value) if (c >= 32 && c != 127) clean += char(c);
    const bool replace = select_all_ && focused_ == field;
    if ((replace ? 0 : value.size()) + clean.size() > 4096) { notice_ = "Input is limited to 4096 bytes."; return; }
    if (replace) { value.clear(); cursor_ = 0; select_all_ = false; }
    const auto position = focused_ == field ? std::min(cursor_, value.size()) : value.size(); value.insert(position, clean); if (focused_ == field) cursor_ = position + clean.size(); invalid_field_.clear(); notice_.clear();
}
void DemoUi::paste(const std::string& text_value, const std::string& field) {
    if (field != focused_) return;
    for (const auto& control : controls_) if (control.field == field && control.enabled) { edit(text_value, field); return; }
}
std::string DemoUi::selectedText() const { const auto it = values_.find(focused_); return select_all_ && it != values_.end() ? it->second : ""; }
void DemoUi::click(int x, int y, const ViewState& state) {
    pointer(x, y);
    library_drag_active_=false;
    try {
        for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) if (it->bounds.contains(x, y)) {
            if (!it->enabled) return;
            if (it->action.rfind("soft:", 0) == 0) { const auto action = it->action; softKeyboardKey(action, state); return; }
            keyboard_focus_ = it->id(); select_all_ = false;
            if (!it->field.empty()) {
                const bool had_caret = focused_ == it->field; const size_t previous_cursor = cursor_; focused_ = it->field;
                const auto& value = values_[focused_]; size_t at = std::min(it->text_start,value.size());
                const int wanted = x-it->bounds.x-10; int previous_x = 0;
                while (at < value.size()) {
                    size_t next = at+1; while (next < value.size() && (static_cast<unsigned char>(value[next]) & 0xc0) == 0x80) ++next;
                    const int px = measure_(value.substr(it->text_start,next-it->text_start),it->font) + (had_caret && previous_cursor < next ? measure_("|",it->font) : 0);
                    if (wanted < (previous_x+px)/2) break;
                    at = next; previous_x = px;
                }
                cursor_ = at;
                if (soft_keyboard_enabled_) {
                    soft_keyboard_target_ = focused_; soft_keyboard_label_ = it->label; soft_keyboard_open_ = true;
                }
            }
            else { focused_.clear(); handle(it->action, state); }
            return;
        }
        if (soft_keyboard_open_) { softKeyboardKey("soft:done", state); return; }
        if(page_=="gallery" && library_tab_=="people" && library_area_.contains(x,y) && !metadata_dialog_ && !confirming_ && !browsing_ && !state.importing){library_drag_active_=true;library_drag_y_=y;}
        focused_.clear(); keyboard_focus_.clear(); select_all_ = false;
    } catch (const DemoError& error) { notice_ = error.message; }
    catch (const std::exception& error) { notice_ = error.what(); }
}
bool DemoUi::defersClick(int x, int y) const {
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if (it->enabled && it->bounds.contains(x, y)) {
            return it->action.rfind("recognition-verify:", 0) == 0;
        }
    }
    return false;
}
void DemoUi::beginDeferredClick(int x) {
    if (page_ != "recognition") return;
    reference_drag_active_ = true;
    reference_drag_origin_x_ = x;
    reference_drag_origin_scroll_ = reference_scroll_;
}
void DemoUi::longPress(int x, int y, const ViewState& state) {
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if (!it->enabled || !it->bounds.contains(x, y) ||
            it->action.rfind("recognition-verify:", 0) != 0) continue;
        const auto index = std::stoul(it->action.substr(19));
        if (index >= state.captured_faces.size()) return;
        const auto& id = state.captured_faces[index].id;
        confirm({"delete-captured-reference", {id}, {}}, "Delete this face?",
            "Face ID: " + id + ". Enroll it again to restore this reference.");
        return;
    }
}
std::string DemoUi::resultText(const ViewState& state) const {
    if (page_ == "image-search" && state.photo_search && !state.photo_search_busy &&
        selected_image_face_ < int(state.photo_search->faces.size())) {
        const auto& face = state.photo_search->faces[selected_image_face_];
        std::string result = "Face " + std::to_string(selected_image_face_+1) + ": " + face.label;
        if (face.matched()) result += "\nGroup: " + face.matches.front().group + "\nTag: " + face.matches.front().tag;
        return result;
    }
    if(page_ == "images" && state.comparison_similarity) return "Similarity " + number(*state.comparison_similarity*100,2) + "%";
    return {};
}
void DemoUi::key(Key key_value, const std::string& value, bool shift, const ViewState& state) {
    if(page_=="recognition"&&!confirming_&&!browsing_&&!soft_keyboard_open_){
        if(key_value==Key::PreviousPage||key_value==Key::NextPage||key_value==Key::Home||key_value==Key::End){
            recognition_scroll_=key_value==Key::Home?0:key_value==Key::End?recognition_max_scroll_:
                std::clamp(recognition_scroll_+(key_value==Key::PreviousPage?-240:240),0,recognition_max_scroll_);return;
        }
        if((key_value==Key::Left||key_value==Key::Right)&&!state.captured_faces.empty()&&keyboard_focus_.rfind("recognition-verify:",0)==0){
            int index=std::stoi(keyboard_focus_.substr(19));index=std::clamp(index+(key_value==Key::Left?-1:1),0,int(state.captured_faces.size())-1);
            keyboard_focus_="recognition-verify:"+std::to_string(index);
            const int left = index * reference_tile_step;
            const int visible_margin = std::max(0, recognition_reference_area_.w - reference_tile_width);
            reference_scroll_ = std::clamp(reference_scroll_, left - visible_margin, left);
            reference_scroll_=std::clamp(reference_scroll_,0,reference_max_scroll_);return;
        }
    }
    if (soft_keyboard_open_) {
        if (key_value == Key::Escape || key_value == Key::Enter) { softKeyboardKey("soft:done", state); return; }
        if (key_value == Key::Tab || key_value >= Key::Page1 && key_value <= Key::Page5) return;
    }
    if (key_value == Key::Escape) {
        if (uvc_settings_open_) { handleUvcSettings("uvc-settings-cancel", state); return; }
        if (error_details_ || (!state.ready && state.failed && !startup_home_)) { handle("error-back", state); return; }
        if (metadata_pending_) return;
        if (enrolling_ && enrollment_saving_) return;
        if (enrolling_ && !replacement_declined_ && !state.duplicate_enrollment_id.empty() && state.duplicate_enrollment_id == values_["enroll-id"]) {
            handle("replacement-cancel", state); return;
        }
        if (result_dialog_) { handle("result-close", state); return; }
        if (confirming_ || browsing_ || enrolling_ || metadata_dialog_) handle("cancel", state);
        else if (page_ == "image-search" && state.photo_search_busy) { focused_.clear(); keyboard_focus_.clear(); emit("cancel-image-search"); }
        else if (!focused_.empty()) { focused_.clear(); keyboard_focus_.clear(); select_all_ = false; }
        else if (camera_menu_) { camera_menu_ = false; }
        else back(state);
        return;
    }
    if(browsing_ && !browser_entries_.empty() &&
        (key_value==Key::Up || key_value==Key::Down || key_value==Key::PreviousPage || key_value==Key::NextPage ||
         focused_.empty() && (key_value==Key::Home || key_value==Key::End))) {
        const bool selected=keyboard_focus_.rfind("browser-row:",0)==0;
        int index=selected?std::stoi(keyboard_focus_.substr(12)):key_value==Key::Up?int(browser_entries_.size())-1:0;
        if(key_value==Key::Home)index=0;else if(key_value==Key::End)index=int(browser_entries_.size())-1;
        else if(selected)index+=key_value==Key::Up?-1:key_value==Key::Down?1:key_value==Key::PreviousPage?-browser_rows_:browser_rows_;
        index=std::clamp(index,0,int(browser_entries_.size())-1);
        browser_offset_=index/browser_rows_*browser_rows_;focused_.clear();keyboard_focus_="browser-row:"+std::to_string(index);select_all_=false;return;
    }
    if (page_=="home" && !confirming_ && !browsing_ && !enrolling_ &&
        (key_value == Key::PreviousPage || key_value == Key::NextPage || key_value == Key::Home || key_value == Key::End)) {
        if(!embeddedDisplay() && (key_value==Key::Home || key_value==Key::End)) {
            keyboard_focus_="page:"+std::string(homePageAt(key_value==Key::Home?0:homePageCount(false)-1,false).route);
        } else keyboard_focus_.clear();
        home_scroll_ = key_value == Key::Home ? 0 : key_value == Key::End ? home_max_scroll_ :
            std::clamp(home_scroll_ + (key_value == Key::NextPage ? 240 : -240), 0, home_max_scroll_);return;
    }
    if(page_=="home" && !confirming_ && !browsing_ && !error_details_ && state.ready && !state.busy &&
       (key_value==Key::Left || key_value==Key::Right || key_value==Key::Up || key_value==Key::Down)) {
        const bool embedded=embeddedDisplay();const int entries=homePageCount(embedded);
        const HomeLayout layout(scene_.width,scene_.height,entries,embedded);
        int current=0;for(int i=0;i<entries;++i)if(keyboard_focus_=="page:"+std::string(homePageAt(i,embedded).route))current=i;
        int next=current;
        if(key_value==Key::Up && current>=layout.columns)next-=layout.columns;
        if(key_value==Key::Down && current+layout.columns<entries)next+=layout.columns;
        if(key_value==Key::Left && current%layout.columns>0)--next;
        if(key_value==Key::Right && current%layout.columns+1<layout.columns && current+1<entries)++next;
        current=next;keyboard_focus_="page:"+std::string(homePageAt(current,embedded).route);
        const auto card=layout.card(current,home_scroll_);
        if(card.y<layout.viewport.y)home_scroll_-=layout.viewport.y-card.y;
        if(card.y+card.h>layout.viewport.y+layout.viewport.h)home_scroll_+=card.y+card.h-layout.viewport.y-layout.viewport.h;
        home_scroll_=std::clamp(home_scroll_,0,layout.maxScroll());return;
    }
    if(key_value==Key::HomePage && !confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_ && !error_details_ && state.ready) {
        handle("go-home",state);return;
    }
    if(!confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_ && !error_details_ && state.ready && !state.importing) {
        if(key_value==Key::OpenPhoto && (!state.busy || state.photo_search_busy)) {
            if(page_=="image-search")browse("search-path");else if(page_=="images")browse(keyboard_focus_=="browse:photo-b" || (state.image_first && !state.image_second)?"photo-b":"photo-a");
            else if(page_=="detection" || page_=="capture" || page_=="enrollment")browse("feature-photo");return;
        }
        if(key_value==Key::Refresh && !state.busy) {
            if(page_=="gallery")handle("gallery-load",state);
            else if(page_=="image-search" && !values_["search-path"].empty())handle("image-search",state);return;
        }
        if(key_value==Key::Copy && focused_.empty()) { handle("copy-result",state); return; }
    }
    if (key_value >= Key::Page1 && key_value <= Key::Page5) {
        if (!state.ready || error_details_) return;
        if (!confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_) { const char* pages[] = {"camera", "images", "capture", "camera-settings", "image-search"}; page(pages[int(key_value) - int(Key::Page1)], state); }
        return;
    }
    if (page_ == "settings" && settings_tab_ == "search" && !confirming_ &&
        (key_value == Key::PreviousPage || key_value == Key::NextPage || focused_.empty() &&
         (key_value == Key::Up || key_value == Key::Down || key_value == Key::Home || key_value == Key::End))) {
        search_settings_scroll_ = key_value == Key::Home ? 0 : key_value == Key::End ? search_settings_max_scroll_ :
            std::clamp(search_settings_scroll_ + (key_value == Key::PreviousPage || key_value == Key::Up ? -160 : 160),0,search_settings_max_scroll_);
        focused_.clear(); keyboard_focus_.clear(); return;
    }
    if(settingsPage(page_) && !(page_=="settings" && settings_tab_=="search") && !confirming_ &&
        (key_value==Key::PreviousPage || key_value==Key::NextPage)) {
        feature_settings_scroll_=std::clamp(feature_settings_scroll_+(key_value==Key::NextPage?160:-160),0,feature_settings_max_scroll_);
        focused_.clear();keyboard_focus_.clear();return;
    }
    if (key_value == Key::Tab) {
        std::vector<const Control*> active; for (const auto& c : controls_) if (c.enabled) active.push_back(&c);
        if (active.empty()) return;
        auto it = std::find_if(active.begin(), active.end(), [&](const Control* c) { return c->id() == keyboard_focus_; });
        const size_t index = it == active.end() ? shift ? active.size() - 1 : 0 : (it - active.begin() + (shift ? active.size() - 1 : 1)) % active.size();
        keyboard_focus_ = active[index]->id(); focused_ = active[index]->field; cursor_ = values_[focused_].size(); select_all_ = false;
        if (page_ == "recognition") {
            const auto bounds = active[index]->bounds;const int top=64,bottom=scene_.height-72;
            if(bounds.y<top)recognition_scroll_-=top-bounds.y;
            else if(bounds.y+bounds.h>bottom)recognition_scroll_+=bounds.y+bounds.h-bottom;
            recognition_scroll_=std::clamp(recognition_scroll_,0,recognition_max_scroll_);
        }
        return;
    }
    if (!focused_.empty()) {
        const auto active = std::find_if(controls_.begin(), controls_.end(), [&](const Control& control) { return control.field == focused_ && control.enabled; });
        if (active == controls_.end()) return;
        auto& text_value = values_[focused_]; cursor_ = std::min(cursor_, text_value.size());
        auto previous = [&] { if (cursor_) { --cursor_; while (cursor_ && (static_cast<unsigned char>(text_value[cursor_]) & 0xc0) == 0x80) --cursor_; } };
        auto next = [&] { if (cursor_ < text_value.size()) { ++cursor_; while (cursor_ < text_value.size() && (static_cast<unsigned char>(text_value[cursor_]) & 0xc0) == 0x80) ++cursor_; } };
        if (key_value == Key::SelectAll) { select_all_ = true; return; }
        if (key_value == Key::Text) { edit(value, focused_); return; }
        if (key_value == Key::Enter) { submitField(state); return; }
        if (select_all_ && (key_value == Key::Backspace || key_value == Key::Delete)) { text_value.clear(); cursor_ = 0; select_all_ = false; return; }
        if (key_value == Key::Backspace) { const auto old = cursor_; previous(); text_value.erase(cursor_, old - cursor_); }
        else if (key_value == Key::Delete) { const auto old = cursor_; next(); text_value.erase(old, cursor_ - old); cursor_ = old; }
        else if (key_value == Key::Left) { if (select_all_) cursor_ = 0; else previous(); }
        else if (key_value == Key::Right) { if (select_all_) cursor_ = text_value.size(); else next(); }
        else if (key_value == Key::Home) cursor_ = 0; else if (key_value == Key::End) cursor_ = text_value.size();
        select_all_ = false; return;
    }
    if (key_value == Key::Enter || key_value == Key::Text && value == " ") {
        for (const auto& c : controls_) if (c.enabled && c.id() == keyboard_focus_ && c.field.empty()) { const auto action = c.action; handle(action, state); return; }
    }
    if (confirming_ || browsing_ || enrolling_ || result_dialog_ || metadata_dialog_ || uvc_settings_open_ || error_details_ || !state.ready) return;
    if(page_=="gallery" && library_tab_=="people") {
        int next=library_scroll_;
        if(key_value==Key::Home)next=0;else if(key_value==Key::End)next=std::max(0,int(state.gallery.size())-gallery_rows_);
        else if(key_value==Key::Down || key_value==Key::NextPage)next+=key_value==Key::NextPage?gallery_rows_:1;
        else if(key_value==Key::Up || key_value==Key::PreviousPage)next-=key_value==Key::PreviousPage?gallery_rows_:1;
        if(next!=library_scroll_)scroll(next-library_scroll_,library_area_.x+8,library_area_.y+8,state);
    }
    if (page_ == "image-search" && !state.busy) {
        if (key_value == Key::Left || key_value == Key::Up) { selectImageFace(selected_image_face_-1,state); return; }
        if (key_value == Key::Right || key_value == Key::Down) { selectImageFace(selected_image_face_+1,state); return; }
        if (key_value == Key::Home) { selectImageFace(0,state); return; }
        if (key_value == Key::End) { selectImageFace(state.photo_search ? int(state.photo_search->faces.size())-1 : 0,state); return; }
        if (key_value == Key::PreviousPage || key_value == Key::NextPage) { selectImageFace(selected_image_face_ + (key_value == Key::PreviousPage ? -image_face_rows_ : image_face_rows_),state); return; }
    }
    if (key_value == Key::Text && value.size() == 1 && cameraPage(page_) && content_enabled_) {
        const char c = char(std::toupper(static_cast<unsigned char>(value[0])));
        if (c == 'X' && state.connected) handle("mode:X", state);
        else if (std::string("DCLVES").find(c) != std::string::npos) {
            for (const auto& feature : demo_pages) if (feature.camera_mode == c) { page(feature.route, state); break; }
        }
        else if (c == 'M') handle("mirror", state); else if (c == 'N') handle("next", state);
        else if (c == 'P' && (state.mode == 'S' || state.mode == 'P')) handle("pause", state); else if (c == 'Q') requestClose(state);
    }
}
void DemoUi::browser() {
    controls_.clear(); const int w = std::min(760, scene_.width - 80), h = std::min(548, scene_.height - 80), x = (scene_.width - w) / 2, y = (scene_.height - h) / 2;
    scene_.box({0, 0, scene_.width, scene_.height}, 0x253342); card({x, y, w, h});
    text(x + 22, y + 34,
        browser_target_ == "exchange-path" ? "Choose a JSON file or folder" : browser_target_=="image-folder"?"Choose an image folder":"Choose a photo", ink, w - 44, Font::Title);
    field({x + 22, y + 58, w - 218, 56}, "browser-path", "Directory", browser_directory_);
    button({x + w - 184, y + 79, 74, 34}, "Open", "browser-go"); button({x + w - 100, y + 79, 78, 34}, "Parent", "browser-up");
    const int row_y = y + 136, rh = 34;
    browser_rows_=std::clamp((h-230)/rh,1,8);
    for (int i = 0; i < browser_rows_ && browser_offset_ + i < int(browser_entries_.size()); ++i) {
        const int index = browser_offset_ + i; const auto& e = browser_entries_[index]; std::error_code error; const bool dir = e.is_directory(error);
        const Rect r{x + 22, row_y + i * rh, w - 44, rh - 2}; scene_.box(r, r.contains(pointer_x_, pointer_y_) ? tint : i % 2 ? 0xf7f9fa : surface, 4);
        text(r.x + 12, r.y + 21, e.path().filename().string() + (dir ? "/" : ""), dir ? accent : ink, r.w - 24);
        if (keyboard_focus_ == "browser-row:" + std::to_string(index)) scene_.box({r.x, r.y + r.h - 2, r.w, 2}, accent);
        controls_.push_back({r, "browser-row:" + std::to_string(index), "", true});
    }
    if (!browser_error_.empty()) {
        scene_.box({x+22,row_y,w-44,116},0xffeeeb,8);
        wrap(x+36,row_y+27,browser_error_,danger,w-72,3);
        text(x+36,row_y+96,"Change the directory above or use Parent to go back.",muted,w-72,Font::Small);
    } else if (browser_entries_.empty()) {
        text(x + 32, row_y + 30, "No matching files in this folder", ink, w - 64);
        wrap(x+32,row_y+62,
            browser_target_ == "exchange-path" ? "Choose a folder or a .json feature file." : "Supported photos: JPEG, PNG, BMP and PPM.",muted,w-64,2,Font::Small);
    }
    const int bottom = y + h - 94;
    button({x + 22, bottom, 90, 30}, "Previous", "browser-prev", 0, browser_offset_ > 0); button({x + 120, bottom, 78, 30}, "Next", "browser-next", 0, browser_offset_ + browser_rows_ < int(browser_entries_.size()));
    text(x + 220, bottom + 20, std::to_string(browser_entries_.size()) + " items", muted, w - 250, Font::Small);
    if (browser_target_ == "exchange-path" || browser_target_=="image-folder") button({x + 22, y + h - 48, 190, 34}, "Use this directory", "browser-directory", 1, browser_error_.empty());
    button({x + w - 112, y + h - 48, 90, 34}, "Cancel", "cancel");
}
void DemoUi::softKeyboardKey(const std::string& action, const ViewState& state) {
    if (!soft_keyboard_open_) return;
    focused_ = soft_keyboard_target_; keyboard_focus_ = "field:" + focused_;
    if (action == "soft:done") { soft_keyboard_open_ = false; return; }
    if (action == "soft:shift") { soft_keyboard_upper_ = !soft_keyboard_upper_; return; }
    if (action == "soft:symbols") { soft_keyboard_symbols_ = !soft_keyboard_symbols_; return; }
    if (action == "soft:backspace") { key(Key::Backspace, "", false, state); return; }
    if (action == "soft:clear") { key(Key::SelectAll, "", false, state); key(Key::Backspace, "", false, state); return; }
    if (action == "soft:space") { edit(" ", focused_); return; }
    if (action.rfind("soft:type:", 0) == 0) edit(action.substr(10), focused_);
}
void DemoUi::softKeyboard() {
    if (!soft_keyboard_open_) return;
    const auto active = std::find_if(controls_.begin(), controls_.end(), [&](const Control& c) { return c.field == soft_keyboard_target_ && c.enabled; });
    if (active == controls_.end()) { soft_keyboard_open_ = false; return; }
    const auto input_font = active->font;
    controls_.clear();
    const int w = std::min(900, scene_.width - 16), h = 376, x = (scene_.width - w) / 2, y = scene_.height - h - 8;
    scene_.box({x - 2,y - 3,w + 4,h + 6},border,12);card({x,y,w,h});
    text(x + 16,y + 28,"On-screen keyboard",ink,w - 148,Font::Title);
    button({x+w-116,y+8,100,36},"Done","soft:done",1);
    field({x+16,y+50,w-32,66},soft_keyboard_target_,soft_keyboard_label_,"",true,input_font);
    const int gap = 4, key_w = (w - 32 - 9*gap) / 10, step = key_w + gap, left = x + (w - (10*key_w+9*gap)) / 2;
    auto character = [&](int px, int py, char value) {
        if (!soft_keyboard_symbols_ && soft_keyboard_upper_) value = char(std::toupper(static_cast<unsigned char>(value)));
        button({px,py,key_w,42},std::string(1,value),"soft:type:"+std::string(1,value),0,true,Font::Large);
    };
    const std::string rows[] = {"1234567890",soft_keyboard_symbols_ ? "!@#$%&*()?" : "qwertyuiop",soft_keyboard_symbols_ ? "-_+=:;,.'" : "asdfghjkl"};
    for (int row=0;row<3;++row) {
        const int inset = (10-int(rows[row].size()))*step/2;
        for (size_t i=0;i<rows[row].size();++i) character(left+inset+int(i)*step,y+118+row*48,rows[row][i]);
    }
    button({left,y+262,key_w,42},"A/a","soft:shift",soft_keyboard_upper_?2:0,!soft_keyboard_symbols_,Font::Small);
    const std::string last = soft_keyboard_symbols_ ? "[]{}<>/" : "zxcvbnm";
    for (size_t i=0;i<last.size();++i) character(left+(int(i)+1)*step,y+262,last[i]);
    button({left+8*step,y+262,key_w*2+gap,42},"Delete","soft:backspace",0);
    button({left,y+310,key_w*2+gap,42},soft_keyboard_symbols_?"ABC":"Symbols","soft:symbols",soft_keyboard_symbols_?2:0);
    button({left+2*step,y+310,key_w*2+gap,42},"Clear","soft:clear",0);
    button({left+4*step,y+310,key_w*2+gap,42},"Space","soft:space",0);
    for(int i=0;i<4;++i) character(left+(6+i)*step,y+310,std::string("-_.@")[i]);
}
void DemoUi::modal(const ViewState& state) {
    if (uvc_settings_open_) { uvcSettingsDialog(state); return; }
    if (browsing_) { browser(); return; }
    if(metadata_dialog_) {
        controls_.clear();const int w=std::min(590,scene_.width-64),h=420,x=(scene_.width-w)/2,y=(scene_.height-h)/2;
        scene_.box({0,0,scene_.width,scene_.height},0x253342);card({x,y,w,h});
        text(x+24,y+38,"Edit face metadata",ink,w-48,Font::Title);
        button({x+w-130,y+12,106,30},copied_?"Copied":"Copy Face ID","copy-face-id",copied_?2:0,true,Font::Small);
        wrap(x+24,y+78,"Face ID: "+values_["selected-id"],muted,w-48,3);
        const bool enabled=!metadata_pending_ && !state.busy;
        field({x+24,y+138,w-48,56},"selected-group","Group","",enabled);
        field({x+24,y+212,w-48,56},"selected-tag","Tag","",enabled);
        if(!notice_.empty() || metadata_error_)wrap(x+24,y+306,!notice_.empty()?notice_:(state.failed ? errorPresentation(state).summary : friendly(state.status)),danger,w-48,2,Font::Small);
        button({x+24,y+h-62,112,38},"Cancel","cancel",0,enabled);
        button({x+w-184,y+h-62,160,38},metadata_pending_?"Saving...":"Save","metadata",1,enabled);
        return;
    }
    if (result_dialog_) {
        controls_.clear(); const int w = std::min(590, scene_.width - 64), h = 280, x = (scene_.width - w) / 2, y = (scene_.height - h) / 2;
        scene_.box({0,0,scene_.width,scene_.height},0x253342); card({x,y,w,h});
        text(x + 24, y + 40, state.result_title, ink, w - 48, Font::Title);
        wrap(x + 24, y + 90, (state.failed ? errorPresentation(state).summary : friendly(state.status)), ink, w - 48, 6);
        button({x + 24, y + h - 62, 130, 38}, "Close", "result-close", 0, !state.busy);
        if (state.flow_result_can_retry) button({x + w - 184, y + h - 62, 160, 38}, "Try again", "result-retry", 1, !state.busy);
        return;
    }
    if (!confirming_ && !enrolling_) return;
    controls_.clear(); const int w = std::min(590, scene_.width - 100), h = enrolling_ ? 420 : 250, x = (scene_.width - w) / 2, y = (scene_.height - h) / 2;
    scene_.box({0, 0, scene_.width, scene_.height}, 0x253342); card({x, y, w, h});
    if (enrolling_ && !replacement_declined_ && !state.duplicate_enrollment_id.empty() && state.duplicate_enrollment_id == values_["enroll-id"]) {
        text(x + 24, y + 40, "Replace this Face ID?", ink, w - 48, Font::Title);
        wrap(x + 24, y + 90, "Face ID: " + values_["enroll-id"] + ". The existing search-library feature and group will be replaced only if you confirm.", ink, w - 48, 6);
        button({x + 24, y + h - 62, 150, 38}, "Keep existing", "replacement-cancel", 0, content_enabled_);
        button({x + w - 200, y + h - 62, 176, 38}, "Replace", "replacement-confirm", 3, content_enabled_);
        return;
    }
    text(x + 24, y + 38, enrolling_ ? state.pending_capture_kind == 'C' ? "Use this face photo?" : "Enroll a face" : confirm_title_, ink, w - 48, Font::Title);
    if (enrolling_) {
        picture({x + 24, y + 64, 128, 128}, state.aligned_preview.get(), nullptr, !state.image_first && state.settings.mirror, {});
        const bool editable=!enrollment_saving_ && !state.busy;
        field({x + 176, y + 68, w - 200, 56}, "enroll-id", "Face ID (required)","",editable);
        if (state.pending_capture_kind != 'C') {
            field({x + 176, y + 140, (w - 212) / 2, 56}, "enroll-group", "Group","",editable);
            field({x + 188 + (w - 212) / 2, y + 140, (w - 212) / 2, 56}, "enroll-tag", "Tag","",editable);
        }
        wrap(x + 24, y + 242, !notice_.empty() ? notice_ : state.failed ? errorPresentation(state).summary : state.pending_capture_kind == 'C' ? "Enter a Face ID to save this capture. Saving an existing ID updates its reference." : "Review this capture. Nothing is saved until you confirm. Replacing an existing ID requires another confirmation.",
             !notice_.empty() || state.failed ? danger : muted, w - 48, 3, Font::Small);
        button({x + 146, y + h - 62, 108, 38}, state.image_first ? "Choose again" : "Retake", "enrollment-retake", 0, content_enabled_ && !enrollment_saving_);
        button({x + w - 224, y + h - 62, 200, 38}, enrollment_saving_ ? "Saving..." : state.pending_capture_kind == 'C' ? "Done" : "Confirm and save", "enrollment-start", 1, content_enabled_ && state.pending_enrollment && !enrollment_saving_);
    } else {
        wrap(x + 24, y + 82, confirm_message_, muted, w - 48, 5);
        button({x + w - 184, y + h - 62, 160, 38}, pending_.type == "ui-quit" ? "Exit" : "Confirm", "confirm",
            pending_.type == "delete" || pending_.type == "delete-captured-reference" ? 3 : 1, !state.busy);
    }
    button({x + 24, y + h - 62, 108, 38}, "Cancel", "cancel", 0, !enrolling_ || !enrollment_saving_ && !state.busy);
}
const Scene& DemoUi::render(const ViewState& state, int width, int height) {
    if(!embeddedDisplay() && page_==RgbIrSearchPage::route){page_="home";page_history_.clear();}
    scene_.draws.clear(); scene_.width = width; scene_.height = height; scene_.clip = {0, 0, width, height}; controls_.clear(); image_result_area_ = {};library_area_={};feature_settings_area_={};
    content_enabled_ = state.ready && !state.busy && !state.importing;
    if ((!state.ready && state.failed && !startup_home_) || error_details_) { startupFailure(state); return scene_; }
    if (state.ready && !initialized_) {
        initialized_ = true; values_["device"] = observed_device_ = state.device; values_["exchange-path"] = state.data_directory + "/features.json"; resetDraft(state.settings);
        const char* start_search = std::getenv("HIFACE_START_SEARCH");
        const std::string_view start_mode = start_search ? start_search : "";
        const bool dual_camera = embeddedDisplay() && start_mode == "rgbir" && state.rgbir_available;
        if (start_mode == "1" || dual_camera) {
            // Queue dual-camera capture only after the SDK and saved settings are ready.
            page_ = dual_camera ? RgbIrSearchPage::route : "camera";
            if (!dual_camera) selected_task_ = "S";
            page_history_ = {"home"};
            emit("page", {page_});
        }
    }
    if(state.ready && !state.busy && observed_device_!=state.device) {
        const bool editing_draft=focused_=="device" && values_["device"]!=observed_device_;
        observed_device_=state.device;
        if(!editing_draft)values_["device"]=state.device;
    }
    if (settings_pending_ && state.settings_attempt > settings_attempt_) {
        settings_pending_ = false;
        if (!state.failed) { resetDraft(state.settings); if (page_ == "settings" && settings_tab_ == "search") back(state); }
        else if (uvc_settings_open_ && uvc_settings_tab_ == UvcSettingsTab::display) notice_ = state.status;
    }
    if (uvc_settings_pending_ && state.rgbir_settings_attempt > uvc_settings_attempt_ && !state.busy) {
        uvc_settings_pending_ = false;
        if (state.rgbir_settings_error.empty()) dismissOverlay();
        else notice_ = state.rgbir_settings_error;
    }
    if(metadata_pending_ && state.metadata_attempt>metadata_attempt_ && !state.busy) {
        metadata_pending_=false;metadata_error_=state.failed;if(!state.failed){dismissOverlay();clearLibrarySelection();}
    }
    if ((page_ == "enrollment" || page_ == "capture" || page_ == "recognition") && state.pending_enrollment && state.enrollment_generation != enrollment_generation_) {
        enrollment_generation_ = state.enrollment_generation; beginOverlay(); enrolling_ = true;
        replacement_declined_ = false;
        enrollment_saving_ = false;
        values_["enroll-id"].clear(); values_["enroll-group"].clear(); values_["enroll-tag"].clear();
        focused_ = "enroll-id"; keyboard_focus_ = "field:enroll-id"; cursor_ = values_[focused_].size();
    }
    if (enrolling_ && !state.pending_enrollment && !state.busy) dismissOverlay();
    if (enrollment_saving_ && state.enrollment_attempt > enrollment_attempt_ && !state.busy) enrollment_saving_ = false;
    if (state.saved_capture_generation != saved_capture_generation_) {
        saved_capture_generation_ = state.saved_capture_generation;
        if (page_ == "capture" && state.saved_capture_kind == 'C' || page_ == "enrollment" && state.saved_capture_kind == 'E') { dismissOverlay(); back(state); }
    }
    if (cameraPage(page_) && state.flow_result_pending && state.flow_result_generation > flow_result_generation_) {
        if (page_ == "verification" || page_ == "liveness") {
            if (showFaceFlowResult(state, faceFlowResult(state)))
                flow_result_generation_ = state.flow_result_generation;
        } else {
            flow_result_generation_ = state.flow_result_generation;
            beginOverlay(); result_dialog_ = true;
        }
    }
    if (page_=="recognition") { recognition(state,{0,0,width,height}); modal(state); softKeyboard(); return scene_; }
    if (page_=="home") { home(state, {0, 0, width, height}); modal(state); softKeyboard(); return scene_; }
    if (page_ == RgbIrSearchPage::route) {
        uvcCameraFaceSearch(state, {0, 0, width, height});
        modal(state);
        softKeyboard();
        return scene_;
    }
    if (cameraPage(page_)) {
        camera(state, {0, 0, width, height});
        modal(state);
        softKeyboard();
        return scene_;
    }
    scene_.box({0, 0, width, height}, background);
    const int cx = 24, cw = width - 48;
    const auto* feature = demoPage(page_);
    std::string title = feature ? feature->title : "HelloFace SDK";
    if (page_ == "settings") title = settings_tab_ == "detection" ? "Detection settings" : settings_tab_ == "search" ? "Search settings" : settings_tab_ == "verification" ? "Verification settings" : "Liveness settings";
    pageHeader(state, title, false);
    const bool library_page=page_=="gallery", full_library=library_page && library_tab_=="people";
    const bool search_settings = page_ == "settings" && settings_tab_ == "search";
    const bool desktop_photos=!embeddedDisplay() && (page_=="images" || page_=="image-search");
    const Rect body{cx,library_page || desktop_photos?64:104,cw,height-(desktop_photos?112:full_library?76:library_page?162:search_settings?124:202)};
    if (page_ == "images") photos(state, body); else if (page_ == "gallery") library(state, body); else if (page_ == "references") references(state, body); else if (page_ == "image-search") imageSearch(state, body); else settings(state, body);
    if(full_library || search_settings){
        if (full_library && state.failed) button({width-238,12,106,36},"Details","error-details",0);
        modal(state);softKeyboard();return scene_;
    }
    const bool rejected = state.status.find("Rejected") != std::string::npos || state.status.find("Not matched") != std::string::npos || state.status.find("timeout") != std::string::npos;
    const bool error = state.failed || !notice_.empty();
    const bool photo_page = page_ == "image-search";
    const bool warning = !error && !state.busy && (rejected || photo_page && state.photo_search && (state.photo_search->library_count == 0 || !state.photo_search->faces.empty() && state.photo_search->matched == 0));
    const uint32_t status_color = error ? danger : warning ? 0x9b6b16 : state.busy ? 0x365f86 : accent;
    if(desktop_photos) {
        scene_.box({cx,height-36,cw,24},error?0xffeeeb:surface,4);
        text(cx+12,height-19,state.failed?errorPresentation(state).summary:friendly(notice_.empty()?state.status:notice_),status_color,cw-(state.failed?126:24),Font::Small);
        if(state.failed)button({cx+cw-102,height-36,102,24},"Details","error-details",0,true,Font::Small);
        modal(state);softKeyboard();return scene_;
    }
    scene_.box({cx, height - 78, cw, 58}, error ? 0xffeeeb : warning ? 0xfff4dc : state.busy ? 0xeaf1f8 : 0xe8f3ee, 9);
    scene_.box({cx + 14, height - 58, 7, 7}, status_color, 3);
    wrap(cx + 32, height - 53, state.failed ? errorPresentation(state).summary : friendly(notice_.empty() ? state.busy ? "Working... " + state.status : state.status : notice_), status_color, cw - (state.failed ? 154 : 48), 2, Font::Small);
    if (state.failed) button({cx + cw - 116, height - 68, 102, 36}, "Details", "error-details", 0);
    modal(state); softKeyboard(); return scene_;
}
void DemoUi::pageForSmoke(unsigned index) {
    page_ = index<smokePageCount(embeddedDisplay())?smoke_pages[index]:"home"; camera_menu_ = false;
    page_history_ = page_ == "home" ? std::vector<std::string>{} : homePage(page_,embeddedDisplay()) ? std::vector<std::string>{"home"} :
        page_ == "capture" || page_ == "verification" || page_ == "liveness" || page_ == "references" ? std::vector<std::string>{"home", "recognition"} : std::vector<std::string>{"home", "camera"};
    if (page_ == "settings") { settings_tab_ = "search"; search_settings_scroll_ = 0; search_reveal_field_.clear(); }
    if (page_ == "gallery") library_tab_ = "people";
    if (cameraPage(page_)) selected_task_ = std::string(1, demoPage(page_)->camera_mode);
}
}
