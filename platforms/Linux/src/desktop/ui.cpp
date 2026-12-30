#include "ui.h"
#include "camera_zoom.h"
#include "desktop_layout.h"
#include <ctime>
#include <algorithm>
#include <clocale>
#include <cstdlib>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <unistd.h>
namespace hiface_linux_demo {
namespace {
constexpr uint32_t background = 0xf5f5f7, surface = 0xffffff, ink = 0x242029, muted = 0x69636f, border = 0xe1e5eb;
constexpr uint32_t accent = 0x077a63, tint = 0xe6f4ef, danger = 0xb33d37, dark = 0x172233;
constexpr uint32_t technology_green = 0x00f5a0;
constexpr uint32_t detection_color = 0x9c27b0;
constexpr int enrollment_button = 6;
constexpr int reference_tile_width = 80;
constexpr int reference_tile_step = reference_tile_width + 8;
constexpr std::string_view detection_limit_action = "detection-limit:";
constexpr char detection_faces_field[] = "setting:detection_faces";
constexpr char detection_contours_action[] = "toggle:setting:detailed";
constexpr int detection_limit_columns = 5;
constexpr int compact_settings_width = 620;

struct DetectionCaption {
    static constexpr int padding = 6, height = 23, gap = 2, baseline = 17;
    Rect bounds;
    const std::string& text;
    int text_width;
};

Rect detectionCaptionBounds(Rect preview, Rect face, int text_width, const std::vector<DetectionCaption>& placed) {
    const int width = std::min(preview.w, text_width + 2 * DetectionCaption::padding);
    const int height = std::min(preview.h, DetectionCaption::height);
    const int step = height + DetectionCaption::gap;
    const int x = std::clamp(face.x + face.w / 2 - width / 2, preview.x, preview.x + preview.w - width);
    const int y = std::max(preview.y, face.y - step);
    const Rect preferred{x, y, width, height};
    const auto available = [&](Rect candidate) {
        for (const auto& caption : placed) {
            const Rect overlap = candidate.intersect(caption.bounds);
            if (overlap.w && overlap.h) return false;
        }
        return true;
    };
    if (available(preferred)) return preferred;

    // Try the nearest free row, preferring the one above the face on ties.
    for (int offset = step; offset <= preview.h; offset += step) {
        for (int row : {y - offset, y + offset}) {
            if (row < preview.y || row + height > preview.y + preview.h) continue;
            const Rect candidate{x, row, width, height};
            if (available(candidate)) return candidate;
        }
    }
    return preferred;
}

Rect settingsFooterBounds(int page_height, int left, int width) {
    const int height = width < compact_settings_width ? 108 : 76;
    return {left, page_height - height, width, height};
}
namespace home_colors {
    constexpr uint32_t background = 0x023f42, text = 0xffffff;
    constexpr uint32_t canvas = 0x09292d, panel = 0x103439, surface = 0x143d43;
    constexpr uint32_t border = 0x2a5358, hover = 0x1e5156, hover_border = 0x59a69d;
    constexpr uint32_t secondary = 0xb6d0d0, inactive = 0x92b0b2, mint = 0x83efc8;
    constexpr uint32_t icon_surface = 0x20534f, arrow_surface = 0x234d52;
}
constexpr char websiteUrl[] = "https://helloface.dev/";

void scanCorners(Scene& scene, int x, int y, uint32_t color) {
    for (int horizontal : {-1, 1}) {
        for (int vertical : {-1, 1}) {
            const int corner_x = x + 9 * horizontal, corner_y = y + 9 * vertical;
            scene.line(corner_x, corner_y, x + 4 * horizontal, corner_y, color, 2);
            scene.line(corner_x, corner_y, corner_x, y + 4 * vertical, color, 2);
        }
    }
}

void homeFeatureIcon(Scene& scene, std::string_view route, int x, int y, uint32_t color) {
    const auto stroke = [&](int x1, int y1, int x2, int y2) {
        scene.line(x + x1, y + y1, x + x2, y + y2, color, 2);
    };
    const auto lens = [&](int cx, int cy, int size) {
        scene.dot(x + cx, y + cy, size, color);
        scene.dot(x + cx, y + cy, size - 4, home_colors::icon_surface);
    };
    if (route == "detection") {
        scanCorners(scene, x, y, color);
        scene.dot(x - 3, y - 2, 3, color);
        scene.dot(x + 3, y - 2, 3, color);
        stroke(-3, 4, 3, 4);
    } else if (route == "recognition") {
        scene.dot(x, y - 4, 8, color);
        stroke(-8, 8, -6, 4);
        stroke(-6, 4, 6, 4);
        stroke(6, 4, 8, 8);
    } else if (route == "camera") {
        lens(-2, -2, 14);
        stroke(3, 3, 9, 9);
    } else if (route == RgbIrSearchPage::route) {
        lens(-5, 0, 8);
        lens(5, 0, 8);
        stroke(-10, -7, 10, -7);
        stroke(-10, 7, 10, 7);
    } else if (route == "images" || route == "image-search") {
        stroke(-9, -7, 9, -7);
        stroke(-9, -7, -9, 7);
        stroke(-9, 7, 9, 7);
        if (route == "images") {
            stroke(9, -7, 9, 7);
            stroke(0, -7, 0, 7);
            scene.dot(x - 4, y, 3, color);
            scene.dot(x + 4, y, 3, color);
        } else {
            stroke(9, -7, 9, -2);
            lens(4, 3, 9);
            stroke(7, 6, 10, 9);
        }
    } else if (route == "camera-settings") {
        constexpr int knobs[] = {3, -4, 1};
        for (int row = 0; row < 3; ++row) {
            const int offset = (row - 1) * 6;
            stroke(-9, offset, 9, offset);
            scene.dot(x + knobs[row], y + offset, 5, color);
        }
    }
}
bool sdkSetting(const std::string& key) { return key.rfind("camera_", 0) == 0 || key == "mirror" || key == "ui_rotation"; }
bool settingsPage(const std::string& page) { return page == "settings" || page == "camera-settings"; }
bool detectionSettingsPage(const std::string& page, const std::string& tab) { return page == "settings" && tab == "detection"; }
bool faceFlowCamera(std::string_view page) { return page == "verification" || page == "liveness"; }
bool comparisonProcessing(const ViewState& state) {
    return state.comparison_first_processing || state.comparison_second_processing;
}
bool comparisonReady(const ViewState& state) {
    return state.comparison_first_ready && state.comparison_second_ready && !comparisonProcessing(state) &&
        state.comparison_first_error.empty() && state.comparison_second_error.empty();
}
bool comparisonResultAvailable(const ViewState& state) {
    return comparisonReady(state) && !state.busy && !state.failed && state.comparison_similarity.has_value();
}
const char* faceFlowTitle(bool verification) { return verification ? "1:1 Face Verification" : "Liveness Detection"; }
struct FaceFlowFields { const char* action_liveness; const char* actions; const char* record_video; };
constexpr FaceFlowFields verification_fields{"verification_action_liveness", "verification_actions", "verification_record_video"};
constexpr FaceFlowFields liveness_fields{"action_liveness", "actions", "record_video"};
constexpr std::string_view face_options_action = "face-options:";
constexpr std::pair<const char*, const char*> face_actions[] = {
    {"blink", "Blink"}, {"mouth", "Open mouth"}, {"shake", "Shake head"}, {"nod", "Nod"}};
std::string recognitionKey(const char* name) { return std::string("recognition:") + name; }
bool faceFlowField(const std::string& key, bool verification) {
    return verification ? key == verification_fields.actions || key == "verification_liveness" : key == liveness_fields.actions;
}
std::vector<std::string> faceActionList(const std::string& sequence) {
    std::istringstream stream(sequence);
    std::vector<std::string> actions;
    for (std::string action; std::getline(stream, action, ',');) actions.push_back(std::move(action));
    return actions;
}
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
}
std::string DemoUi::friendly(const std::string& text) const {
    if (text.find("LICENSE_") != std::string::npos) {
        if (auto message = accessMessage(statusInDiagnostic(text), access_error_mapper_); !message.empty()) return message;
    }
    if (text.find("IMAGE_NO_FACE") != std::string::npos) return "No face found. Choose a clear photo with a visible face.";
    if (text.find("IMAGE_FACE_TOO_BLURRY") != std::string::npos) return "Face is blurry. Choose a clearer photo.";
    if (text.find("IMAGE_FACE_TOO_SMALL") != std::string::npos) return "The face is too small. Choose a photo with a face at least 100 pixels wide and high.";
    if (text.find("GALLERY_FULL") != std::string::npos) return galleryFullMessage();
    return text;
}
DemoUi::DemoUi(Measure measure, AccessErrorMapper mapper)
    : measure_(std::move(measure)), access_error_mapper_(mapper) {
    if (!measure_) measure_ = [](const std::string& value, Font font) {
        const bool large = font == Font::Large || font == Font::LargeBold;
        int width = 0; for (unsigned char c : value) if ((c & 0xc0) != 0x80) width += c < 128 ? (font == Font::Result ? 15 : font == Font::Title ? 12 : large ? 10 : font == Font::Caption ? 9 : font == Font::Small || font == Font::Tiny ? 6 : 7) : (font == Font::Result ? 30 : font == Font::Title ? 22 : large ? 18 : font == Font::Caption ? 15 : font == Font::Tiny ? 12 : 14); return width;
    };
}
void DemoUi::text(int x, int y, std::string value, uint32_t color, int max_width, Font font, bool centered, int measured) {
    for (auto& c : value) if (static_cast<unsigned char>(c) < 32) { c = ' '; measured = -1; }
    if (max_width <= 0) return;
    if (measured < 0) measured = measure_(value, font);
    if (measured > max_width) {
        if (measure_("...", font) > max_width) return;
        while (!value.empty() && measure_(value + "...", font) > max_width) {
            size_t end = value.size() - 1; while (end && (static_cast<unsigned char>(value[end]) & 0xc0) == 0x80) --end; value.resize(end);
        }
        value += "...";
        measured = measure_(value, font);
    }
    if (centered) x += (max_width - measured) / 2;
    scene_.text(x, y, std::move(value), color, font, measured);
}
std::vector<std::string> DemoUi::wrappedLines(const std::string& value, int width, int max_lines, Font font) const {
    if (width <= 0 || max_lines <= 0) return {};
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
    if (int(lines.size()) > max_lines) {
        lines.resize(max_lines);
        lines.back() += "...";
    }
    return lines;
}
int DemoUi::wrap(int x, int y, const std::string& value, uint32_t color, int width, int max_lines, Font font, bool bottom_center) {
    const auto lines = wrappedLines(value, width, max_lines, font);
    const int step = font == Font::Large || font == Font::Title ? 26 : 19;
    const int count = int(lines.size());
    if (bottom_center && count > 0) y -= (count - 1) * step;
    for (int i = 0; i < count; ++i)
        text(x, y + i * step, lines[i], color, width, font, bottom_center);
    return count * step;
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
        color = enabled ? home_colors::text : home_colors::inactive;
    }
    const bool search = page_ == "camera" || page_ == RgbIrSearchPage::route;
    if (search) {
        fill = primary && enabled ? (hover ? 0xb0f5da : home_colors::mint) :
               hover || selected ? home_colors::hover : home_colors::surface;
        line = primary && enabled ? fill : selected && enabled ? home_colors::mint : home_colors::border;
        color = enabled ? primary ? home_colors::canvas : text_on_dark : home_colors::inactive;
    }
    if (style == enrollment_button) {
        if (enabled) color = home_colors::background;
        if (enabled && (hover || keyboard_focus_ == action))
            scene_.box({r.x + 9, r.y + r.h - 3, r.w - 18, 2}, color);
    } else {
        scene_.box(r, keyboard_focus_ == action ? (home || search ? home_colors::text : accent) : line, home ? 14 : 8);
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
DemoUi::ImageFit DemoUi::fitImage(Rect frame, int width, int height, bool fill, Rect guide) {
    if (frame.w <= 0 || frame.h <= 0 || width <= 0 || height <= 0) return {};
    double scale = fill ? std::max(double(frame.w) / width, double(frame.h) / height)
                        : std::min(double(frame.w) / width, double(frame.h) / height);
    Rect center = frame;
    int w, h;
    if (guide.w > 0) {
        // Target 84% of aspect fit (8% per edge), keeping at least two display pixels beyond
        // the circle on each side. Image and overlays share the same unrounded scale.
        //
        // 预览宽高取等比适配尺寸的 84%（每边内收 8%），短边在圆框两侧至少各留两个显示像素。
        // 画面和叠加层共用取整前的比例。
        scale = std::max(scale * 0.84, double(guide.w + 4) / std::min(width, height));
        center = guide;
        w = std::lround(width * scale);
        h = std::lround(height * scale);
    } else {
        w = std::max(fill ? frame.w : 1, int(width * scale));
        h = std::max(fill ? frame.h : 1, int(height * scale));
    }
    return {{center.x + (center.w - w) / 2, center.y + (center.h - h) / 2, w, h}, scale};
}
bool DemoUi::watchingSearch(const ViewState& state) const {
    // Leave page transitions, dialogs, configuration and database work alone.
    if (!running_ || !state.ready || state.busy || state.failed || state.importing ||
        state.writes_pending || state.pending_enrollment || state.flow_result_pending ||
        camera_menu_ || uvc_settings_open_ || uvc_settings_pending_ || settings_pending_ ||
        confirming_ || browsing_ || enrolling_ || metadata_dialog_ || result_dialog_ ||
        error_details_ || !canShowAccessNotice()) return false;
    // An open, a first frame or a driver close can stall with no preview to display.
    // Only the deliberate retry delay disarms a running dual search.
    if (state.rgbir)
        return page_ == RgbIrSearchPage::route && state.rgbir->running && !state.rgbir->waiting_to_reopen &&
            state.rgbir_settings_error.empty();
    return page_ == "camera" && state.mode == 'S' && state.connected && state.frame;
}

void DemoUi::picture(Rect r, const Image* image, const CameraFrame* camera, bool mirror,
                     const std::vector<Box>& boxes, bool fill, Rect guide, double box_scale) {
    const int iw = image ? image->width : camera ? camera->width : 0, ih = image ? image->height : camera ? camera->height : 0;
    const auto* data = image ? &image->rgba : camera ? &camera->rgba : nullptr;
    if (!data || data->empty() || iw <= 0 || ih <= 0) { empty(r, "No image yet", "Choose a photo or capture a face"); return; }
    scene_.box(r, 0x101a29, 8);
    const ImageFit fit = fitImage(r, iw, ih, fill, guide);
    const Rect image_rect = fit.bounds;
    const double scale = fit.scale * box_scale;
    // Crop preview and face overlays together; keep the original camera aspect ratio.
    //
    // 预览与人脸叠加层共用裁切和坐标，保持原始比例，不拉伸画面或复制相机缓冲。
    const auto old_clip = scene_.clip; scene_.clip = scene_.clip.intersect(r);
    scene_.image(image_rect, data->data(), iw, ih, mirror, camera && camera->x11_bgrx);
    scene_.clip = scene_.clip.intersect(image_rect);
    const bool live_search = camera && (page_ == "camera" || page_ == RgbIrSearchPage::route);
    const bool detection = page_ == "detection";
    const double overlay_width = iw / box_scale;
    const auto project = [&](const HiFacePointV1& point) {
        const double x = mirror ? overlay_width - point.x : point.x;
        return std::pair{image_rect.x + int(x * scale), image_rect.y + int(point.y * scale)};
    };
    std::vector<DetectionCaption> captions;
    if (detection) captions.reserve(boxes.size());
    for (const auto& box : boxes) {
        const uint32_t box_color = detection ? detection_color : page_ == "image-search" && box.selected ? 0xffcf66 :
            box.search_mark == SearchMark::Pending ? 0xa4b4c9 :
            box.search_mark == SearchMark::Rejected ? 0xff3c3c : box.search_mark == SearchMark::Matched ? 0x28dc64 : technology_green;
        if (!detection || !box.label.empty()) {
            const double left = mirror ? overlay_width - box.x - box.width : box.x;
            int x = image_rect.x + int(left * scale);
            int bw = std::max(1, int(box.width * scale));
            if (live_search) {
                const int padding = std::lround(box.width * scale / 10.0);
                const int start = std::clamp(int(std::lround(left * scale)) - padding, 0, image_rect.w);
                const int end = std::clamp(int(std::lround((left + box.width) * scale)) + padding, 0, image_rect.w);
                x = image_rect.x + start;
                bw = end - start;
            }
            const int y = image_rect.y + int(box.y * scale), bh = std::max(1, int(box.height * scale));
            const auto visible = Rect{x, y, bw, bh}.intersect(scene_.clip);
            if (!visible.w || !visible.h) continue;
            const int stroke = std::min({bw, bh, detection ? 2 : box.selected ? 6 : 4});
            scene_.box({x, y, bw, stroke}, box_color);
            scene_.box({x, y + bh - stroke, bw, stroke}, box_color);
            scene_.box({x, y, stroke, bh}, box_color);
            scene_.box({x + bw - stroke, y, stroke, bh}, box_color);
            if (detection) {
                const int measured = measure_(box.label, Font::Body);
                const Rect bounds = detectionCaptionBounds(scene_.clip, visible, measured, captions);
                captions.push_back({bounds, box.label, measured});
            } else if (!box.label.empty()) {
                const int measured = measure_(box.label, Font::Title);
                const int label_width = std::min(scene_.clip.w, std::max(bw, measured + 20));
                const int label_x = std::clamp(x, scene_.clip.x, scene_.clip.x + scene_.clip.w - label_width);
                const int label_y = std::max(scene_.clip.y, y - 36);
                scene_.box({label_x, label_y, label_width, 34}, live_search ? 0xe6e6e6 : dark, 5);
                text(label_x + 10, label_y + 25, box.label, live_search ? ink : text_on_dark,
                     label_width - 20, Font::Title, false, measured);
            }
        }
        if (live_search) continue;
        if (detection) {
            // Draw the outline under the contour strokes.
            for (int pass = 0; pass < 2; ++pass) {
                for (const auto& line : box.contours) {
                    const auto [x1, y1] = project(line[0]);
                    const auto [x2, y2] = project(line[1]);
                    scene_.line(x1, y1, x2, y2, pass ? 0x00bccd : 0x002d34, pass ? 2 : 4);
                }
            }
        }
        for (const auto& point : box.points) {
            if (point.x >= 0 && point.x < iw && point.y >= 0 && point.y < ih) {
                const auto [x, y] = project(point);
                scene_.dot(x, y, detection ? 5 : 7, box_color);
            }
        }
    }
    // Paint labels last so another face's contours cannot cover the text.
    for (const auto& [bounds, label, measured] : captions) {
        scene_.box(bounds, dark, 4);
        text(bounds.x + DetectionCaption::padding, bounds.y + DetectionCaption::baseline, label, text_on_dark,
             bounds.w - 2 * DetectionCaption::padding, Font::Body, false, measured);
    }
    scene_.clip = old_clip;
}
void DemoUi::reportVideoOpenError(bool sharing) {
    if (page_ != "recognition") return;
    if (sharing) notice_ = chineseLabels() ? u8"视频分享失败。" : "Could not share the video.";
    else notice_ = chineseLabels() ? u8"视频无法播放。" : "Could not play the video.";
}
// Lay out the local option drafts and result alongside confirmed references from the worker snapshot.
void DemoUi::recognition(const ViewState& state, Rect bounds) {
    scene_.box(bounds, background);
    const bool enabled = content_enabled_;
    const bool touch = embeddedDisplay();
    const int header = navigationHeader("Face Recognition", canNavigate(state), false);
    constexpr int gap = 14, inset = 16;
    const int width = std::min(bounds.w - 24, 1120), margin = (bounds.w - width) / 2;
    const bool wide = width >= 826;
    const int verify_width = wide ? (width - gap) * 58 / 100 : width;
    const int live_width = wide ? width - verify_width - gap : width;
    const bool chinese = chineseLabels();
    const auto hint_font = touch ? Font::Body : Font::Small;
    const std::string reference_hint = chinese ? u8"点头像开始验证，长按可删除。"
                                               : "Select a portrait to verify. Hold to delete.";
    const auto action_rows = [&](int card_width, const FaceFlowFields& keys) {
        return values_[recognitionKey(keys.action_liveness)] == "1" ? (card_width >= 440 ? 1 : 2) : 0;
    };
    const int verify_rows = action_rows(verify_width, verification_fields);
    const int live_rows = action_rows(live_width, liveness_fields);
    constexpr int choices_y = 140, choice_step = 42;
    const std::string video_hint = chinese ? u8"将识别检测过程录制无声音视频"
                                           : "Record the recognition and liveness check without audio.";
    const auto video_height = [&](int card_width) {
        return measure_(video_hint, hint_font) > card_width - 2 * inset ? 84 : 65;
    };
    const int verify_options = choices_y + verify_rows * choice_step + video_height(verify_width);
    const int live_options = choices_y + live_rows * choice_step + video_height(live_width) + 6;
    if (state.captured_faces.size() > reference_count_) reference_scroll_ = 0;
    reference_count_ = state.captured_faces.size();
    const bool has_references = reference_count_ > 0;
    const int strip_width = verify_width - 2 * inset;
    const int hint_lines = has_references && !state.failed && measure_(reference_hint, hint_font) > strip_width ? 2 : 1;
    const int strip_height = has_references ? 96 : 20;
    reference_max_scroll_ = std::max(0, int(reference_count_) * reference_tile_step - strip_width);
    const int pager_height = reference_max_scroll_ > 0 ? 32 : 0;
    const int strip_offset = verify_options + (has_references ? hint_lines * 19 + 16 : 32);
    const int verify_height = strip_offset + strip_height + (pager_height ? pager_height + 6 : 0) + 58;
    const int live_height = live_options + 60;
    const int cards_height = wide ? std::max(verify_height, live_height) : verify_height + gap + live_height;
    constexpr int result_gap = 12, min_text_width = 206;
    constexpr int field_step = 26, reason_height = 62, result_actions_height = 56;
    constexpr int preview_width = 160, preview_height = 120;
    const int card_right = margin + width, text_left = margin + 18;
    const int width_limit = std::clamp(card_right - text_left - result_gap - min_text_width - 36,
        0, preview_width);
    const Image* frame = recognition_result_ ? recognition_result_->frame.get() : nullptr;
    const Rect fitted = frame && width_limit > 0
        ? fitImage({0, 0, width_limit, preview_height}, frame->width, frame->height).bounds : Rect{};
    int result_content_height = 0;
    if (recognition_result_) {
        const auto& result = *recognition_result_;
        const int field_count = !result.reference_id.empty() + !result.similarity.empty() + !result.liveness.empty();
        const int summary_height = 64 + field_count * field_step + (result.reason.empty() ? 0 : reason_height);
        result_content_height = std::max(summary_height, fitted.h + 2 * result_gap);
    }
    // Align the fitted pixels on the right. Letterboxing inside the preview must not change the gap.
    const int preview_inset = (result_content_height - fitted.h) / 2;
    const int preview_right = card_right - preview_inset;
    const int result_height = recognition_result_ ? result_content_height + result_actions_height : 0;
    const int cards_offset = result_height ? result_height + result_gap : 0;
    const int bottom = notice_.empty() ? 12 : 40;
    const Rect viewport{margin, header + 12, width, std::max(1, bounds.h - header - 12 - bottom)};
    recognition_viewport_ = viewport;
    const int total = cards_height + cards_offset;
    recognition_max_scroll_ = std::max(0, total - viewport.h);
    recognition_scroll_ = std::clamp(recognition_scroll_, 0, recognition_max_scroll_);
    const auto old_clip = scene_.clip;
    scene_.clip = viewport;
    const int top = viewport.y - recognition_scroll_;
    const Rect verify{margin, top + cards_offset, verify_width, verify_height};
    const Rect live{wide ? margin + verify_width + gap : margin, wide ? verify.y : verify.y + verify_height + gap,
                    live_width, live_height};
    card(verify);
    card(live);
    const auto options = [&](Rect section, bool verification, int rows) {
        const auto& keys = verification ? verification_fields : liveness_fields;
        const std::string prefix = std::string(face_options_action) + (verification ? "V:" : "L:");
        const int x = section.x + inset, y = section.y, w = section.w - 2 * inset;
        if (verification)
            toggle(x, y + 47, w, recognitionKey("verification_liveness"), "Passive liveness", enabled, Font::Large);
        else
            text(x, y + 73, "Passive liveness is always on", ink, w, Font::Body);
        toggle(x, y + 93, w, recognitionKey(keys.action_liveness), "Action liveness", enabled, Font::Large);
        if (rows) {
            const auto selected = faceActionList(values_[recognitionKey(keys.actions)]);
            const int columns = 4 / rows, available = w - 8 * (columns - 1);
            for (int i = 0; i < int(std::size(face_actions)); ++i) {
                const auto& [key, label] = face_actions[i];
                const int column = i % columns, left = column * available / columns;
                const bool checked = std::find(selected.begin(), selected.end(), key) != selected.end();
                button({x + left + 8 * column, y + choices_y + i / columns * choice_step,
                        (column + 1) * available / columns - left, 38}, label, prefix + key, checked ? 2 : 0, enabled);
            }
        }
        const int video_y = y + choices_y + rows * choice_step;
        toggle(x, video_y, w, recognitionKey(keys.record_video), chinese ? u8"录制视频" : "Record video", enabled, Font::Large);
        wrap(x, video_y + 55, video_hint, muted, w, 2, hint_font);
    };
    text(verify.x + inset, verify.y + 34, chinese ? u8"1:1 人脸验证" : faceFlowTitle(true),
         ink, strip_width, Font::LargeBold);
    options(verify, true, verify_rows);
    if (!state.failed && !has_references) {
        scene_.box({verify.x + inset, verify.y + verify_options + 8, strip_width, 44}, 0xf0f3f4, 10);
        text(verify.x + inset + 12, verify.y + verify_options + 34, "No faces enrolled yet.", muted, strip_width - 24, Font::Body);
    }
    const int portraits_y = verify.y + strip_offset;
    recognition_reference_area_ = {verify.x + inset, portraits_y, strip_width, has_references ? strip_height : 0};
    reference_scroll_ = std::clamp(reference_scroll_, 0, reference_max_scroll_);
    const auto card_clip = scene_.clip;
    scene_.clip = scene_.clip.intersect(recognition_reference_area_);
    const int first_tile = reference_scroll_ / reference_tile_step;
    const GalleryEntry* focused_reference = nullptr;
    const GalleryEntry* hovered_reference = nullptr;
    for (int i = first_tile; i < int(state.captured_faces.size()); ++i) {
        const int left = i * reference_tile_step - reference_scroll_;
        if (left >= strip_width) break;
        const Rect tile{recognition_reference_area_.x + left, portraits_y, reference_tile_width, 94};
        const auto target = tile.intersect(scene_.clip);
        if (!target.w || !target.h) continue;
        const auto& row = state.captured_faces[i];
        const std::string action = "recognition-verify:" + std::to_string(i);
        if (keyboard_focus_ == action) focused_reference = &row;
        if (target.contains(pointer_x_, pointer_y_)) hovered_reference = &row;
        button(tile, "", action, 0, enabled, Font::Small);
        controls_.back().label = row.id;
        const Rect portrait{tile.x + 12, tile.y + 6, 56, 56};
        if (row.photo) picture(portrait, row.photo.get(), nullptr, false, {});
        else {
            scene_.box(portrait, tint, 16);
            scene_.dot(portrait.x + 28, portrait.y + 20, 18, accent);
            scene_.box({portrait.x + 14, portrait.y + 32, 28, 19}, accent, 9);
        }
        text(tile.x + 5, tile.y + 81, row.id, ink, 70, Font::Small, true);
    }
    scene_.clip = card_clip;
    if (state.failed) {
        wrap(verify.x + inset, verify.y + verify_options + 18, errorPresentation(state).summary, danger, strip_width, 2, hint_font);
    } else if (has_references) {
        const auto* reference = hovered_reference ? hovered_reference : focused_reference;
        if (reference) text(verify.x + inset, verify.y + verify_options + 18, "Face ID: " + reference->id, accent, strip_width, hint_font);
        else wrap(verify.x + inset, verify.y + verify_options + 18, reference_hint, muted, strip_width, 2, hint_font);
    }
    if (pager_height) {
        const int pager_y = portraits_y + strip_height + 4;
        button({verify.x + inset, pager_y, 48, pager_height}, "<", "recognition-prev", 0, enabled && reference_scroll_ > 0);
        button({verify.x + inset + 56, pager_y, 48, pager_height}, ">", "recognition-next", 0,
               enabled && reference_scroll_ < reference_max_scroll_);
        text(verify.x + inset + 116, pager_y + 21, std::to_string(state.captured_faces.size()) + " enrolled",
             muted, strip_width - 116, Font::Small);
    }
    const int enroll_y = verify.y + verify.h - 48;
    const int enroll_w = (strip_width - 16) / 2;
    button({verify.x + inset, enroll_y, enroll_w, 42}, albumLabel(), "browse:reference-photo",
           enrollment_button, enabled, Font::LargeBold);
    button({verify.x + inset + enroll_w + 16, enroll_y, enroll_w, 42}, chinese ? u8"相机录入" : "Use Camera",
           "recognition-capture", enrollment_button, enabled, Font::LargeBold);

    text(live.x + inset, live.y + 34, chinese ? u8"独立活体检测" : faceFlowTitle(false),
         ink, live.w - 2 * inset, Font::LargeBold);
    options(live, false, live_rows);
    button({live.x + inset, live.y + live_options, live.w - 2 * inset, 48},
           "Start liveness check", "recognition-liveness", 1, enabled, Font::Body);
    if (recognition_result_) {
        const auto& result = *recognition_result_;
        const int result_top = top;
        card({margin, result_top, width, result_height});
        const int text_right = fitted.w ? preview_right - fitted.w - result_gap : card_right - 18;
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
        const int actions_y = result_top + result_content_height;
        scene_.box({margin + 16, actions_y, width - 32, 1}, border);
        button({margin + 16, actions_y + 9, 92, 38}, "Done", "recognition-result-dismiss", 0, enabled);
        if (canRetryRecognition(state)) {
            button({card_right - 156, actions_y + 9, 140, 38},
                   result.outcome == DemoFlowOutcome::Passed ? "Check again" : "Try again", "recognition-result-retry", 1, enabled);
        }
    }
    scene_.clip=old_clip;
    if (recognition_max_scroll_) {
        const int thumb = std::clamp(viewport.h * viewport.h / total, std::min(18, viewport.h), viewport.h);
        const int offset = (viewport.h - thumb) * recognition_scroll_ / recognition_max_scroll_;
        scene_.box({card_right + 5, viewport.y, 3, viewport.h}, border, 2);
        scene_.box({card_right + 5, viewport.y + offset, 3, thumb}, 0x789b99, 2);
    }
    if (!notice_.empty()) text(margin + 12, bounds.h - 18, notice_, danger, width - 24, hint_font);
}

void DemoUi::home(const ViewState& s, Rect b) {
    const bool embedded = embeddedDisplay();
    const int entries = homePageCount(embedded);
    const HomeLayout layout(b.w, b.h, entries, embedded);
    const int left = layout.viewport.x, right = left + layout.viewport.w;
    const bool startup_failed = !s.ready && s.failed;
    const bool enabled = s.canOpenFeature();
    scene_.box(b, home_colors::canvas);
    scene_.box({0, 0, b.w, 96}, home_colors::panel);
    scene_.box({0, 96, b.w, 1}, home_colors::border);
    scene_.box({left, 23, 40, 40}, home_colors::icon_surface, 12);
    scanCorners(scene_, left + 20, 43, home_colors::mint);
    scene_.dot(left + 20, 43, 5, home_colors::mint);
    const int title_width = right - left - 148;
    const Font brand_font = measure_("HelloFace SDK", Font::Title) <= title_width ? Font::Title : Font::LargeBold;
    text(left + 53, 41, "HelloFace SDK", home_colors::text, title_width, brand_font);
    button({right - 82, 23, 82, 34}, "About", "website-about", 5);
    if (!enabled) {
        const char* status = startup_failed ? "SDK unavailable" : s.ready ? "Preparing page..." : "Starting SDK...";
        const int status_x = left + (startup_failed ? 12 : 68);
        const int status_y = startup_failed ? 82 : 67;
        const int status_right = right - (startup_failed ? 164 : 0);
        scene_.dot(status_x - 9, status_y - 4, 6, startup_failed ? 0xffb291 : home_colors::mint);
        text(status_x, status_y, status, home_colors::secondary, status_right - status_x, Font::Small);
    } else {
        text(left + 53, 65, "Offline | Private | Fast", home_colors::secondary, right - left - 53, Font::Small);
    }
    if (startup_failed) {
        button({right - 74, 61, 74, 30}, "Retry", "error-retry", 5);
        button({right - 156, 61, 74, 30}, "Details", "error-details", 5);
    }

    home_max_scroll_ = layout.maxScroll();
    home_scroll_ = std::clamp(home_scroll_, 0, home_max_scroll_);
    for (int i = 0; i < entries && home_max_scroll_ > 0; ++i) {
        if (keyboard_focus_ == std::string("page:") + homePageAt(i, embedded).route) {
            home_scroll_ = layout.reveal(i, home_scroll_);
            break;
        }
    }
    const auto old_clip = scene_.clip;
    scene_.clip = layout.viewport;
    for (int i = 0; i < entries; ++i) {
        const auto& feature = homePageAt(i, embedded);
        const Rect r = layout.card(i, home_scroll_);
        const Rect visible = r.intersect(scene_.clip);
        if (!visible.w || !visible.h) continue;
        const std::string action = std::string("page:") + feature.route;
        const bool focused = enabled && keyboard_focus_ == action;
        const bool hovered = enabled && visible.contains(pointer_x_, pointer_y_);
        const int outline = focused ? 2 : 1;
        const auto fill = hovered || focused ? home_colors::hover : enabled ? home_colors::surface : home_colors::panel;
        const auto edge = focused ? home_colors::mint : hovered ? home_colors::hover_border : home_colors::border;
        scene_.box(r, edge, 16);
        scene_.box({r.x + outline, r.y + outline, r.w - 2 * outline, r.h - 2 * outline}, fill, 16 - outline);
        controls_.push_back({visible, action, "", enabled, 0, feature.title});

        const bool stacked = layout.columns == 3 && r.h >= 156;
        const int inset = embedded ? 14 : 20;
        const int icon_x = r.x + inset + 20, icon_y = stacked ? r.y + 41 : r.y + r.h / 2;
        const int arrow_x = r.x + r.w - 30, arrow_y = icon_y;
        const auto icon_color = enabled ? home_colors::mint : home_colors::inactive;
        scene_.box({icon_x - 20, icon_y - 20, 40, 40}, home_colors::icon_surface, 10);
        homeFeatureIcon(scene_, feature.route, icon_x, icon_y, icon_color);
        scene_.dot(arrow_x, arrow_y, 26, home_colors::arrow_surface);
        const auto arrow = hovered || focused ? home_colors::mint : home_colors::secondary;
        scene_.line(arrow_x - 5, arrow_y, arrow_x + 4, arrow_y, arrow, 2);
        scene_.line(arrow_x, arrow_y - 4, arrow_x + 4, arrow_y, arrow, 2);
        scene_.line(arrow_x + 4, arrow_y, arrow_x, arrow_y + 4, arrow, 2);

        const int text_x = stacked ? r.x + inset : icon_x + 32;
        const int text_width = (stacked ? r.x + r.w - inset : arrow_x - 21) - text_x;
        const char* description = feature.description_zh && chineseLabels() ? feature.description_zh : feature.description;
        const auto lines = wrappedLines(description, text_width, stacked ? 3 : (r.h - 28) / 16, Font::Small);
        const int line_step = lines.size() > 2 ? 16 : 19;
        const int title_y = stacked ? r.y + 85 : icon_y - std::max(8, int(lines.size()) * line_step / 2 - 4);
        const auto title_font = measure_(feature.title, Font::LargeBold) <= text_width ? Font::LargeBold : Font::Body;
        text(text_x, title_y, feature.title, enabled ? home_colors::text : home_colors::inactive, text_width, title_font);
        int line_y = title_y + (stacked ? 25 : 20);
        for (const auto& line : lines) {
            text(text_x, line_y, line, home_colors::secondary, text_width, Font::Small);
            line_y += line_step;
        }
    }
    scene_.clip = old_clip;
    if (home_max_scroll_ > 0) {
        const int height = layout.viewport.h;
        const int thumb = std::min(height, std::max(18, height * height / (height + home_max_scroll_)));
        const int offset = (height - thumb) * home_scroll_ / home_max_scroll_;
        scene_.box({right + 7, layout.viewport.y, 3, height}, home_colors::panel, 2);
        scene_.box({right + 7, layout.viewport.y + offset, 3, thumb}, home_colors::hover_border, 2);
    }
    supportFooter(s, true);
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
        scene_.box({0, bottom - 66, width, 66}, home_colors::panel);
        scene_.box({0, bottom - 66, width, 1}, home_colors::border);
        const std::string version = sdkLabel(state.runtime);
        const bool compact = width < 440;
        const int exit_width = compact ? 76 : 114;
        const int exit_x = width - exit_width - (compact ? 16 : 28);
        const int gap = compact ? 8 : 12;
        const int version_width = std::min(std::max(40, exit_x - 144), measure_(version, Font::Small) + 24);
        button({16, bottom - 54, version_width, 34}, version, "website-version", 5, true, Font::Small);
        const int email_x = 16 + version_width + gap;
        const int email_width = exit_x - email_x - (compact ? 8 : 16);
        const Font email_font = measure_(supportEmail, Font::Small) <= email_width ? Font::Small : Font::Tiny;
        text(email_x, bottom - 32, supportEmail, link_color, email_width, email_font, true);
        button({exit_x, bottom - 54, exit_width, 34}, "Exit Demo", "quit", 5);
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
                        state.ready && cameraPage(page_) && state.initialization_status == HIFACE_STATUS_OK,
                        access_error_mapper_);
}
void DemoUi::startupFailure(const ViewState& state) {
    // The same compact view serves startup and runtime errors; support metadata
    // stays outside the card so even a short portrait screen keeps every link.
    //
    // 启动及运行错误共用紧凑页面；支持信息独立排布，短屏竖屏也不截断邮箱/链接。
    scene_.box({0, 0, scene_.width, scene_.height}, background);
    const int header = navigationHeader(state.ready ? "Error details" : state.runtime.app, true, false, {}, "error-back");
    const auto error = errorPresentation(state);
    const int w = std::min(scene_.width - 56, 660), x = (scene_.width - w) / 2;
    const int h = std::min(370, scene_.height - 210), y = std::max(header + 18, (scene_.height - 110 - h) / 2);
    card({x, y, w, h});
    wrap(x + 24, y + 40, error.summary, danger, w - 48, 2, Font::Large);
    if (!access_error_mapper_ || !access_error_mapper_(error.sdk_status)) {
        text(x + 24, y + 102, error.code, danger, w - 48);
    }
    wrap(x + 24, y + 144, error.advice, ink, w - 48, 2);
    if (error.clock) {
        text(x + 24, y + 208, deviceTime(), muted, w - 48, Font::Small);
        text(x + 24, y + 232, state.device_time_utc.empty() ? deviceTime(true) : state.device_time_utc, muted, w - 48, Font::Small);
    }
    const int gap = 10, bw = (w - 48 - gap) / 2, by = y + h - 58;
    button({x + 24, by, bw, 38}, "Retry", "error-retry", 1);
    button({x + 24 + bw + gap, by, bw, 38}, "Copy diagnostics", "error-copy", 0);
    supportFooter(state, false);
}
bool DemoUi::canNavigate(const ViewState& state) const {
    return state.ready && !settings_pending_ && !metadata_pending_ && !enrollment_saving_ &&
        (!state.busy || state.can_cancel || state.importing || state.photo_search_busy ||
         state.comparison_first_processing || state.comparison_second_processing);
}

void DemoUi::navigationButton(Rect bounds, const char* label, const char* action, bool enabled, bool back_arrow) {
    const Rect target = bounds.intersect(scene_.clip);
    if (!target.w || !target.h) return;
    const bool hovered = enabled && target.contains(pointer_x_, pointer_y_);
    const bool focused = enabled && keyboard_focus_ == action;
    const bool pressed = hovered && navigation_press_ == action;
    const int outline = focused ? 2 : 1;
    const auto edge = focused ? home_colors::mint : hovered ? home_colors::hover_border : home_colors::border;
    const auto fill = pressed ? home_colors::canvas : hovered || focused ? home_colors::hover :
                      enabled ? home_colors::surface : home_colors::panel;
    const auto color = enabled ? home_colors::text : home_colors::inactive;
    scene_.box(bounds, edge, 12);
    scene_.box({bounds.x + outline, bounds.y + outline, bounds.w - 2 * outline, bounds.h - 2 * outline},
               fill, 12 - outline);
    const int center_y = bounds.y + bounds.h / 2;
    if (back_arrow) {
        const int x = bounds.x + 15;
        const auto arrow = enabled ? home_colors::mint : home_colors::inactive;
        scene_.line(x, center_y, x + 12, center_y, arrow, 2);
        scene_.line(x, center_y, x + 5, center_y - 5, arrow, 2);
        scene_.line(x, center_y, x + 5, center_y + 5, arrow, 2);
        if (bounds.w > 44) text(bounds.x + 36, center_y + 5, label, color, bounds.w - 44, Font::Caption);
    } else {
        text(bounds.x + 8, center_y + 5, label, color, bounds.w - 16, Font::Body, true);
    }
    controls_.push_back({target, action, "", enabled, 0, label});
}

int DemoUi::navigationHeader(const std::string& title, bool enabled, bool show_home,
                             std::initializer_list<HeaderAction> actions, const char* back_action) {
    const int width = scene_.width;
    constexpr int inset = 16, gap = 8, top = 12, button_height = 44, home_width = 66;
    const int back_width = page_ == "detection" ? 44 : 84;
    const int right = width - inset;
    const int leading_right = inset + back_width + (show_home ? gap + home_width : 0);
    const int gaps = actions.size() > 0 ? (static_cast<int>(actions.size()) - 1) * gap : 0;
    int action_width = gaps;
    for (const auto& action : actions) action_width += action.width;
    const bool split_actions = actions.size() > 0 && right - action_width < leading_right + gap;
    const int title_right = actions.size() == 0 || split_actions ? right : right - action_width - 14;
    const int inline_x = leading_right + 16;
    const bool simple_header = homePage(page_, embeddedDisplay()) || page_ == "gallery";
    const bool show_title = !title.empty() && (std::string_view(back_action) == "error-back" || !simple_header);
    const bool split_title = show_title && measure_(title, Font::LargeBold) > title_right - inline_x;
    const int header_height = split_title ? 92 : 60;
    const int actions_y = split_actions ? header_height : top;
    const int height = split_actions ? actions_y + button_height + gap : header_height;

    if (!title.empty()) {
        scene_.box({0, 0, width, height}, home_colors::panel);
        scene_.box({0, height - 1, width, 1}, home_colors::border);
    }
    if (show_title) {
        const int title_x = split_title ? inset : inline_x;
        const int title_width = (split_title ? right : title_right) - title_x;
        const Font font = measure_(title, Font::LargeBold) <= title_width ? Font::LargeBold : Font::Body;
        text(title_x, split_title ? 78 : 39, title, home_colors::text, title_width, font);
    }
    navigationButton({inset, top, back_width, button_height}, "Back", back_action, enabled, true);
    if (show_home) navigationButton({inset + back_width + gap, top, home_width, button_height}, "Home", "go-home", enabled);
    if (actions.size() > 0) {
        const int group_width = split_actions ? std::min(right - inset, action_width) : action_width;
        int x = right - group_width, used = 0;
        const int total = action_width - gaps, available = group_width - gaps;
        for (const auto& action : actions) {
            const int w = (used + action.width) * available / total - used * available / total;
            navigationButton({x, actions_y, w, button_height}, action.label, action.id, action.enabled);
            x += w + gap;
            used += action.width;
        }
    }
    return height;
}

int DemoUi::pageHeader(const ViewState& state, const std::string& title) {
    const int width = scene_.width;
    const bool desktop = !embeddedDisplay();
    const bool navigate = canNavigate(state);
    if (page_ == "gallery") {
        const HeaderAction details{"Details", "error-details", 82, true};
        const HeaderAction add{"Add face", "page:enrollment", 90, content_enabled_ && !library_menu_};
        const HeaderAction tools{library_menu_ ? "Close" : (chineseLabels() ? u8"导入" : "Import"), "library-menu", 96, content_enabled_};
        if (state.failed) return navigationHeader(title, navigate, false, {details, add, tools});
        return navigationHeader(title, navigate, false, {add, tools});
    }
    const int header = navigationHeader(title, navigate, desktop);
    if (const auto* feature = demoPage(page_)) text(24, header + 20, feature->description, muted, width - 48, Font::Small);
    return header;
}
int DemoUi::cameraFeatureHeader(const ViewState& state) {
    const bool navigate = canNavigate(state) && !state.pending_enrollment;
    const HeaderAction menu{camera_menu_ ? "Close menu" : "Menu", "camera-menu", 96, state.ready && !state.importing};
    const auto* title = demoPage(page_)->title;
    return page_ == "detection" ? navigationHeader(title, navigate, false, {{"Settings", "feature-settings", 90, content_enabled_ && !camera_menu_}, menu})
                                : navigationHeader(title, navigate, false, {menu});
}
void DemoUi::cameraOptions(const ViewState& state, int top, bool show_photo) {
    const int width = std::min(scene_.width - 32, 496);
    const Rect menu{scene_.width - width - 16, top + 8, width, show_photo || state.failed ? 186 : 146};
    card(menu);
    constexpr int inset = 14, gap = 8;
    const int x = menu.x + inset, w = width - 2 * inset, half = (w - gap) / 2;
    const bool change_device = content_enabled_ && state.fixed_camera_device.empty();
    field({x, menu.y + 12, w, 56}, "device", "Camera device", state.device, change_device);
    button({x, menu.y + 72, half, 36}, "Connect", "connect", 1, content_enabled_);
    button({x + half + gap, menu.y + 72, w - half - gap, 36}, "Switch camera", "next", 0, change_device);
    text(x, menu.y + 129, state.camera, muted, w, Font::Small);
    const int actions_y = menu.y + 136;
    if (show_photo || state.failed)
        button({x, actions_y, show_photo ? half : w, 36}, state.failed ? "Error details" : "Stop",
               state.failed ? "error-details" : "mode:X", 0, state.failed || (content_enabled_ && state.mode != 'D'));
    if (show_photo)
        button({x + half + gap, actions_y, w - half - gap, 36}, page_ == "capture" ? albumLabel() : "Choose photo",
               "browse:feature-photo", 0, content_enabled_);
}
void DemoUi::cameraSearch(const ViewState& s, Rect b) {
    const bool embedded = embeddedDisplay();
    const bool reconnect = !s.connected || s.camera_stalled;
    const auto draw_header = [&] {
        return navigationHeader(embedded ? "" : demoPage(page_)->title, canNavigate(s), false, {
            {"Settings", "feature-settings", 90, content_enabled_ && !camera_menu_},
            {camera_menu_ ? "Close menu" : "Menu", "camera-menu", 96, s.ready && !s.importing}});
    };
    int header = embedded ? 0 : draw_header();
    const bool side_by_side = !embedded && b.w >= 780 && b.h - header >= 350;
    constexpr int columns = 3, gap = 6;
    const int footer = b.h - search_bottom_padding - search_button_height;
    const int content_bottom = footer - search_control_gap;
    const int top = embedded ? 0 : header + 12, inset = embedded ? 0 : 16;
    const int panel_width = std::clamp(b.w / 3, 300, 380);
    const Rect panel = side_by_side ? Rect{b.w - inset - panel_width, top, panel_width, content_bottom - top}
        : Rect{inset, content_bottom - search_result_height, b.w - 2 * inset, search_result_height};
    const Rect preview{inset, top, side_by_side ? panel.x - 12 - inset : b.w - 2 * inset,
        std::max(0, (side_by_side ? content_bottom : panel.y) - top)};

    scene_.box({0, header, b.w, b.h - header}, home_colors::canvas);
    scene_.box(preview, 0x0e1522);
    if (s.frame && s.connected && !s.camera_stalled) {
        static const std::vector<Box> no_boxes;
        picture(preview, nullptr, s.frame.get(), s.settings.mirror, s.busy || s.failed ? no_boxes : s.liveBoxes(), embedded);
    } else {
        searchPlaceholder(preview, s.busy ? "Opening camera..." : reconnect ? "Camera unavailable" : "Waiting for preview");
    }
    if (embedded) header = draw_header();
    searchResults(s, panel);
    if (side_by_side) {
        const int x = panel.x + 18, w = panel.w - 36;
        scene_.box({x, panel.y + 87, w, 1}, home_colors::border);
        text(x, panel.y + 116, std::to_string(s.count) + " enrolled", home_colors::secondary, w);
        if (s.frame && !reconnect && !s.busy) {
            text(x, panel.y + 146, "Preview  " + number(s.fps) + " FPS", home_colors::secondary, w, Font::Small);
            text(x, panel.y + 168, "Analysis  " + number(s.analysis_fps) + " FPS / " + number(s.milliseconds) + " ms",
                 home_colors::secondary, w, Font::Small);
        }
        if (s.failed && !camera_menu_) button({x, panel.y + panel.h - 54, w, 38}, "Error details", "error-details");
    }

    if (!camera_menu_) {
        const int usable_width = b.w - 24 - (columns - 1) * gap;
        const auto action = [&](int col, const char* label, const char* id, int style = 0) {
            const int left = col * usable_width / columns;
            const Rect bounds{12 + left + col * gap, footer,
                (col + 1) * usable_width / columns - left, search_button_height};
            const int text_width = bounds.w - 18;
            const Font font = measure_(label, Font::Caption) <= text_width ? Font::Caption :
                              measure_(label, Font::Body) <= text_width ? Font::Body : Font::Small;
            button(bounds, label, id, style, content_enabled_, font);
        };
        action(0, "Enroll", "page:enrollment");
        action(1, "Face library", "page:gallery");
        action(2, s.settings.mirror ? "Mirror on" : "Mirror off", "mirror", s.settings.mirror ? 2 : 0);
        return;
    }

    cameraOptions(s, header, false);
}

void DemoUi::cameraGuide(const ViewState& s, Rect preview, Rect guide, uint32_t color) {
    const auto previous = scene_.clip;
    scene_.clip = previous.intersect(preview);
    const int radius = guide.w / 2, cx = guide.x + radius, cy = guide.y + radius;
    const int top = std::max(preview.y, guide.y), bottom = std::min(preview.y + preview.h, guide.y + guide.h);
    const int right = preview.x + preview.w;
    scene_.box({preview.x, preview.y, preview.w, top - preview.y}, background);
    scene_.box({preview.x, bottom, preview.w, preview.y + preview.h - bottom}, background);
    for (int y = top; y < bottom; y += 2) {
        const double dy = y + 1 - cy;
        const int extent = int(std::sqrt(std::max(0.0, double(radius) * radius - dy * dy)));
        scene_.box({preview.x, y, std::max(0, cx - extent - preview.x), 2}, background);
        scene_.box({cx + extent, y, std::max(0, right - cx - extent), 2}, background);
        scene_.box({cx - extent, y, 2, 2}, color);
        scene_.box({cx + extent - 2, y, 2, 2}, color);
    }
    scene_.clip = previous;
    if (camera_menu_) return;

    // Keep all live guidance centered above the opening. The reference ID belongs to the result.
    const bool waiting = s.busy || !s.frame || !s.connected || s.camera_stalled;
    const std::string prompt = s.failed ? errorPresentation(s).summary : s.busy ? "Preparing camera..." :
        !s.connected || s.camera_stalled ? "Reconnect the camera to resume" :
        !s.frame ? "Waiting for camera preview" : friendly(s.status);
    const int width = std::min(600, preview.w - 24);
    const int baseline = guide.y - 20;
    const auto prompt_color = s.failed ? danger : waiting ? muted : accent;
    if (measure_(prompt, Font::Title) <= width)
        text(cx - width / 2, baseline, prompt, prompt_color, width, Font::Title, true);
    else {
        // Wrap upward from the last baseline and keep the header clear on short displays.
        const int lines = guide.y - std::max(preview.y, 92) >= 104 ? 3 : 2;
        wrap(cx - width / 2, baseline, prompt, prompt_color, width, lines, Font::Title, true);
    }
}
// Desktop and embedded layouts share the live shutter and keep the latest photo in memory.
//
// 桌面和板端共用实时检测页面。拍照只更新左下角的缩略图，离页时释放照片。
void DemoUi::detectionCamera(const ViewState& s, Rect b) {
    scene_.box(b, dark);
    const int header = cameraFeatureHeader(s);
    const bool live = s.frame && s.connected && !s.camera_stalled && !s.image_first;
    const bool ready = content_enabled_ && !camera_menu_;
    const bool desktop = !embeddedDisplay();
    const auto& faces = s.image_first ? s.boxes : s.liveBoxes();
    if (!camera_menu_) {
        const int width = (b.w - 48) / 3;
        button({16, header + 6, width, 38}, s.image_first ? "Use camera" : live ? "Restart" : "Reconnect",
               "restart-camera", 1, ready, Font::Caption);
        if (s.failed || desktop)
            button({24 + width, header + 6, width, 38}, s.failed ? "Error details" : "Choose photo",
                   s.failed ? "error-details" : "browse:feature-photo", 0, ready, Font::Caption);
        else text(24 + width, header + 30, std::to_string(faces.size()) + " / " + number(s.milliseconds) + " ms",
                  secondary_on_dark, width, Font::Small, true);
        button({32 + width * 2, header + 6, width, 38}, s.settings.mirror ? "Mirror on" : "Mirror off",
               "mirror", 4, ready && !s.image_first, Font::Caption);
    }

    const int bottom = b.h - 92;
    const int y = header + 50;
    const Rect preview{0, y, b.w, std::max(1, bottom - y)};
    if (s.changing_page) empty(preview, "Opening camera...", "");
    else if (s.image_first) picture(preview, s.image_first.get(), nullptr, false, faces);
    else if (live) picture(preview, nullptr, s.frame.get(), s.settings.mirror, faces);
    else empty(preview, "Camera unavailable", "Use the camera menu to connect or choose a photo");

    if (s.detection_photo) picture({20, bottom + 18, 56, 56}, s.detection_photo.get(), nullptr, false, {}, true);
    // The primary face comes first. Pitch, yaw and roll must each be strictly between -20° and 20°.
    //
    // 多人时只看第一张脸（主脸）。俯仰、偏航、翻滚角的绝对值都小于 20° 才启用快门。
    const bool enabled = ready && live && !s.failed && !faces.empty() && faces.front().frontal;
    const uint32_t color = enabled ? text_on_dark : 0x687281;
    const int cx = b.w / 2, cy = bottom + 46;
    scene_.dot(cx, cy, 68, color);
    scene_.dot(cx, cy, 62, dark);
    scene_.dot(cx, cy, 54, color);
    if (desktop && b.w >= 540 && !s.failed && !s.busy && (live || s.image_first))
        text(cx + 52, cy + 5, "Faces: " + std::to_string(faces.size()) + "    " + number(s.milliseconds) + " ms",
             secondary_on_dark, cx - 64, Font::Small, true);
    if (camera_menu_) cameraOptions(s, header, true);
    else controls_.push_back({{cx-34, cy-34, 68, 68}, "detection-photo", "", enabled, 0, "Take photo"});
}

void DemoUi::camera(const ViewState& s, Rect b) {
    if (page_ == "detection") { detectionCamera(s, b); return; }
    if (page_ == "camera") { cameraSearch(s, b); return; }
    if (faceFlowCamera(page_)) { faceFlowCameraPage(s, b); return; }
    if (!embeddedDisplay()) { desktopCamera(s, b); return; }
    scene_.box(b, dark);
    const int cx = b.w / 2;
    const int radius = std::max(40, std::min(b.w * 40 / 100, (b.h - 240) / 2));
    // Leave room for a two-row header and two lines of guidance on compact screens.
    const int cy = std::max(b.h * 45 / 100, 164 + radius);
    const Rect guide{cx - radius, cy - radius, 2 * radius, 2 * radius};
    if (!s.busy && s.image_first) picture(b, s.image_first.get(), nullptr, false, s.boxes);
    else if (s.frame && s.connected && !s.camera_stalled)
        picture(b, nullptr, s.frame.get(), s.settings.mirror, {}, false, guide);
    cameraGuide(s, b, guide, border);
    const int header = cameraFeatureHeader(s);
    if (camera_menu_) { cameraOptions(s, header, true); return; }

    const int retry_width = std::min(236, b.w - 32);
    const Rect retry{(b.w - retry_width) / 2, b.h - 64, retry_width, 46};
    if (!s.pending_enrollment) faceFlowRetry(s, retry);
}
void DemoUi::faceFlowCameraPage(const ViewState& s, Rect b) {
    scene_.box(b, background);
    const int radius = std::max(40, std::min({b.w * 40 / 100, (b.h - 240) / 2, 260}));
    const int center_y = std::max(b.h * 45 / 100, 144 + radius);
    const Rect guide{(b.w - 2 * radius) / 2, center_y - radius, 2 * radius, 2 * radius};
    const Rect preview = embeddedDisplay() ? b : Rect{0, 0, b.w, b.h - 88};
    if (s.frame && s.connected && !s.camera_stalled)
        picture(preview, nullptr, s.frame.get(), s.settings.mirror, {}, false, guide);
    else scene_.box(guide, dark);
    cameraGuide(s, preview, guide, accent);

    if (s.failed) navigationHeader("", canNavigate(s), false, {{"Details", "error-details", 82, true}});
    else navigationHeader("", canNavigate(s), false);
    const int retry = std::min(236, b.w - 32);
    faceFlowRetry(s, {(b.w - retry) / 2, b.h - 64, retry, 46});
}
void DemoUi::faceFlowRetry(const ViewState& s, Rect bounds) {
    const bool reconnect = !s.connected || s.camera_stalled;
    if (s.busy || s.flow_result_pending || (!reconnect && s.mode != 'D')) return;
    const bool reference_ready = page_ != "verification" || (!s.reference.empty() &&
        (verification_face_id_.empty() || verification_face_id_ == s.reference));
    button(bounds, reconnect ? "Reconnect camera" : "Try again", reconnect ? "restart-camera" : "start-task",
           1, content_enabled_ && reference_ready);
}
// Reuse the existing workflow/confirmation state; only rearrange the desktop controls.
//
// 继续复用原工作流和确认状态，仅为横屏桌面重新排布控件。
void DemoUi::desktopCamera(const ViewState& s, Rect b) {
    scene_.box(b,background);
    const bool guided = page_ == "capture" || page_ == "enrollment";
    const int header = cameraFeatureHeader(s);
    const int top = header + 4;
    const int panel_width = std::clamp(b.w / 3, 144, 296);
    const Rect side{b.w - panel_width - 16, top, panel_width, b.h - top - 74};
    const Rect stage{16, top, side.x - 32, side.h};
    const bool live = s.frame && s.connected && !s.camera_stalled;
    const bool photo = !s.busy && s.image_first;
    const bool portrait = s.settings.camera_rotation % 180 != 0;
    const int frame_width = photo ? s.image_first->width : live ? s.frame->width : portrait ? 3 : 4;
    const int frame_height = photo ? s.image_first->height : live ? s.frame->height : portrait ? 4 : 3;
    const bool show_guide = guided && !s.image_first;
    const int prompt_height = show_guide ? 48 : 0;
    const Rect preview = fitImage({stage.x + 10, stage.y + 10 + prompt_height,
                                   stage.w - 20, stage.h - 20 - prompt_height}, frame_width, frame_height).bounds;
    const int radius = std::max(32, std::min(preview.w, preview.h) / 2 - 24);
    const int cx = preview.x + preview.w / 2, cy = preview.y + preview.h / 2;
    const Rect guide = show_guide ? Rect{cx - radius, cy - radius, 2 * radius, 2 * radius} : Rect{};
    if (!show_guide) card(stage);
    card(side);
    scene_.box(preview,dark,8);
    if (photo) picture(preview, s.image_first.get(), nullptr, false, s.boxes);
    else if (live) picture(preview, nullptr, s.frame.get(), s.settings.mirror, {}, false, guide);
    else if (!show_guide) empty(preview, "Camera unavailable", "Open Menu");
    if (show_guide) cameraGuide(s, stage, guide, border);
    const int x=side.x+16,w=side.w-32;
    const auto panel_y=[&](int offset){return side.y+int(offset*std::min(1.0,side.h/462.0));};
    text(x, panel_y(30), photo ? "Photo result" : "Status", ink, w, Font::Large);
    if (!show_guide)
        wrap(x, panel_y(63), s.failed ? errorPresentation(s).summary : friendly(s.status), s.failed ? danger : accent, w, 3, Font::Body);
    else if (live)
        text(x, panel_y(63), "Preview: " + number(s.fps) + " FPS", muted, w, Font::Small);
    if (!s.busy && !s.failed && (live || photo)) {
        text(x, panel_y(show_guide ? 89 : 152), "Analysis: " + number(s.milliseconds) + " ms", muted, w, Font::Small);
    }
    if (camera_menu_) { cameraOptions(s, header, true); return; }
    if (s.failed) button({x, side.y + side.h - 46, w, 32}, "Error details", "error-details", 0);
    const int y=b.h-58;
    const bool restart=bool(s.image_first) || !s.connected || s.camera_stalled || s.mode!='D';
    const auto* label = photo ? "Use camera" : !s.connected || s.camera_stalled ? "Reconnect" : restart ? "Restart" : "Try again";
    const int columns = guided ? 4 : 3, action_width = (b.w - 32 - (columns - 1) * 8) / columns;
    const auto action = [&](int column, const char* text, const char* id, int style, bool enabled) {
        button({16 + column * (action_width + 8), y, action_width, 42}, text, id, style, enabled,
               action_width < 108 ? Font::Small : Font::Body);
    };
    action(0, label, restart ? "restart-camera" : "start-task", 1, content_enabled_ && !s.pending_enrollment && !s.flow_result_pending);
    action(1, action_width < 108 ? "Photo" : page_ == "capture" ? albumLabel() : "Choose photo", "browse:feature-photo", 0, s.ready && !s.importing);
    if (guided) action(2, "Stop", "mode:X", 0, content_enabled_ && s.mode != 'D');
    action(columns - 1, s.settings.mirror ? "Mirror on" : "Mirror off", "mirror", s.settings.mirror ? 2 : 0, content_enabled_ && !s.image_first);
}
void DemoUi::photos(const ViewState& s, Rect b) {
    scene_.box(b, background);
    const int header = s.failed
        ? navigationHeader(demoPage("images")->title, canNavigate(s), false, {{"Details", "error-details", 82, true}})
        : navigationHeader(demoPage("images")->title, canNavigate(s), false);
    const bool processing = comparisonProcessing(s);
    const bool picker_enabled = s.ready && !s.importing && (!s.busy || processing);
    const bool show_result = notice_.empty() && comparisonResultAvailable(s);
    const int width = std::min(b.w - 32, 980), left = (b.w - width) / 2, right = left + width;
    const bool compact = width < 510;
    constexpr int gap = 14, inset = 12;
    const int slot_width = (width - gap) / 2;
    const int footer_y = b.h - (compact ? 108 : 82);
    const int content_top = header + 22;
    text(left, header + 18, chineseLabels() ? u8"建议默认阈值为 0.8" : "The recommended default threshold is 0.8.",
         0x000000, width, Font::Caption);
    const int side = std::max(1, std::min(slot_width - 2 * inset, footer_y - content_top - 112));
    const int card_height = 94 + side;
    const int top = content_top + 12 + std::clamp((footer_y - content_top - 24 - card_height) / 4, 0, 24);
    for (int slot = 0; slot < 2; ++slot) {
        const bool waiting = slot ? s.comparison_second_processing : s.comparison_first_processing;
        const bool ready = slot ? s.comparison_second_ready : s.comparison_first_ready;
        const auto& error = slot ? s.comparison_second_error : s.comparison_first_error;
        const auto* image = slot ? s.image_second.get() : s.image_first.get();
        const char* label = slot ? "Photo 2" : "Photo 1";
        const char* action = slot ? "browse:photo-b" : "browse:photo-a";
        const int x = left + slot * (slot_width + gap);
        const Rect preview{x + (slot_width - side) / 2, top + 40, side, side};
        const bool highlighted = picker_enabled && (preview.contains(pointer_x_, pointer_y_) || keyboard_focus_ == action);
        const bool invalid = !waiting && !error.empty();
        card({x, top, slot_width, card_height});
        text(x + inset, top + 27, label, ink, slot_width - 2 * inset, Font::Caption);
        scene_.box(preview, invalid ? danger : highlighted ? accent : border, 8);
        const Rect inner{preview.x + 2, preview.y + 2, preview.w - 4, preview.h - 4};
        if (image) picture(inner, image, nullptr, false, {});
        else {
            scene_.box(inner, highlighted ? tint : 0xf0f5f4, 6);
            const int cx = preview.x + side / 2, cy = preview.y + side / 2;
            if (side >= 86) {
                scene_.box({cx - 18, cy - 30, 36, 36}, tint, 10);
                homeFeatureIcon(scene_, "images", cx, cy - 12, accent);
            }
            text(preview.x + 6, cy + (side >= 86 ? 25 : 5), "Choose photo", accent, side - 12, Font::Small, true);
        }
        if (waiting || invalid || ready) {
            const std::string hint = waiting ? "Preparing photo..." : invalid ? friendly(error) : "Ready. Select photo to change.";
            wrap(x + inset, preview.y + side + 20, hint, invalid ? danger : muted, slot_width - 2 * inset, 2, Font::Small);
        }
        controls_.push_back({preview, action, "", picker_enabled, 0, label});
    }

    scene_.box({0, footer_y, b.w, b.h - footer_y}, surface);
    scene_.box({0, footer_y, b.w, 1}, border);
    const int action_y = footer_y + (compact ? 54 : 19);
    const int action_width = compact ? (width - 10) / 2 : 148;
    const int compare_x = right - action_width;
    if (show_result) {
        text(left, footer_y + (compact ? 32 : 23), "Similarity", muted, 116, Font::Small);
        text(compact ? left + 88 : left, footer_y + (compact ? 32 : 55),
             number(*s.comparison_similarity * 100, 2) + "%", accent, compact ? width - 88 : compare_x - left - 130, Font::LargeBold);
        button({compare_x - action_width - 10, action_y, action_width, 42}, copied_ ? "Copied" : "Copy result",
               "copy-result", 0, !s.busy);
    } else {
        const bool invalid = !processing && (!s.comparison_first_error.empty() || !s.comparison_second_error.empty());
        const std::string status = !notice_.empty() ? friendly(notice_) : processing ? "Preparing photos..." : s.failed ? errorPresentation(s).summary :
            invalid ? "Choose another photo for the highlighted slot." : s.busy ? "Comparing photos..." :
            comparisonReady(s) ? "Both photos are ready." : "Choose two photos with one clear face each.";
        wrap(left, footer_y + (compact ? 24 : 43), status, s.failed || invalid || !notice_.empty() ? danger : muted,
             compact ? width : compare_x - left - 16, 2, Font::Body);
    }
    button({compact && !show_result ? left : compare_x, action_y, compact && !show_result ? width : action_width, 42},
           "Compare", "image:compare", 1, content_enabled_ && comparisonReady(s));
}
void DemoUi::imageSearch(const ViewState& s, Rect b) {
    // Returning from the face library reuses the report and its current selection.
    if (image_search_generation_ != s.photo_search_generation) {
        image_search_generation_ = s.photo_search_generation;
        selected_image_face_ = 0;
        copied_ = false;
    }
    scene_.box(b, background);
    const HeaderAction library{"Face library", "page:gallery", 106, content_enabled_};
    const auto* title = demoPage("image-search")->title;
    const int header = s.failed
        ? navigationHeader(title, canNavigate(s), false, {{"Details", "error-details", 82, true}, library})
        : navigationHeader(title, canNavigate(s), false, {library});
    const int width = std::min(b.w - 32, 1160), x = (b.w - width) / 2;
    const bool busy = s.photo_search_busy;
    const bool picker_enabled = s.ready && !s.importing && (!s.busy || busy);
    const int count = s.photo_search ? int(s.photo_search->faces.size()) : 0;
    if (count) selected_image_face_ = std::clamp(selected_image_face_, 0, count - 1);
    const bool compact = width < 490;
    const Rect toolbar{x, header + 12, width, compact ? 132 : 88};
    constexpr int inset = 12, gap = 8, action_height = 36;
    const int inner_width = width - 2 * inset, action_count = busy ? 3 : 2;
    const int action_width = compact ? (inner_width - gap * (action_count - 1)) / action_count : 84;
    const int actions_span = action_count * action_width + (action_count - 1) * gap;
    const int actions_x = x + width - inset - actions_span;
    card(toolbar);
    field({x + inset, toolbar.y + 8, compact ? inner_width : inner_width - actions_span - gap, 56},
          "search-path", "Photo path", "", picker_enabled);
    const int actions_y = toolbar.y + (compact ? 72 : 28);
    button({actions_x, actions_y, action_width, action_height}, "Browse", "browse:search-path", 0, picker_enabled);
    button({actions_x + action_width + gap, actions_y, action_width, action_height}, "Search", "image-search", 1,
           picker_enabled && !trimText(values_["search-path"]).empty());
    if (busy)
        button({actions_x + 2 * (action_width + gap), actions_y, action_width, action_height}, "Cancel", "cancel-image-search", 0);
    const bool no_gallery = s.photo_search && s.photo_search->library_count == 0;
    const bool problem = s.failed || !notice_.empty();
    const std::string status = !notice_.empty() ? friendly(notice_) : s.failed ? errorPresentation(s).summary :
        busy ? "Searching photo..." : no_gallery ? "Face library is empty" :
        s.photo_search ? count ? std::to_string(count) + (count == 1 ? " face, " : " faces, ") + std::to_string(s.photo_search->matched) + " matched"
                               : "No faces found. Try a clear, upright photo."
                       : s.status == "Photo search cancelled." ? s.status : "Use a clear, upright photo.";
    text(x + inset, toolbar.y + toolbar.h - 9, status, problem ? danger : no_gallery ? 0x9b6b16 : muted, inner_width, Font::Small);

    const int top = toolbar.y + toolbar.h + 12;
    const int height = std::max(1, b.h - top - 14);
    const bool wide = width >= 750 || (width >= 540 && height < 280);
    const int result_width = std::min(306, width / 3);
    const int result_height = std::clamp(height - 102, 1, 188);
    const Rect photo_card{x, top, count && wide ? width - result_width - 12 : width,
                         count && !wide ? height - result_height - 12 : height};
    card(photo_card);
    const Rect preview{photo_card.x + inset, photo_card.y + 39, photo_card.w - 2 * inset, std::max(1, photo_card.h - 51)};
    text(photo_card.x + inset, photo_card.y + 25, "Photo preview", ink, photo_card.w - 132, Font::Body);
    if (count)
        button({photo_card.x + photo_card.w - 116, photo_card.y + 6, 104, 28}, copied_ ? "Copied" : "Copy result",
               "copy-result", copied_ ? 2 : 0, content_enabled_ && !busy, Font::Small);
    const bool preview_focused = picker_enabled && keyboard_focus_ == "image-photo";
    if (preview_focused)
        scene_.box({preview.x - 2, preview.y - 2, preview.w + 4, preview.h + 4}, accent, 9);
    if (s.search_photo) {
        std::vector<Box> boxes;
        for (int i = 0; i < count; ++i) {
            const auto& face = s.photo_search->faces[i];
            boxes.push_back({face.x, face.y, face.width, face.height, "#" + std::to_string(i + 1),
                             face.matched(), {}, i == selected_image_face_});
        }
        picture(preview, s.search_photo.get(), nullptr, false, boxes);
    } else {
        scene_.box(preview, picker_enabled && preview.contains(pointer_x_, pointer_y_) ? tint : 0xf0f5f4, 8);
        const int cx = preview.x + preview.w / 2, cy = preview.y + preview.h / 2;
        if (!busy) homeFeatureIcon(scene_, "image-search", cx, cy - 16, accent);
        text(preview.x + 8, cy + 16, busy ? "Searching..." : "Click here to choose a photo",
             accent, preview.w - 16, Font::Body, true);
    }
    controls_.push_back({preview, "image-photo", "", picker_enabled, 0, "Choose a photo"});
    if (!count) return;

    const Rect results{wide ? x + photo_card.w + 12 : x, wide ? top : top + photo_card.h + 12,
                       wide ? result_width : width, wide ? height : result_height};
    image_result_area_ = results;
    card(results);
    const auto tone = [](const ImageFaceMatch& face) -> uint32_t {
        if (face.matched()) return accent;
        if (face.search_status != HIFACE_STATUS_OK ||
            (face.capture_status != HIFACE_STATUS_OK && face.capture_status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL)) return danger;
        return 0x9b6b16;
    };
    const auto& selected = s.photo_search->faces[selected_image_face_];
    const auto state_label = selected.matched() ? "Matched" : tone(selected) == danger ? "Error" :
        selected.capture_status == HIFACE_STATUS_IMAGE_FACE_TOO_SMALL ? "Small face" : "No match";
    const int left = results.x + inset, available = results.w - 2 * inset;
    text(left, results.y + 22, "Face " + std::to_string(selected_image_face_ + 1) + " of " + std::to_string(count),
         ink, available - 88, Font::Body);
    text(left + available - 84, results.y + 22, state_label, tone(selected), 84, Font::Small, true);
    if (selected.matched()) {
        const auto& match = selected.matches.front();
        const auto score = number(match.similarity * 100, 2) + "%";
        const int score_width = measure_(score, Font::Body);
        text(left, results.y + 45, match.id, ink, available - score_width - gap, Font::Body);
        text(left + available - score_width, results.y + 45, score, accent, score_width, Font::Body);
        text(left, results.y + 64, "Group: " + (match.group.empty() ? "-" : match.group) +
             "   Tag: " + (match.tag.empty() ? "-" : match.tag), muted, available, Font::Small);
    } else text(left, results.y + 45, selected.label, ink, available, Font::Body);

    constexpr int tile_top = 76, pager_space = 40;
    const int tile_room = std::max(1, results.h - tile_top - pager_space);
    const int tile_height = std::min(wide ? 54 : 58, tile_room);
    const int page_size = image_face_page_size_ = wide ? std::max(1, (tile_room + gap) / (tile_height + gap))
                                                      : std::max(1, (available + gap) / 106);
    const int first = selected_image_face_ - selected_image_face_ % page_size;
    const int end = std::min(count, first + page_size);
    const int tile_width = wide ? available : (available - gap * (page_size - 1)) / page_size;
    for (int i = first; i < end; ++i) {
        const auto& face = s.photo_search->faces[i];
        const int position = i - first;
        const Rect tile{left + (wide ? 0 : position * (tile_width + gap)),
                        results.y + tile_top + (wide ? position * (tile_height + gap) : 0), tile_width, tile_height};
        const auto action = "image-face:" + std::to_string(i);
        const bool active = i == selected_image_face_;
        scene_.box(tile, active || keyboard_focus_ == action ? accent : border, 8);
        scene_.box({tile.x + 1, tile.y + 1, tile.w - 2, tile.h - 2},
                   active || tile.contains(pointer_x_, pointer_y_) ? tint : surface, 7);
        const int photo_size = std::min(40, tile.h - 8);
        const bool thumbnail = tile.w >= 98 && !face.preview.rgba.empty();
        if (thumbnail) picture({tile.x + 5, tile.y + (tile.h - photo_size) / 2, photo_size, photo_size}, &face.preview, nullptr, false, {});
        const int label_x = tile.x + (thumbnail ? photo_size + 10 : 9);
        const auto label = "Face " + std::to_string(i + 1);
        text(label_x, tile.y + (wide ? 21 : tile.h / 2 + 4), label, ink, tile.x + tile.w - label_x - 5, Font::Small);
        if (wide)
            text(label_x, tile.y + 41, face.matched() ? face.matches.front().id : face.label,
                 tone(face), tile.x + tile.w - label_x - 5, Font::Small);
        controls_.push_back({tile, action, "", content_enabled_, 0, label});
    }
    if (count > page_size) {
        const int y = results.y + results.h - 33;
        button({left, y, 74, 27}, "Previous", "image-faces-prev", 0, content_enabled_ && first > 0, Font::Small);
        button({left + available - 66, y, 66, 27}, "Next", "image-faces-next", 0, content_enabled_ && end < count, Font::Small);
    }
}
void DemoUi::library(const ViewState& s, Rect b) {
    if (s.gallery_revision != library_revision_) {
        library_revision_ = s.gallery_revision;
        if (!s.gallery_query_id.empty()) values_["query-id"] = s.gallery_query_id;
        library_scroll_ = 0;
        library_more_pending_ = library_clear_pending_ = false;
    }
    if (library_more_pending_ && s.gallery_attempt > library_attempt_ && !s.busy) library_more_pending_ = false;
    if (s.gallery_query_id.empty()) library_clear_pending_ = false;
    const int width = std::min(b.w, 1120);
    b.x += (b.w - width) / 2;
    b.w = width;
    const int right = b.x + b.w, bottom = b.y + b.h;
    const bool enabled = content_enabled_ && !library_menu_;
    const bool import_feedback = s.status.rfind("Import ", 0) == 0 ||
        s.status.rfind("Completed: Import ", 0) == 0;
    const auto import_progress = [&](Rect panel) {
        card(panel);
        const int x = panel.x + 14, w = panel.w - 28;
        text(x, panel.y + 25, "Import in progress", ink, w - 132);
        const std::string progress = std::to_string(s.import_processed) + " / " + std::to_string(s.import_total) +
            " processed   ·   " + std::to_string(s.import_saved) + " saved   ·   " + std::to_string(s.import_failed) + " skipped"
            + (s.import_blurry ? " (" + std::to_string(s.import_blurry) + " blurry)" : "");
        text(x, panel.y + 58, progress, muted, w, Font::Small);
        const double fraction = s.import_total ? std::min(1.0, double(s.import_processed) / s.import_total) : 0;
        scene_.box({x, panel.y + 70, w, 8}, border, 4);
        if (fraction > 0) scene_.box({x, panel.y + 70, int(w * fraction), 8}, accent, 4);
        button({panel.x + panel.w - 126, panel.y + 10, 112, 34}, "Stop import", "cancel-import", 3, !s.busy);
    };
    const auto header_controls = controls_.size();
    card({b.x, b.y, b.w, 104});
    const bool lookup = !s.gallery_query_id.empty();
    field({b.x + 14, b.y + 8, b.w - 188, 56}, "query-id", "Exact Face ID", "", enabled);
    button({right - 166, b.y + 29, 68, 36}, "Clear", "gallery-clear", 0, enabled && (!values_["query-id"].empty() || lookup));
    button({right - 90, b.y + 29, 76, 36}, "Find", "gallery-load", 1, enabled);
    const int loaded = int(s.gallery.size());
    std::string summary = lookup ? (loaded ? "Face ID match" : "No matching Face ID") : std::to_string(s.count) + " faces";
    if (!s.importing && import_feedback) summary = s.status;
    else if (s.status.rfind("Metadata updated:", 0) == 0) summary += "  ·  Changes saved";
    else if (s.status.rfind("Deleted ", 0) == 0) summary += "  ·  " + s.status;
    const std::string status = !notice_.empty() ? friendly(notice_) : s.failed ? errorPresentation(s).summary :
        s.busy ? library_more_pending_ ? "Loading more faces..." : "Loading faces..." : summary;
    const auto status_color = s.failed || !notice_.empty() ? danger : lookup && loaded && !s.busy ? accent : muted;
    scene_.box({b.x + 14, b.y + 75, b.w - 28, 1}, border);
    text(b.x + 14, b.y + 93, status, status_color, b.w - 28, Font::Small);

    int list_top = b.y + 116;
    if (s.importing) {
        import_progress({b.x, list_top, b.w, 92});
        list_top += 102;
    }
    const bool table = !embeddedDisplay() && b.w >= 764;
    const bool stacked = b.w < 418;
    const int row_step = table ? 48 : stacked ? 105 : 94;
    constexpr int header_height = 34, footer_height = 44, actions_width = 170;
    const int id_x = b.x + 56, actions_x = right - actions_width;
    const int date_x = actions_x - 156, data_width = date_x - id_x - 10;
    const int group_x = id_x + data_width * 45 / 100, tag_x = id_x + data_width * 73 / 100;
    const Rect list{b.x, list_top, b.w, std::max(1, bottom - list_top)};
    card(list);
    if (table && loaded) {
        scene_.box({b.x + 1, list.y + 1, b.w - 2, header_height}, tint, 8);
        text(id_x, list.y + 23, "Face ID", accent, group_x - id_x, Font::Small);
        text(group_x, list.y + 23, "Group", accent, tag_x - group_x, Font::Small);
        text(tag_x, list.y + 23, "Tag", accent, date_x - tag_x, Font::Small);
        text(date_x, list.y + 23, "Updated", accent, actions_x - date_x, Font::Small);
        list_top += header_height;
    }
    library_area_ = {b.x + 1, list_top, b.w - 2, std::max(1, bottom - footer_height - list_top)};
    gallery_rows_ = std::max(1, library_area_.h / row_step);
    const int max_scroll = std::max(0, loaded - gallery_rows_);
    library_scroll_ = std::clamp(library_scroll_, 0, max_scroll);
    const int visible_end = std::min(loaded, library_scroll_ + gallery_rows_);
    const auto previous_clip = scene_.clip;
    scene_.clip = previous_clip.intersect(library_area_);
    if (!loaded) {
        const int y = list_top + std::clamp((library_area_.h - 96) / 2, 24, 92);
        if (!s.busy && !s.failed && !lookup && library_area_.h >= 200) {
            const int center = b.x + b.w / 2;
            scene_.box({center - 18, y - 54, 36, 36}, tint, 10);
            homeFeatureIcon(scene_, "recognition", center, y - 36, accent);
        }
        text(b.x + 14, y, s.busy ? "Loading faces..." : s.failed ? "Unable to load the library" :
             lookup ? "This ID was not found" : "No faces yet", s.failed ? danger : ink, b.w - 28, Font::LargeBold, true);
        const std::string hint = s.failed ? "Refresh to try again." : lookup ? "Check the exact Face ID or clear the lookup." :
            "Add a face or select Import to load photos or features.";
        if (!s.busy) text(b.x + 14, y + 26, hint, muted, b.w - 28, Font::Small, true);
        if (!s.busy && !s.importing && (s.failed || !lookup)) {
            button({b.x + (b.w - 138) / 2, y + 40, 138, 38}, s.failed ? "Refresh" : (chineseLabels() ? u8"导入图片" : "Import photos"),
                   s.failed ? "library-refresh" : "import-photo", 0, enabled);
        }
    }
    for (int i = library_scroll_; i < visible_end; ++i) {
        const auto& person = s.gallery[i];
        const Rect row{library_area_.x, library_area_.y + (i - library_scroll_) * row_step, library_area_.w, row_step};
        scene_.box(row, row.contains(pointer_x_, pointer_y_) ? 0xedf5f1 : i % 2 ? 0xf8faf9 : surface);
        scene_.box({row.x + 12, row.y + row.h - 1, row.w - 24, 1}, border);
        const int avatar_size = table ? 30 : 42;
        const Rect avatar{row.x + 12, row.y + (table ? 9 : 14), avatar_size, avatar_size};
        if (person.photo) picture(avatar, person.photo.get(), nullptr, false, {});
        else {
            scene_.box(avatar, tint, 10);
            homeFeatureIcon(scene_, "recognition", avatar.x + avatar_size / 2, avatar.y + avatar_size / 2, accent);
        }
        if (table) {
            text(id_x, row.y + 30, person.id, ink, group_x - id_x - 10, Font::Caption);
            text(group_x, row.y + 30, person.group.empty() ? "—" : person.group, muted, tag_x - group_x - 10, Font::Small);
            text(tag_x, row.y + 30, person.tag.empty() ? "—" : person.tag, muted, date_x - tag_x - 10, Font::Small);
            std::string updated = "—";
            if (person.updated > 0) {
                const time_t seconds = person.updated / 1000;
                std::tm date{};
                char buffer[32]{};
                if (localtime_r(&seconds, &date) && std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &date))
                    updated = buffer;
            }
            text(date_x, row.y + 30, updated, muted, actions_x - date_x - 10, Font::Small);
        } else {
            const int x = row.x + 66, w = (stacked ? right - 14 : actions_x - 10) - x;
            text(x, row.y + 30, person.id, ink, w, Font::Caption);
            const auto group = person.group.empty() ? "Ungrouped" : "Group: " + person.group;
            const auto tag = person.tag.empty() ? "" : "  ·  Tag: " + person.tag;
            text(x, row.y + 52, group + tag, muted, w, Font::Small);
        }
        const int action_y = row.y + (table ? 7 : stacked ? 58 : 25);
        const int action_height = table ? 34 : 42;
        button({actions_x, action_y, 72, action_height}, "Edit", "gallery-edit:" + person.id, 0, enabled);
        button({right - 90, action_y, 78, action_height}, "Delete", "gallery-delete:" + person.id, 3, enabled);
    }
    scene_.clip = previous_clip;
    if (max_scroll) {
        const int track = library_area_.h;
        const int thumb = std::clamp(track * gallery_rows_ / loaded, std::min(24, track), track);
        const int offset = (track - thumb) * library_scroll_ / max_scroll;
        scene_.box({right + 5, library_area_.y + offset, 3, thumb}, 0x789b99, 2);
    }
    if (loaded) {
        scene_.box({b.x + 1, bottom - footer_height, b.w - 2, 1}, border);
        text(b.x + 12, bottom - 17, std::to_string(library_scroll_ + 1) + "–" + std::to_string(visible_end) +
             " of " + std::to_string(loaded) + (s.gallery_has_more ? " loaded" : ""), muted, b.w - 148, Font::Small);
        if (s.gallery_has_more || library_more_pending_)
            button({right - 130, bottom - 38, 118, 32}, library_more_pending_ ? "Loading..." : "Load more",
                   "gallery-more", 0, enabled && !library_more_pending_);
    }

    if (library_menu_) {
        controls_.resize(header_controls);
        const int menu_width = std::min(324, b.w);
        const Rect menu{right - menu_width, b.y, menu_width, 158};
        card(menu);
        const int x = menu.x + 10, w = menu.w - 20;
        const bool zh = chineseLabels();
        button({x, menu.y + 10, w, 40}, zh ? u8"导入本地人脸图" : "Import Local Face Photos",
               "import-photo", 0, content_enabled_);
        button({x, menu.y + 59, w, 40}, zh ? u8"导入人脸特征编码" : "Import Face Feature Encodings",
               "import-demo", 0, content_enabled_ && !s.demo_features.empty());
        button({x, menu.y + 108, w, 40}, zh ? u8"导入网络人脸图" : "Import Online Face Photos",
               "import-demo-images", 0, content_enabled_);
        return;
    }
    if (lookup && trimText(values_["query-id"]).empty() && !s.busy && !s.importing && !library_clear_pending_ &&
        !metadata_dialog_ && !confirming_ && !browsing_) {
        library_clear_pending_ = true;
        emit("gallery", {"0", "", "", ""});
    } else if (loaded && visible_end >= loaded - 10 && !s.failed) loadMoreGallery(s);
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
void DemoUi::resetDraft(const DemoSettings& settings) {
    for (const auto& f : settingsFields(settings)) values_["setting:" + f.key] = f.value;
    invalid_field_.clear();
    search_single_liveness_.reset();
}
bool DemoUi::settingVisible(const std::string& key) const {
    if (key == "camera_default_device") return page_ == "camera-settings";
    if (key == "camera_default_device") return false;
    if (page_ == "camera-settings") return key=="ui_rotation"?embeddedDisplay():sdkSetting(key);
    // The RGB/IR dialog can change the shared display angle. Camera and search
    // drafts are saved separately and must never be applied by this action.
    if (page_ == RgbIrSearchPage::route) return key == "ui_rotation";
    if (settings_tab_ == "detection") return key == "detection_faces" || key == "detailed";
    if (settings_tab_ == "search") {
        if (key == "search_faces") return values_.at("setting:search_multi") == "1";
        if (key == "rgb_liveness_threshold")
            return values_.at("setting:search_multi") == "0" && values_.at("setting:search_liveness") == "1";
        return key.rfind("search_", 0) == 0 || key == "group" || key == "tag";
    }
    return false;
}
bool DemoUi::settingsDirty(const ViewState& state) const { for (const auto& f : settingsFields(state.settings)) { const auto it = values_.find("setting:" + f.key); if (settingVisible(f.key) && it != values_.end() && it->second != f.value) return true; } return false; }
void DemoUi::settingsScrollbar(int content_height) {
    if (!settings_max_scroll_) return;
    const auto viewport = settings_viewport_;
    const int height = viewport.h;
    const int thumb = std::clamp(height * height / content_height, std::min(24, height), height);
    const int x = viewport.x + viewport.w + 5, offset = (height - thumb) * settings_scroll_ / settings_max_scroll_;
    scene_.box({x, viewport.y, 3, height}, border, 2);
    scene_.box({x, viewport.y + offset, 3, thumb}, 0x789b99, 2);
}
void DemoUi::settingsFooter(Rect bounds, const ViewState& state, const std::string& validation, bool can_restore_defaults) {
    const bool compact = bounds.w < compact_settings_width;
    const bool sdk = page_ == "camera-settings", search = !sdk && settings_tab_ == "search";
    const bool enabled = content_enabled_ && !settings_pending_;
    const bool failed = state.failed && !settings_pending_, dirty = settingsDirty(state);
    const char* ready = sdk && state.status.rfind("Settings saved.", 0) != 0 ? "Common options save automatically." :
        search && search_was_paused_ ? "Search will stay paused" : "Settings saved.";
    const std::string status = settings_pending_ ? "Saving settings..." : !validation.empty() ? validation :
        !notice_.empty() ? friendly(notice_) : failed ? errorPresentation(state).summary : dirty ? "Unsaved changes" : ready;
    const auto color = failed || !notice_.empty() ? danger : dirty ? 0x815513 : muted;

    scene_.box({0, bounds.y, scene_.width, bounds.h}, surface);
    scene_.box({0, bounds.y, scene_.width, 1}, border);
    constexpr int gap = 12, action_height = 44;
    const int right = bounds.x + bounds.w, action_y = bounds.y + (compact ? 48 : 15);
    const int action_w = compact ? (bounds.w - gap) / 2 : 148;
    const int apply_x = right - action_w, reset_x = apply_x - gap - action_w;
    const int status_y = bounds.y + (compact ? 23 : 31);
    const int status_right = (compact ? right : reset_x - gap) - (failed ? 88 : 0);
    wrap(bounds.x, status_y, status, color, status_right - bounds.x, 2, Font::Small);
    if (failed)
        button({status_right + 10, status_y - 20, 78, 32}, "Details", "error-details", 0, true, Font::Small);
    button({reset_x, action_y, action_w, action_height}, "Restore defaults", "settings-defaults", 0, enabled && can_restore_defaults);
    button({apply_x, action_y, action_w, action_height}, settings_pending_ ? "Saving..." : sdk ? "Apply changes" : "Apply and return",
           "settings-apply", 1, enabled && (dirty || search || (sdk && failed)));
}
void DemoUi::detectionSettings(const ViewState& s, Rect b) {
    const bool desktop = !embeddedDisplay();
    const int width = std::clamp(b.w - (desktop ? 48 : 32), 1, 980);
    const int left = (b.w - width) / 2;
    const Rect footer = settingsFooterBounds(b.h, left, width);
    const bool enabled = content_enabled_ && !settings_pending_;
    const int selected = std::stoi(values_.at(detection_faces_field));
    const bool contours = values_.at("setting:detailed") == "1";
    const DemoSettings defaults;

    scene_.box(b, background);
    const int header_height = navigationHeader("Live Detection settings", canNavigate(s), desktop);

    constexpr int gap = 16, section_height = 222, inset = 14, choice_gap = 8;
    constexpr int choice_top = 88, choice_height = 46, choice_step = choice_height + choice_gap;
    const bool wide = width >= 760 || (width >= 568 && b.h <= 530);
    const int top = header_height + 18;
    Rect limits{left, top, wide ? (width - gap) / 2 : width, section_height};
    Rect overlay{wide ? left + limits.w + gap : left, wide ? top : top + section_height + gap,
                 wide ? width - gap - limits.w : width, section_height};
    settings_viewport_ = {left, top, width, std::max(1, footer.y - top - 14)};
    const int form_height = overlay.y + overlay.h - top + 2;
    settings_max_scroll_ = std::max(0, form_height - settings_viewport_.h);

    const auto selected_action = std::string(detection_limit_action) + std::to_string(selected);
    if (keyboard_focus_ == selected_action || keyboard_focus_ == detection_contours_action) {
        const bool limit = keyboard_focus_ == selected_action;
        const int target = (limit ? limits.y + choice_top + (selected - 1) / detection_limit_columns * choice_step : overlay.y + 53) - top;
        const int target_height = limit ? choice_height : overlay.h - 53;
        settings_scroll_ = std::clamp(settings_scroll_,
            target + std::min(target_height, settings_viewport_.h) - settings_viewport_.h, target);
    }
    settings_scroll_ = std::clamp(settings_scroll_, 0, settings_max_scroll_);
    limits.y -= settings_scroll_;
    overlay.y -= settings_scroll_;
    const auto old_clip = scene_.clip;
    scene_.clip = old_clip.intersect(settings_viewport_);
    const auto heading = [&](Rect bounds, const char* title) {
        card(bounds);
        scene_.box({bounds.x + inset, bounds.y + 18, 4, 17}, accent, 2);
        text(bounds.x + inset + 12, bounds.y + 33, title, ink, bounds.w - 2 * inset - 12, Font::LargeBold);
    };
    heading(limits, "Maximum faces");
    wrap(limits.x + inset, limits.y + 58, "Limit the number of faces detected per frame.", muted,
         limits.w - 2 * inset, 2, Font::Small);
    const int usable = limits.w - 2 * inset - (detection_limit_columns - 1) * choice_gap;
    for (int i = 0; i < HIFACE_MAX_FACES; ++i) {
        const int column = i % detection_limit_columns;
        const int start = column * usable / detection_limit_columns, end = (column + 1) * usable / detection_limit_columns;
        const auto label = std::to_string(i + 1);
        const Rect option{limits.x + inset + start + column * choice_gap,
                          limits.y + choice_top + i / detection_limit_columns * choice_step, end - start, choice_height};
        if (option.intersect(scene_.clip).h)
            button(option, label, std::string(detection_limit_action) + label, selected == i + 1 ? 2 : 0, enabled, Font::LargeBold);
    }

    heading(overlay, "Preview overlay");
    toggle(overlay.x + inset, overlay.y + 53, overlay.w - 2 * inset, "setting:detailed", "Show contours",
           enabled, Font::Large);
    const Rect example{overlay.x + inset, overlay.y + 110, overlay.w - 2 * inset, 94};
    scene_.box(example, home_colors::canvas, 10);
    const int face_x = example.x + 40, face_y = example.y + 47;
    scanCorners(scene_, face_x, face_y, 0x4a7b7a);
    if (contours) {
        constexpr std::pair<int, int> outline[] = {{-17,-15},{-11,-22},{11,-22},{17,-15},{17,6},{10,17},{0,22},{-10,17},{-17,6},{-17,-15}};
        for (size_t i = 1; i < std::size(outline); ++i)
            scene_.line(face_x + outline[i-1].first, face_y + outline[i-1].second,
                        face_x + outline[i].first, face_y + outline[i].second, home_colors::mint);
        scene_.line(face_x - 6, face_y + 8, face_x + 6, face_y + 8, home_colors::mint);
    }
    for (const auto& [x, y] : {std::pair{-8,-6}, std::pair{8,-6}, std::pair{0,0}, std::pair{-6,8}, std::pair{6,8}})
        scene_.dot(face_x + x, face_y + y, 4, home_colors::mint);
    const char* overlay_label = contours ? "5 landmarks + contours" : "5 landmarks only";
    const auto overlay_font = measure_(overlay_label, Font::Caption) <= example.w - 90 ? Font::Caption : Font::Body;
    text(example.x + 78, example.y + 34, overlay_label, home_colors::text, example.w - 90, overlay_font);
    wrap(example.x + 78, example.y + 58, "Contours show extra detail and use more CPU.",
         home_colors::secondary, example.w - 90, 2, Font::Small);
    scene_.clip = old_clip;
    settingsScrollbar(form_height);
    settingsFooter(footer, s, "", selected != defaults.detection_faces || contours != defaults.detailed);
}
const char* DemoUi::matchIntervalHint() {
    return chineseLabels() ? u8"范围100-6000毫秒，默认100毫秒。" : "100–6000 ms, default 100 ms.";
}
void DemoUi::searchSettings(const ViewState& s, Rect b) {
    const bool multi = values_["setting:search_multi"] == "1";
    const bool enabled = content_enabled_ && !settings_pending_;
    const int width = std::min(b.w - 32, 1040), left = (b.w - width) / 2;
    const bool wide = width >= 720;
    const bool split_timing = width < 420;
    constexpr int gap = 14, inset = 16, field_height = 66;
    scene_.box(b, background);
    const int top = navigationHeader("Search settings", canNavigate(s), false) + 14;
    const Rect footer = settingsFooterBounds(b.h, left, width);
    const int column = wide ? (width - gap) / 2 : width;
    const Rect mode{left, top, column, multi ? 218 : 168};
    const Rect scope{left, mode.y + mode.h + gap, column, 146};
    const bool rgb = settingVisible("rgb_liveness_threshold");
    const Rect matching{wide ? left + column + gap : left, wide ? top : scope.y + scope.h + gap, column, rgb ? 246 : 146};
    const Rect timing{matching.x, matching.y + matching.h + gap, column, split_timing ? 286 : 206};
    const int field_width = column - 2 * inset, half = (field_width - 12) / 2;
    const int time_width = split_timing ? field_width : half;
    struct Input { const char* key; const char* label; const char* hint; Rect bounds; };
    const Input inputs[]{
        {"search_faces", "Maximum faces (1 to 5)", "", {mode.x + inset, mode.y + 134, field_width, field_height}},
        {"group", "Group", "", {scope.x + inset, scope.y + 68, half, field_height}},
        {"tag", "Tag", "", {scope.x + inset + half + 12, scope.y + 68, half, field_height}},
        {"search_threshold", "Similarity threshold", "0.75 to 0.85. Higher values require a closer match.",
         {matching.x + inset, matching.y + 47, field_width, field_height}},
        {"rgb_liveness_threshold", "RGB liveness threshold", "0.80 to 0.99. Default 0.88.",
         {matching.x + inset, matching.y + 147, field_width, field_height}},
        {"search_interval", "Match interval (ms)", "", {timing.x + inset, timing.y + 47, time_width, field_height}},
        {"search_timeout", "Round timeout", "1000 to 15000 ms",
         {timing.x + inset + (split_timing ? 0 : half + 12), timing.y + (split_timing ? 127 : 47), time_width, field_height}},
    };
    settings_viewport_ = {left, top, width, std::max(1, footer.y - top - 12)};
    const int content_height = std::max(scope.y + scope.h, timing.y + timing.h) - top + 2;
    settings_max_scroll_ = std::max(0, content_height - settings_viewport_.h);
    for (const auto& input : inputs) {
        if (search_reveal_field_ != input.key) continue;
        const int y = input.bounds.y - top;
        settings_scroll_ = std::clamp(settings_scroll_,
            y + std::min(input.bounds.h, settings_viewport_.h) - settings_viewport_.h, y);
        break;
    }
    search_reveal_field_.clear();
    settings_scroll_ = std::clamp(settings_scroll_, 0, settings_max_scroll_);
    const int scroll = settings_scroll_;
    const auto old_clip = scene_.clip;
    scene_.clip = old_clip.intersect(settings_viewport_);
    const auto section = [&](Rect r, const char* title) {
        r.y -= scroll;
        card(r);
        scene_.box({r.x + inset, r.y + 16, 4, 17}, accent, 2);
        text(r.x + inset + 12, r.y + 31, title, ink, r.w - 2 * inset - 12, Font::Large);
    };
    section(mode, "Search mode");
    section(scope, "Search scope");
    section(matching, "Matching");
    section(timing, "Timing");
    wrap(timing.x + inset, timing.y + timing.h - scroll - 54, matchIntervalHint(), muted, field_width, 3, Font::Small);
    const int mode_x = left + inset, mode_y = mode.y - scroll, mode_width = (field_width - 8) / 2;
    const auto mode_font = mode_width >= 160 ? Font::Caption : Font::Body;
    button({mode_x, mode_y + 42, mode_width, 44}, "1:N Single face", "search-single", multi ? 0 : 2, enabled, mode_font);
    button({mode_x + mode_width + 8, mode_y + 42, field_width - mode_width - 8, 44},
           "M:N Multi-face", "search-multi", multi ? 2 : 0, enabled, mode_font);
    toggle(mode_x, mode_y + 93, field_width, "setting:search_liveness",
           multi ? "Liveness off in M:N" : "Passive liveness", enabled && !multi, Font::Large);
    text(scope.x + inset, scope.y - scroll + 57, "Leave filters blank to search all faces.", muted, field_width, Font::Small);
    std::string validation;
    for (const auto& input : inputs) {
        if (!multi && std::string_view(input.key) == "search_faces") continue;
        if (!rgb && std::string_view(input.key) == "rgb_liveness_threshold") continue;
        auto bounds = input.bounds;
        bounds.y -= scroll;
        const std::string key = std::string("setting:") + input.key;
        const bool invalid = invalid_field_ == key;
        field(bounds, key, input.label, "", enabled, Font::Large);
        if (*input.hint)
            text(bounds.x, bounds.y + 84, input.hint, invalid ? danger : muted, bounds.w, Font::Small);
        if (invalid) {
            validation = std::string("Check ") + input.label + ".";
            if (*input.hint) validation += std::string(" ") + input.hint;
            else if (key == "setting:group" || key == "setting:tag")
                validation += " Use at most " + std::to_string(HIFACE_SEARCH_MAX_TEXT_BYTES) + " UTF-8 bytes.";
        }
    }
    scene_.clip = old_clip;
    settingsScrollbar(content_height);
    settingsFooter(footer, s, validation);
}
void DemoUi::sdkSettings(const ViewState& s, Rect b) {
    scene_.box(b, background);
    const int header = navigationHeader(demoPage("camera-settings")->title, canNavigate(s), false);
    constexpr int gap = 12, inset = 16;
    const int width = std::min(b.w - 32, 1060), left = (b.w - width) / 2, right = left + width;
    const bool embedded = embeddedDisplay(), wide = width >= 760;
    const bool enabled = content_enabled_ && !settings_pending_;
    const int top = header + gap;
    const Rect footer = settingsFooterBounds(b.h, left, width);
    const int column = wide ? (width - gap) / 2 : width;
    const auto& presets = cameraPresets(embedded);
    const auto sizeText = [](CameraSize size) {
        return std::to_string(size.width) + " x " + std::to_string(size.height);
    };
    int camera_height = 118, preview_height = 162;
    constexpr int device_top = 124, option_step = 42;
    camera_height = 174 + (camera_device_list_open_ ? option_step * (int(s.camera_devices.size()) + 1) : 0);
    preview_height = 254;
    Rect camera_card{left, top, column, camera_height};
    Rect preview{wide ? camera_card.x + column + gap : left, wide ? top : top + camera_height + gap,
                 wide ? width - column - gap : width, preview_height};
    Rect advanced{left, std::max(camera_card.y + camera_card.h, preview.y + preview.h) + gap,
                  width, sdk_advanced_ ? 184 : 56};
    settings_viewport_ = {left, top, width, std::max(1, footer.y - top - gap)};
    const int content_height = advanced.y + advanced.h - top + 2;
    settings_max_scroll_ = std::max(0, content_height - settings_viewport_.h);
    if (sdk_advanced_ && (keyboard_focus_ == "sdk-advanced" || focused_.rfind("setting:camera_", 0) == 0))
        settings_scroll_ = settings_max_scroll_;
    if (camera_device_list_open_ && keyboard_focus_ == "camera-device-list")
        settings_scroll_ = std::max(settings_scroll_, std::min(device_top, camera_height - settings_viewport_.h));
    const int scroll = settings_scroll_ = std::clamp(settings_scroll_, 0, settings_max_scroll_);
    camera_card.y -= scroll;
    preview.y -= scroll;
    advanced.y -= scroll;

    const auto old_clip = scene_.clip;
    scene_.clip = old_clip.intersect(settings_viewport_);
    const auto section = [&](Rect bounds, const char* label, int trailing = 0) {
        card(bounds);
        text(bounds.x + inset, bounds.y + 29, label, ink, bounds.w - 2 * inset - trailing, Font::Caption);
    };
    section(camera_card, "Camera resolution");
    const int camera_x = camera_card.x + inset, camera_w = camera_card.w - 2 * inset;
    constexpr int option_gap = 8;
    const int preset_width = (camera_w - 2 * option_gap) / 3;
    const bool automatic_size = !embedded && !s.settings.hasCameraResolutionOverride();
    for (int i = 0; i < int(presets.size()); ++i) {
        const int x = camera_x + i * (preset_width + option_gap);
        button({x, camera_card.y + 42, preset_width, 40}, sizeText(presets[i]), "resolution:" + std::to_string(i),
               !automatic_size && s.settings.cameraSize() == presets[i] ? 2 : 0, enabled, Font::Small);
    }
    const std::string size_hint = automatic_size ?
        "Auto: " + sizeText(presets.back()) + " for live search, " + sizeText(presets.front()) + " otherwise" :
        "Requested: " + sizeText(s.settings.cameraSize());
    text(camera_x, camera_card.y + 103, size_hint, muted, camera_w, Font::Small);
    const bool chinese = chineseLabels();
    const std::string automatic = chinese ? u8"自动选择" : "Automatic";
    const auto& preferred = values_.at("setting:camera_default_device");
    const bool fixed = !s.fixed_camera_device.empty();
    const auto camera = std::find_if(s.camera_devices.begin(), s.camera_devices.end(), [&](const CameraDevice& item) {
        return fixed ? item.path == s.fixed_camera_device : item.id == preferred;
    });
    const std::string name = camera != s.camera_devices.end() ? camera->name : fixed ? s.fixed_camera_device :
        !preferred.empty() ? (chinese ? u8"已保存的设备未连接" : "Saved camera disconnected") :
        s.camera_devices.empty() ? (chinese ? u8"未检测到摄像头" : "No cameras detected") : automatic;
    const bool device_enabled = enabled && !fixed && (!s.camera_devices.empty() || !preferred.empty());
    const int device_y = camera_card.y + device_top, device_x = camera_x + 122, device_w = camera_w - 122;
    text(camera_x, device_y + 24, chinese ? u8"默认摄像头" : "Default camera", ink, 114, Font::Small);
    button({device_x, device_y, device_w, 38},
           fixed ? name + (chinese ? u8"（固定）" : " (fixed)") : name,
           "camera-device-list", camera_device_list_open_ ? 2 : 0, device_enabled, Font::Small);
    if (camera_device_list_open_) {
        button({device_x, device_y + 44, device_w, 38}, automatic, "camera-default:0", preferred.empty() ? 2 : 0, device_enabled, Font::Small);
        for (std::size_t i = 0; i < s.camera_devices.size(); ++i) {
            const auto& option = s.camera_devices[i];
            button({device_x, device_y + 44 + option_step * int(i + 1), device_w, 38}, option.name,
                   "camera-default:" + std::to_string(i + 1), option.id == preferred ? 2 : 0, device_enabled, Font::Small);
        }
    }

    section(preview, "Preview");
    const int px = preview.x + inset, pw = preview.w - 2 * inset;
    toggle(px, preview.y + 39, pw, "setting:mirror", "Mirror preview and face overlays", enabled, Font::Large);
    text(px, preview.y + 98, embedded ? "UI rotation" : "Camera rotation", ink, pw, Font::Small);
    rotationButtons({px, preview.y + 109, pw, 38}, values_[embedded ? "setting:ui_rotation" : "setting:camera_rotation"],
                    enabled, embedded ? "ui-rotation:" : "camera-rotation:");
    const int ratio = std::stoi(values_.at("setting:camera_zoom_percent"));
    text(px, preview.y + 177, std::string(chinese ? u8"数字变焦 " : "Digital zoom ") + number(ratio / 100.0, 2) + u8"×",
         ink, pw - 132, Font::Small);
    button({px + pw - 124, preview.y + 155, 124, 34}, chinese ? u8"恢复默认倍率" : "Reset zoom",
           "camera-zoom-reset", 0, enabled && ratio != demo_zoom::minimum, Font::Small);
    camera_zoom_track_ = {px + 8, preview.y + 192, pw - 16, 32};
    const auto track = camera_zoom_track_;
    const int filled = (track.w - 1) * (ratio - demo_zoom::minimum) / (demo_zoom::maximum - demo_zoom::minimum);
    scene_.box({track.x, track.y + 14, track.w, 4}, border, 2);
    scene_.box({track.x, track.y + 14, std::max(1, filled), 4}, accent, 2);
    scene_.box({track.x + filled - 7, track.y + 9, 14, 14}, accent, 7);
    if (keyboard_focus_ == "camera-zoom") scene_.box({track.x, track.y + 29, track.w, 2}, accent);
    const auto target = track.intersect(scene_.clip);
    if (target.w && target.h) controls_.push_back({target, "camera-zoom", "", enabled});
    const auto minimum = number(demo_zoom::minimum / 100.0, 2) + u8"×";
    const auto maximum = number(demo_zoom::maximum / 100.0, 2) + u8"×";
    text(track.x, track.y + 45, minimum, muted, 64, Font::Small);
    text(track.x + track.w - measure_(maximum, Font::Small), track.y + 45, maximum, muted, 64, Font::Small);

    section(advanced, "Advanced video settings", 98);
    button({right - inset - 86, advanced.y + 10, 86, 36}, sdk_advanced_ ? "Hide" : "Show", "sdk-advanced", 0, enabled);
    if (sdk_advanced_) {
        const int ax = advanced.x + inset, aw = advanced.w - 2 * inset, field_w = (aw - 2 * option_gap) / 3;
        text(ax, advanced.y + 55, "Use Apply changes to save typed values.", muted, aw, Font::Small);
        field({ax, advanced.y + 63, field_w, 68}, "setting:camera_width", "Width (even)", "", enabled, Font::Large);
        field({ax + field_w + option_gap, advanced.y + 63, field_w, 68}, "setting:camera_height", "Height (even)", "", enabled, Font::Large);
        field({ax + 2 * (field_w + option_gap), advanced.y + 63, field_w, 68}, "setting:camera_fps", "FPS (1..60)", "", enabled, Font::Large);
        toggle(ax, advanced.y + 134, aw, "setting:camera_mjpeg", "Prefer MJPEG format", enabled, Font::Large);
    }
    scene_.clip = old_clip;
    settingsScrollbar(content_height);
    const char* validation = invalid_field_ == "setting:camera_width" ? "Width must be even (2 to 1920)." :
        invalid_field_ == "setting:camera_height" ? "Height must be even (2 to 1080)." :
        invalid_field_ == "setting:camera_fps" ? "FPS must be a whole number from 1 to 60." : "";
    settingsFooter(footer, s, validation);
}
void DemoUi::emit(std::string type, std::vector<std::string> values) { commands_.push_back({std::move(type), std::move(values), {}}); notice_.clear(); invalid_field_.clear();copied_=false; }
std::vector<Command> DemoUi::takeCommands() { std::vector<Command> commands; commands.swap(commands_); return commands; }
void DemoUi::beginOverlay() {
    cancelNavigationPress();
    copied_=false;
    soft_keyboard_open_ = false;
    library_drag_active_ = false;
    overlay_return_focus_ = keyboard_focus_; focused_.clear(); select_all_ = false; notice_.clear(); invalid_field_.clear();
}
void DemoUi::dismissOverlay() {
    selected_photos_.clear();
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
    focused_.clear(); keyboard_focus_ = "image-face:" + std::to_string(selected_image_face_); select_all_ = false;
}
bool DemoUi::selectImageFaceAt(Rect preview, int x, int y, const ViewState& state) {
    if (state.busy || !state.search_photo || !state.photo_search || state.search_photo->rgba.empty()) return false;
    const auto fit = fitImage(preview, state.search_photo->width, state.search_photo->height);
    if (!fit.bounds.contains(x, y)) return false;
    const auto& faces = state.photo_search->faces;
    for (int i = int(faces.size()) - 1; i >= 0; --i) {
        const auto& face = faces[i];
        const Rect hit{fit.bounds.x + int(face.x * fit.scale), fit.bounds.y + int(face.y * fit.scale),
                       std::max(1, int(face.width * fit.scale)), std::max(1, int(face.height * fit.scale))};
        if (hit.contains(x, y)) {
            selectImageFace(i, state);
            return true;
        }
    }
    return false;
}
void DemoUi::searchPlaceholder(Rect bounds, const char* title) {
    if (bounds.h < 80) return;
    const int center_y = bounds.y + bounds.h / 2;
    scanCorners(scene_, bounds.x + bounds.w / 2, center_y - 18, home_colors::mint);
    text(bounds.x + 12, center_y + 18, title, home_colors::secondary, bounds.w - 24, Font::Caption, true);
}
void DemoUi::searchResults(const ViewState& s, Rect panel) {
    const bool liveness_enabled = !s.settings.search_multi && s.settings.search_liveness;
    const char* mode = s.settings.search_multi ? "M:N | Liveness off" :
        liveness_enabled ? "1:N | Liveness on" : "1:N | Liveness off";
    CameraSearchScores scores;
    if (!s.busy && !s.failed && s.connected && !s.camera_stalled && s.mode == 'S') {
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
        const auto threshold = liveness_enabled ? std::optional<float>(s.settings.rgb_liveness_threshold) : std::nullopt;
        drawSearchScores(panel, mode, scores, s.settings.search_threshold, threshold);
    } else {
        const auto summary = s.failed ? errorPresentation(s).summary : s.busy ? "Preparing search..." :
            !s.connected || s.camera_stalled ? "Open Menu to reconnect" : s.mode == 'P' ? "Search paused" :
            s.status == "No faces in scope" ? "No enrolled faces in this search scope" :
            s.status.empty() ? "Ready to search" : friendly(s.status);
        drawSearchResults(panel, mode, summary, s.failed);
    }
}
void DemoUi::drawSearchScores(Rect panel, const char* mode, const CameraSearchScores& scores,
                              float similarity_threshold, std::optional<float> liveness_threshold, Font mode_font) {
    const bool chinese = chineseLabels(), live = liveness_threshold.has_value();
    if (caption_scores_.similarity != scores.similarity || caption_scores_.liveness != scores.liveness ||
        caption_scores_.face_id != scores.face_id || caption_liveness_ != live || caption_chinese_ != chinese) {
        caption_scores_ = scores;
        caption_liveness_ = live;
        caption_chinese_ = chinese;
        score_caption_ = scores.caption(live, chinese ? u8"最相似" : "MaxSim", true);
    }
    drawSearchResults(panel, mode, score_caption_, !scores.exceeds(similarity_threshold, liveness_threshold), mode_font);
}
void DemoUi::drawSearchResults(Rect panel, const char* mode, std::string summary, bool red, Font mode_font) {
    if (summary == "No face" || summary == "Face the camera.") summary = chineseLabels() ? u8"请正对镜头" : "Face the camera";
    else if (summary == searchSuccess && chineseLabels()) summary = u8"搜索成功";
    else if (summary == "Searching..." && chineseLabels()) summary = u8"正在搜索";
    else if (summary == "One person at a time" && chineseLabels()) summary = u8"请确保仅一人入镜";
    scene_.box(panel, home_colors::border, 12);
    scene_.box({panel.x + 1, panel.y + 1, panel.w - 2, panel.h - 2}, home_colors::panel, 11);
    std::replace(summary.begin(), summary.end(), '\n', ' ');
    std::replace(summary.begin(), summary.end(), '\r', ' ');
    // Keep the two row baselines fixed, with a larger result line.
    //
    // 两行基线保持固定，结果行使用更大字号。
    const int width = panel.w - 36;
    Font result_font = Font::Result;
    int measured = measure_(summary, result_font);
    for (auto font : {Font::LargeBold, Font::Body}) {
        if (measured <= width) break;
        result_font = font;
        measured = measure_(summary, result_font);
    }
    text(panel.x + 18, panel.y + 24, mode, home_colors::mint, width, mode_font);
    text(panel.x + 18, panel.y + 65, std::move(summary), red ? error_on_dark : text_on_dark,
         width, result_font, false, measured);
}
void DemoUi::scroll(int steps, int x, int y, const ViewState& state) {
    if (!canShowAccessNotice()) return;
    if (soft_keyboard_open_) return;
    if (settingsPage(page_) && !confirming_ && settings_viewport_.contains(x, y)) {
        const int stride = page_ == "settings" && settings_tab_ == "search" ? 72 : 48;
        settings_scroll_ = std::clamp(settings_scroll_ + steps * stride, 0, settings_max_scroll_);
        focused_.clear(); keyboard_focus_.clear(); return;
    }
    if(page_=="recognition" && !confirming_ && !browsing_ && !enrolling_) {
        if(recognition_reference_area_.contains(x,y) && recognition_viewport_.contains(x,y))reference_scroll_=std::clamp(reference_scroll_+steps*96,0,reference_max_scroll_);
        else recognition_scroll_=std::clamp(recognition_scroll_+steps*72,0,recognition_max_scroll_);
        keyboard_focus_.clear();return;
    }
    if (page_=="home" && !confirming_ && !browsing_ && !enrolling_) { home_scroll_ = std::clamp(home_scroll_ + steps * 96, 0, home_max_scroll_); keyboard_focus_.clear(); return; }
    if (page_ == "image-search" && !confirming_ && !browsing_ && !enrolling_ && image_result_area_.contains(x,y)) selectImageFace(selected_image_face_ + steps, state);
    if (page_ == "gallery" && !confirming_ && !browsing_ && !metadata_dialog_ && library_area_.contains(x,y)) {
        library_scroll_=std::clamp(library_scroll_+steps,0,std::max(0,int(state.gallery.size())-gallery_rows_));
        if (library_scroll_+gallery_rows_>=int(state.gallery.size())-10) loadMoreGallery(state);
    }
}
bool DemoUi::pointer(int x, int y) {
    const bool changed = std::any_of(controls_.begin(), controls_.end(), [&](const Control& control) {
        return control.bounds.contains(x, y) != control.bounds.contains(pointer_x_, pointer_y_);
    });
    pointer_x_ = x;
    pointer_y_ = y;
    return changed;
}
void DemoUi::drag(int x, int y, const ViewState& state) {
    if (!canShowAccessNotice()) return;
    if (camera_zoom_drag_) { moveCameraZoom(x); return; }
    if (page_ == "camera-settings" && sdk_settings_drag_y_ >= 0) {
        settings_scroll_ = std::clamp(settings_scroll_ + sdk_settings_drag_y_ - y, 0, settings_max_scroll_);
        sdk_settings_drag_y_ = y;
        return;
    }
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
    sdk_settings_drag_y_ = -1;
    if (!camera_zoom_drag_) return;
    camera_zoom_drag_ = false;
    if (state && page_ == "camera-settings" && !state->busy && !settings_pending_ && settingsDirty(*state))
        handle("settings-apply", *state);
}

void DemoUi::moveCameraZoom(int x) {
    const int position = std::clamp(x - camera_zoom_track_.x, 0, camera_zoom_track_.w - 1);
    const int span = std::max(1, camera_zoom_track_.w - 1);
    const int delta = (position * (demo_zoom::maximum - demo_zoom::minimum) + span / 2) / span;
    values_["setting:camera_zoom_percent"] = std::to_string(demo_zoom::minimum + delta);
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
    else if (metadata_dialog_ && (field == "selected-group" || field == "selected-tag")) action = "metadata";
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
void DemoUi::page(const std::string& next, const ViewState& state, bool force, const std::string& face_id) {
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
    std::vector<FormField> flow_fields;
    bool record_video = false;
    if (recognition_request || !face_id.empty()) flow_fields = settingsFields(state.settings);
    if (recognition_request) {
        // Snapshot only the selected card's settings. Send an empty action list when its switch is off.
        const bool verification = next == "verification";
        const auto& keys = verification ? verification_fields : liveness_fields;
        const bool action_liveness = values_.at(recognitionKey(keys.action_liveness)) == "1";
        record_video = values_.at(recognitionKey(keys.record_video)) == "1";
        const auto& actions = values_.at(recognitionKey(keys.actions));
        if (action_liveness && actions.empty()) {
            notice_ = "Select an action or turn off action liveness.";
            return;
        }
        for (auto& field : flow_fields) {
            if (!faceFlowField(field.key, verification)) continue;
            if (field.key == keys.actions) field.value = action_liveness ? actions : "";
            else field.value = values_.at(recognitionKey(field.key.c_str()));
        }
    }
    const bool returning = !page_history_.empty() && page_history_.back() == next;
    if (next == "verification" && page_ != "references" && !returning && !force) {
        page("references", state, true); return;
    }
    if (state.photo_search_busy) emit("cancel-image-search");
    if(page_=="camera" && (next=="settings" || next=="gallery" || next=="enrollment"))search_was_paused_=state.mode=='P';
    if(next=="camera" && !returning)search_was_paused_=false;
    if (next == "settings") { settings_tab_ = page_ == "detection" ? "detection" : "search"; search_reveal_field_.clear(); }
    const bool restore_paused_search = next == "camera" && returning && search_was_paused_;
    if (!page_history_.empty() && page_history_.back() == next) page_history_.pop_back();
    else if (next == "home") page_history_.clear();
    else if (homePage(next,embeddedDisplay())) page_history_ = {"home"};
    else if (page_ == "home") page_history_ = next == "references" ? std::vector<std::string>{"home"} : std::vector<std::string>{"home", "camera"};
    else if (!(next == "verification" && page_ == "references" && !returning)) page_history_.push_back(page_);
    // X11 may relayout before the worker receives this navigation. Ignore the old snapshot's result.
    flow_result_generation_ = std::max(flow_result_generation_, state.flow_result_generation);
    if (recognition_request || next == "home") recognition_result_.reset();
    if (next == "home")
        for (const auto& keys : {verification_fields, liveness_fields}) values_[recognitionKey(keys.record_video)] = "0";
    cancelNavigationPress();
    page_ = next; camera_menu_ = library_menu_ = soft_keyboard_open_ = false; focused_.clear(); keyboard_focus_.clear(); select_all_ = false;
    verification_face_id_ = next == "verification" ? (face_id.empty() ? state.reference : face_id) : "";
    if(next=="home")keyboard_focus_=home_focus_;
    else if(next=="recognition")keyboard_focus_=state.captured_faces.empty()?"browse:reference-photo":"recognition-verify:0";
    settings_scroll_=0;
    sdk_advanced_ = false;
    camera_device_list_open_ = false;
    if (next == "gallery") {
        library_scroll_=0;library_more_pending_=library_clear_pending_=library_drag_active_=false;
        for (const char* key : {"query-id", "query-group", "query-tag", "selected-id", "selected-group", "selected-tag"}) values_[key].clear();
    }
    if (cameraPage(next)) selected_task_ = std::string(1, demoPage(next)->camera_mode);
    if (recognition_request || !face_id.empty()) {
        // The worker receives the accepted option snapshot and the selected reference ID in one command.
        Command command{"page", {page_}, std::move(flow_fields)};
        command.record_video = record_video;
        if (!face_id.empty()) command.values.push_back(face_id);
        commands_.push_back(std::move(command));
        notice_.clear();
    } else emit("page", restore_paused_search ? std::vector<std::string>{page_,"paused"} : std::vector<std::string>{page_});
    if (settingsPage(next)) resetDraft(state.settings);
    values_["photo-a"].clear(); values_["photo-b"].clear(); values_["feature-photo"].clear();
}
void DemoUi::back(const ViewState& state) {
    if (camera_menu_) { camera_menu_ = false; focused_.clear(); keyboard_focus_.clear(); return; }
    if (library_menu_) { library_menu_ = false; return; }
    if (page_ == "camera-settings") {
        if (settings_pending_) return;
        if (camera_device_list_open_) { camera_device_list_open_ = false; return; }
        if (sdk_advanced_) {
            sdk_advanced_ = false;
            settings_scroll_ = 0;
            focused_.clear();
            keyboard_focus_.clear();
            return;
        }
    }
    if (page_ == "home") return;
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

// Return to the recognition menu before publishing the result that belongs to this camera visit.
bool DemoUi::showFaceFlowResult(const ViewState& state, FaceFlowInlineResult result) {
    result.verification = page_ == "verification";
    result.can_retry = state.flow_result_can_retry || result.outcome == DemoFlowOutcome::Canceled;
    if (result.verification && result.reference_id.empty()) result.reference_id = verification_face_id_;
    page("recognition", state, true);
    if (page_ != "recognition") return false;
    recognition_result_ = std::move(result);
    recognition_scroll_ = 0;
    keyboard_focus_ = "recognition-result-dismiss";
    return true;
}
// Verification retries require the original reference to still be in the confirmed list.
bool DemoUi::canRetryRecognition(const ViewState& state) const {
    if (!recognition_result_ || !recognition_result_->can_retry) return false;
    const auto& result = *recognition_result_;
    return !result.verification || std::any_of(state.captured_faces.begin(), state.captured_faces.end(),
        [&](const GalleryEntry& face) { return face.id == result.reference_id; });
}
// Convert the worker's terminal snapshot to an inline result without depending on an available image.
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
        display.message = chinese ? u8"活体检测通过" : "Liveness check passed";
    } else {
        display.message = chinese ? u8"活体检测未通过" : "Liveness check failed";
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
                display.reason = chinese ? u8"最终采样未完成，请保持正脸并重试" : "Final capture incomplete. Face forward and retry."; break;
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
        const bool selectable = (extension == ".jpg" || extension == ".jpeg" ||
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
    if (action == "camera-device-list" || action.rfind("camera-default:", 0) == 0) {
        if (page_ != "camera-settings" || state.busy || settings_pending_ || !state.fixed_camera_device.empty()) return;
        if (action == "camera-device-list") {
            camera_device_list_open_ = !camera_device_list_open_;
        } else {
            const auto index = static_cast<std::size_t>(std::stoul(action.substr(15)));
            if (index > state.camera_devices.size()) return;
            values_["setting:camera_default_device"] = index == 0 ? std::string() : state.camera_devices[index - 1].id;
            camera_device_list_open_ = false;
            if (settingsDirty(state)) handle("settings-apply", state);
        }
        return;
    }
    if (action == "camera-zoom-reset") {
        if (page_ == "camera-settings" && !state.busy && !settings_pending_) {
            values_["setting:camera_zoom_percent"] = std::to_string(demo_zoom::minimum);
            if (settingsDirty(state)) handle("settings-apply", state);
        }
        return;
    }
    if (action == "uvc-toggle") {
        if (embeddedDisplay() && page_ == RgbIrSearchPage::route && state.rgbir_available && !state.busy) emit(action, {});
        return;
    }
    if (action.rfind("uvc-", 0) == 0) { if(embeddedDisplay())handleUvcSettings(action, state); return; }
    if (action == "sdk-advanced") { sdk_advanced_ = !sdk_advanced_; settings_scroll_=0;return; }
    if (action == "copy-result") { const auto text = resultText(state); if (!text.empty()) {emit("copy-text", {text});copied_=true;}return; }
    if (action == "copy-face-id") { emit("copy-text",{values_["selected-id"]});copied_=true;return; }
    if (action == "library-menu") { library_menu_ = !library_menu_; return; }
    if (action == "library-refresh") {
        library_menu_ = false;
        values_["query-id"] = state.gallery_query_id;
        handle("gallery-load", state);
        return;
    }
    if (action == "import-photo") { library_menu_ = false; browse("library-photo"); return; }
    if (action == "gallery-clear") { values_["query-id"].clear();handle("gallery-load",state);return; }
    if (action == "gallery-more") { loadMoreGallery(state);return; }
    if (action.rfind("gallery-edit:",0)==0) {
        const auto id=action.substr(13);
        const auto row=std::find_if(state.gallery.begin(),state.gallery.end(),[&](const GalleryEntry& value){return value.id==id;});
        if (row==state.gallery.end()) { notice_="This record changed. Refresh the library.";return; }
        beginOverlay();metadata_dialog_=true;metadata_pending_=metadata_error_=false;
        values_["selected-id"] = row->id; values_["selected-group"] = row->group; values_["selected-tag"] = row->tag;
        focused_ = "selected-group";
        keyboard_focus_ = "field:selected-group";
        cursor_ = row->group.size();
        return;
    }
    if (action.rfind("gallery-delete:",0)==0) {
        const auto id=action.substr(15);
        confirm({"delete",{id},{}},"Delete this face?","Face ID: "+id+". This entry will be removed from the library.");return;
    }
    if (action == "camera-menu") { camera_menu_ = !camera_menu_; focused_.clear(); keyboard_focus_.clear(); return; }
    if (action == "back") { if (canNavigate(state)) back(state); return; }
    if (action == "go-home") {
        if (!canNavigate(state)) return;
        if(state.importing)confirm({"ui-back",{"home"},{}},"Stop import and return Home?","Completed batches are saved. Stop importing before returning Home?");
        else page("home",state);return;
    }
    if (action == "detection-photo") { emit(action); return; }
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
    if (action.rfind("references-prev:", 0) == 0) { reference_offset_ = std::max(0, reference_offset_ - std::stoi(action.substr(16))); return; }
    if (action.rfind("references-next:", 0) == 0) { reference_offset_ += std::stoi(action.substr(16)); return; }
    if (action.rfind("reference-pick:", 0) == 0) {
        const auto index = std::stoul(action.substr(15));
        if (index < state.captured_faces.size()) page("verification", state, true, state.captured_faces[index].id);
        return;
    }
    if (action.rfind("preview:", 0) == 0) {
        const auto field = action.substr(8); emit("preview-photo", {field == "photo-a" ? "first" : "second", values_[field]}); return;
    }
    if (action == "feature-settings") {
        if (page_ == "camera" || page_ == "detection") page("settings", state);
        return;
    }
    if (action.rfind(face_options_action, 0) == 0) {
        if (page_ != "recognition" || !content_enabled_) return;
        auto choice = std::string_view(action).substr(face_options_action.size());
        const bool verification = choice.front() == 'V';
        choice.remove_prefix(2);
        const auto& keys = verification ? verification_fields : liveness_fields;
        if (values_.at(recognitionKey(keys.action_liveness)) != "1") return;
        auto& actions = values_.at(recognitionKey(keys.actions));
        const auto selected = faceActionList(actions);
        actions.clear();
        for (const auto& item : face_actions) {
            const bool checked = std::find(selected.begin(), selected.end(), item.first) != selected.end();
            const bool selected_now = choice == item.first ? !checked : checked;
            if (!selected_now) continue;
            if (!actions.empty()) actions += ',';
            actions += item.first;
        }
        notice_.clear();
        return;
    }
    if (action.rfind("image-face:", 0) == 0) { selectImageFace(std::stoi(action.substr(11)), state); return; }
    if (action == "image-faces-prev" || action == "image-faces-next") {
        const int first = selected_image_face_ - selected_image_face_ % image_face_page_size_;
        selectImageFace(first + (action == "image-faces-prev" ? -image_face_page_size_ : image_face_page_size_), state);
        return;
    }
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
    if (confirming_ && pending_.type == "video-actions") {
        if (state.busy || (action != "delete-video" && action != "open-video" && action != "share-video")) return;
        const auto file = pending_.values.at(0);
        dismissOverlay();
        if (action != "delete-video") emit(action, {file});
        else if (::unlink(file.c_str()) != 0)
            notice_ = chineseLabels() ? u8"视频删除失败。" : "Could not delete the video.";
        return;
    }
    if (action == "confirm") {
        const auto command = pending_; dismissOverlay();
        if (command.type == "import") values_["query-id"].clear();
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
    if (action == "recognition-result-dismiss" && page_ == "recognition") {
        recognition_result_.reset();
        recognition_scroll_ = 0;
        keyboard_focus_.clear();
        return;
    }
    if (action == "recognition-result-retry" && page_ == "recognition") {
        if (content_enabled_ && canRetryRecognition(state)) {
            const auto face_id = recognition_result_->reference_id;
            page(recognition_result_->verification ? "verification" : "liveness", state, true, face_id);
        }
        return;
    }
    if (action.rfind("recognition-verify:",0)==0 || action=="recognition-liveness") {
        const bool verify=action!="recognition-liveness";
        if (page_ != "recognition" || !content_enabled_) return;
        notice_.clear();
        if(verify) {
            const auto index=static_cast<size_t>(std::stoul(action.substr(19)));
            if(index>=state.captured_faces.size())return;
            page("verification", state, true, state.captured_faces[index].id);
        } else page("liveness", state, true);
        return;
    }
    if(action=="recognition-capture") {
        page("capture",state);return;
    }
    if(action=="recognition-prev" || action=="recognition-next") {
        reference_scroll_=std::clamp(reference_scroll_+(action=="recognition-next"?96:-96),0,reference_max_scroll_);return;
    }
    if (action.rfind("page:", 0) == 0) { page(action.substr(5), state); return; }
    if (action.rfind("browse:", 0) == 0) { browse(action.substr(7)); return; }
    if (action == "browser-import") {
        if (selected_photos_.empty()) return;
        values_["query-id"].clear();
        emit("import-photo", std::move(selected_photos_));
        dismissOverlay();
        return;
    }
    if (action == "browser-go") { browser_directory_ = values_["browser-path"]; readDirectory(); return; }
    if (action == "browser-up") { browser_directory_ = std::filesystem::path(browser_directory_).parent_path().string(); if (browser_directory_.empty()) browser_directory_ = "/"; readDirectory(); return; }
    if (action == "browser-prev") { browser_offset_ = std::max(0, browser_offset_ - browser_rows_); return; }
    if (action == "browser-next") { if (browser_offset_ + browser_rows_ < int(browser_entries_.size())) browser_offset_ += browser_rows_; return; }
    if (action.rfind("browser-row:", 0) == 0) {
        const auto& entry = browser_entries_.at(std::stoul(action.substr(12)));
        std::error_code error; const bool directory = entry.is_directory(error);
        if (error) { browser_entries_.clear(); browser_offset_ = 0; browser_error_ = "Cannot read file: " + error.message(); return; }
        if (directory) { browser_directory_ = entry.path().string(); readDirectory(); }
        else if (browser_target_ == "library-photo") {
            const auto path = entry.path().lexically_normal().string();
            auto selected = std::find(selected_photos_.begin(), selected_photos_.end(), path);
            if (selected != selected_photos_.end()) selected_photos_.erase(selected);
            else if (selected_photos_.size() < FaceWorkflow::localPhotoLimit) selected_photos_.push_back(path);
        } else { const auto target = browser_target_; values_[target] = entry.path().string(); dismissOverlay();
            if (target == "reference-photo") emit("image", {"reference", values_[target], "", "", "", ""});
            else if (target == "search-path") emit("image-search", {values_[target]});
            else if (target == "photo-a" || target == "photo-b") emit("preview-photo", {target == "photo-a" ? "first" : "second", values_[target]});
            else if (target == "feature-photo") { camera_menu_ = false; emit("image", {page_ == "detection" ? "detect" : page_ == "capture" ? "reference" : "enroll", values_[target], "", "", "", ""}); }
        }
        return;
    }
    if (detectionSettingsPage(page_, settings_tab_) &&
        (action.rfind(detection_limit_action, 0) == 0 || action == detection_contours_action ||
         action == "settings-defaults" || action == "settings-apply")) {
        if (!state.ready || state.busy || state.importing || settings_pending_) return;
        if (action == "settings-apply" && !settingsDirty(state)) return;
        notice_.clear();
        if (action.rfind(detection_limit_action, 0) == 0) {
            values_[detection_faces_field] = action.substr(detection_limit_action.size());
            return;
        }
    }
    if (action.rfind("toggle:", 0) == 0) {
        auto& value = values_[action.substr(7)]; value = value == "1" ? "0" : "1"; invalid_field_.clear();
        if (page_ == "recognition" || action == "toggle:setting:search_liveness") notice_.clear();
        if (page_ == "camera-settings") handle("settings-apply", state);
        return;
    }
    if (action.rfind("task:", 0) == 0) { selected_task_ = action.substr(5); return; }
    if (action == "search-single" || action == "search-multi") {
        const bool multi = action == "search-multi";
        auto& mode = values_["setting:search_multi"];
        auto& liveness = values_["setting:search_liveness"];
        if (multi == (mode == "1")) return;
        if (multi) search_single_liveness_ = liveness == "1";
        mode = multi ? "1" : "0";
        liveness = !multi && search_single_liveness_.value_or(true) ? "1" : "0";
        invalid_field_.clear();
        notice_.clear();
        return;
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
    if (action == "settings-defaults") {
        const bool search = page_ == "settings" && settings_tab_ == "search";
        for (const auto& f : settingsFields(DemoSettings{}))
            if ((settingVisible(f.key) || (search && f.key == "search_faces")) &&
                (f.key != "camera_default_device" || state.fixed_camera_device.empty()))
                values_["setting:" + f.key] = f.value;
        if (search) {
            search_single_liveness_.reset();
            notice_.clear();
            invalid_field_.clear();
        }
        if (page_ == "camera-settings" && settingsDirty(state)) handle("settings-apply", state);
        if (detectionSettingsPage(page_, settings_tab_))
            keyboard_focus_ = settingsDirty(state) ? "settings-apply" : std::string(detection_limit_action) + values_.at(detection_faces_field);
        return;
    }
    if (!state.ready) { notice_ = "The SDK is still loading. Please wait."; return; }
    if (action == "image-search" && trimText(values_["search-path"]).empty()) {
        invalid_field_ = "search-path"; notice_ = "Choose a photo or enter its path before searching."; return;
    }
    if (action == "image-search" || action == "cancel-image-search") { emit(action, action == "image-search" ? std::vector<std::string>{values_["search-path"]} : std::vector<std::string>{}); return; }
    if (action == "image:search") { values_["search-path"] = values_["photo-a"]; page("image-search", state); emit("image-search", {values_["search-path"]}); return; }
    if (action == "start-task") { handle("mode:" + selected_task_, state); return; }
    if (action == "enrollment-start") {
        if (enrollment_saving_) return;
        for (const char* key : {"enroll-id", "enroll-group", "enroll-tag"}) values_[key] = trimText(values_[key]);
        if (values_["enroll-id"].find_first_not_of(" \t\r\n") == std::string::npos) { invalid_field_ = focused_ = "enroll-id"; keyboard_focus_ = "field:enroll-id"; cursor_ = 0; notice_ = "Enter a face ID before confirming enrollment."; return; }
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
    else if (action.rfind("image:", 0) == 0) {
        if (action == "image:compare" && (!content_enabled_ || !comparisonReady(state))) return;
        emit("image", {action.substr(6), values_["photo-a"], values_["photo-b"], "", "", ""});
    }
    else if (action == "gallery-load") {
        clearLibrarySelection();
        library_scroll_=0;library_clear_pending_=true;library_more_pending_=false;
        for (const char* key : {"query-id", "query-group", "query-tag"}) values_[key] = trimText(values_[key]);
        emit("gallery", {"0", values_["query-id"], "", ""});
    } else if (action == "reference") { emit("reference", {values_["selected-id"]}); if (!page_history_.empty() && page_history_.back() == "verification") back(state); }
    else if (action == "metadata") {
        if (!content_enabled_ || metadata_pending_) return;
        values_["selected-group"] = trimText(values_["selected-group"]); values_["selected-tag"] = trimText(values_["selected-tag"]);
        for(const char* name:{"selected-group","selected-tag"})if(values_[name].size()>HIFACE_SEARCH_MAX_TEXT_BYTES){notice_="Metadata must be at most 1024 UTF-8 bytes.";invalid_field_=name;return;}
        metadata_pending_=true;metadata_attempt_=state.metadata_attempt;
        emit("metadata", {values_["selected-id"], values_["selected-group"], values_["selected-tag"]});
    }
    else if (action == "delete") confirm({"delete", {values_["selected-id"]}, {}}, "Delete this face?", "Face ID: " + values_["selected-id"] + ". This entry will be removed from the library.");
    else if (action == "import-demo" || action == "import-demo-images") {
        library_menu_ = false;
        const bool images = action == "import-demo-images";
        const bool zh = chineseLabels();
        confirm({"import", {images ? "" : state.demo_features, images ? "images" : "features"}, {}},
                images ? (zh ? u8"导入网络人脸图" : "Import Online Face Photos")
                       : (zh ? u8"导入人脸特征编码" : "Import Face Feature Encodings"),
                images ? (zh ? u8"联网下载 200 张图片，在本机提取最大人脸。覆盖相同 ID，跳过失败图片，停止后保留已保存记录。"
                             : "Download 200 images and extract the largest face locally. Replace matching IDs, skip failed images and keep saved records if stopped.")
                       : (zh ? u8"离线导入 1 万条内置人脸特征编码，覆盖相同 ID。停止后保留已保存记录。"
                             : "Import 10,000 face feature encodings offline. Replace matching IDs and keep saved records if stopped."));
    }
    else if (action == "settings-apply") {
        if (!content_enabled_ || settings_pending_) return;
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
    if (!canShowAccessNotice()) return;
    if (field != focused_) return;
    for (const auto& control : controls_) if (control.field == field && control.enabled) { edit(text_value, field); return; }
}
std::string DemoUi::selectedText() const { const auto it = values_.find(focused_); return select_all_ && it != values_.end() ? it->second : ""; }
void DemoUi::click(int x, int y, const ViewState& state) {
    if (!canShowAccessNotice()) {
        if (access_notice_ok_.contains(x, y)) access_notice_code_ = 0;
        return;
    }
    pointer(x, y);
    library_drag_active_=false;
    sdk_settings_drag_y_ = -1;
    try {
        for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) if (it->bounds.contains(x, y)) {
            if (!it->enabled) return;
            if (it->action.rfind("soft:", 0) == 0) { const auto action = it->action; softKeyboardKey(action, state); return; }
            keyboard_focus_ = it->id(); select_all_ = false;
            if (it->action == "camera-zoom") {
                camera_zoom_drag_ = true;
                focused_.clear();
                moveCameraZoom(x);
                return;
            }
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
            else {
                focused_.clear();
                if (it->action != "image-photo" || !selectImageFaceAt(it->bounds, x, y, state))
                    handle(it->action, state);
            }
            return;
        }
        if (soft_keyboard_open_) { softKeyboardKey("soft:done", state); return; }
        if(page_=="gallery" && library_area_.contains(x,y) && !metadata_dialog_ && !confirming_ && !browsing_ && !state.importing){library_drag_active_=true;library_drag_y_=y;}
        if (page_ == "camera-settings" && settings_max_scroll_ && settings_viewport_.contains(x, y) && !confirming_ && !error_details_)
            sdk_settings_drag_y_ = y;
        focused_.clear(); keyboard_focus_.clear(); select_all_ = false;
    } catch (const DemoError& error) { notice_ = error.message; }
    catch (const std::exception& error) { notice_ = error.what(); }
}
bool DemoUi::defersClick(int x, int y) const {
    if (!canShowAccessNotice()) return false;
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if (it->enabled && it->bounds.contains(x, y)) {
            return it->action.rfind("recognition-verify:", 0) == 0;
        }
    }
    return false;
}
const Control* DemoUi::navigationControlAt(int x, int y) const {
    for (auto it = controls_.rbegin(); it != controls_.rend(); ++it) {
        if (it->bounds.contains(x, y)) {
            if (it->enabled && (it->action == "back" || it->action == "go-home" || it->action == "error-back")) return &*it;
            break;
        }
    }
    return nullptr;
}
bool DemoUi::beginNavigationPress(int x, int y) {
    if (!canShowAccessNotice()) return false;
    cancelNavigationPress();
    const auto* control = navigationControlAt(x, y);
    if (!control) return false;
    navigation_press_ = control->action;
    return true;
}
void DemoUi::finishNavigationPress(int x, int y, const ViewState& state) {
    if (navigation_press_.empty()) return;
    const auto* control = navigationControlAt(x, y);
    const bool activate = control && control->action == navigation_press_;
    cancelNavigationPress();
    if (activate) click(x, y, state);
}
void DemoUi::beginDeferredClick(int x) {
    if (page_ != "recognition") return;
    reference_drag_active_ = true;
    reference_drag_origin_x_ = x;
    reference_drag_origin_scroll_ = reference_scroll_;
}
void DemoUi::longPress(int x, int y, const ViewState& state) {
    if (!canShowAccessNotice()) return;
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
    if (page_ == "images" && notice_.empty() && comparisonResultAvailable(state))
        return "Similarity " + number(*state.comparison_similarity * 100, 2) + "%";
    return {};
}
void DemoUi::key(Key key_value, const std::string& value, bool shift, const ViewState& state) {
    if (!canShowAccessNotice()) {
        if (key_value == Key::Enter || key_value == Key::Escape) access_notice_code_ = 0;
        return;
    }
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
        if (detectionSettingsPage(page_, settings_tab_) && settings_pending_) return;
        if (uvc_settings_open_) { handleUvcSettings("uvc-settings-cancel", state); return; }
        if (error_details_ || (!state.ready && state.failed && !startup_home_)) { handle("error-back", state); return; }
        if (metadata_pending_) return;
        if (enrolling_ && enrollment_saving_) return;
        if (result_dialog_) { handle("result-close", state); return; }
        if (confirming_ || browsing_ || enrolling_ || metadata_dialog_) handle("cancel", state);
        else if (page_ == "image-search" && state.photo_search_busy) { focused_.clear(); keyboard_focus_.clear(); emit("cancel-image-search"); }
        else if (!focused_.empty()) { focused_.clear(); keyboard_focus_.clear(); select_all_ = false; }
        else handle("back", state);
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
    if (page_ == "home" && !confirming_ && !browsing_ && !error_details_ && state.canOpenFeature() &&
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
        home_scroll_=layout.reveal(current,home_scroll_);return;
    }
    if(key_value==Key::HomePage && !confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_ && !error_details_ && state.ready) {
        handle("go-home",state);return;
    }
    if(!confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_ && !error_details_ && state.ready && !state.importing) {
        if (key_value == Key::OpenPhoto && (!state.busy || state.photo_search_busy ||
                                           (page_ == "images" && comparisonProcessing(state)))) {
            if(page_=="image-search")browse("search-path");else if(page_=="images")browse(keyboard_focus_=="browse:photo-b" || (state.image_first && !state.image_second)?"photo-b":"photo-a");
            else if(page_=="detection" || page_=="capture" || page_=="enrollment")browse("feature-photo");return;
        }
        if(key_value==Key::Refresh && !state.busy) {
            if(page_=="gallery")handle("library-refresh",state);
            else if(page_=="image-search" && !values_["search-path"].empty())handle("image-search",state);return;
        }
        if(key_value==Key::Copy && focused_.empty()) { handle("copy-result",state); return; }
    }
    if (key_value >= Key::Page1 && key_value <= Key::Page5) {
        if (!state.ready || error_details_) return;
        if (!confirming_ && !browsing_ && !enrolling_ && !result_dialog_ && !metadata_dialog_ && !uvc_settings_open_) { const char* pages[] = {"camera", "images", "capture", "camera-settings", "image-search"}; page(pages[int(key_value) - int(Key::Page1)], state); }
        return;
    }
    if (page_ == "camera-settings" && keyboard_focus_ == "camera-zoom" && !confirming_ &&
        (key_value == Key::Left || key_value == Key::Right || key_value == Key::Home || key_value == Key::End)) {
        if (state.busy || settings_pending_) return;
        auto& value = values_.at("setting:camera_zoom_percent");
        const int current = std::stoi(value);
        int next = current;
        if (key_value == Key::Home) next = demo_zoom::minimum;
        else if (key_value == Key::End) next = demo_zoom::maximum;
        else next = std::clamp(current + (key_value == Key::Left ? -5 : 5), demo_zoom::minimum, demo_zoom::maximum);
        if (next != current) {
            value = std::to_string(next);
            handle("settings-apply", state);
        }
        return;
    }
    const bool search_scroll_key = page_ == "settings" && settings_tab_ == "search" && focused_.empty() &&
        (key_value == Key::Up || key_value == Key::Down || key_value == Key::Home || key_value == Key::End);
    if (settingsPage(page_) && !confirming_ && (key_value == Key::PreviousPage || key_value == Key::NextPage || search_scroll_key)) {
        settings_scroll_ = key_value == Key::Home ? 0 : key_value == Key::End ? settings_max_scroll_ :
            std::clamp(settings_scroll_ + (key_value == Key::PreviousPage || key_value == Key::Up ? -160 : 160), 0, settings_max_scroll_);
        focused_.clear(); keyboard_focus_.clear(); return;
    }
    if (detectionSettingsPage(page_, settings_tab_) && !confirming_ && !error_details_ &&
        state.ready && !state.busy && !state.importing && !settings_pending_) {
        const auto& selected = values_.at(detection_faces_field);
        if (key_value == Key::Tab) {
            std::vector<std::string> order{"back"};
            if (!embeddedDisplay()) order.push_back("go-home");
            order.push_back(std::string(detection_limit_action) + selected);
            order.push_back(detection_contours_action);
            if (state.failed) order.push_back("error-details");
            const DemoSettings defaults;
            if (selected != std::to_string(defaults.detection_faces) || (values_.at("setting:detailed") == "1") != defaults.detailed)
                order.push_back("settings-defaults");
            if (settingsDirty(state)) order.push_back("settings-apply");
            const auto current = std::find(order.begin(), order.end(), keyboard_focus_);
            const auto index = current == order.end() ? (shift ? order.size() - 1 : 0) :
                               (current - order.begin() + (shift ? order.size() - 1 : 1)) % order.size();
            keyboard_focus_ = order[index];
            return;
        }
        if (keyboard_focus_.rfind(detection_limit_action, 0) == 0 &&
            (key_value == Key::Left || key_value == Key::Right || key_value == Key::Up || key_value == Key::Down)) {
            const int delta = key_value == Key::Left ? -1 : key_value == Key::Right ? 1 :
                              key_value == Key::Up ? -detection_limit_columns : detection_limit_columns;
            const int next = std::clamp(std::stoi(selected) + delta, 1, int(HIFACE_MAX_FACES));
            keyboard_focus_ = std::string(detection_limit_action) + std::to_string(next);
            handle(keyboard_focus_, state);
            return;
        }
    }
    if (key_value == Key::Tab) {
        std::vector<const Control*> active; for (const auto& c : controls_) if (c.enabled) active.push_back(&c);
        if (active.empty()) return;
        auto it = std::find_if(active.begin(), active.end(), [&](const Control* c) { return c->id() == keyboard_focus_; });
        const size_t index = it == active.end() ? shift ? active.size() - 1 : 0 : (it - active.begin() + (shift ? active.size() - 1 : 1)) % active.size();
        keyboard_focus_ = active[index]->id(); focused_ = active[index]->field; cursor_ = values_[focused_].size(); select_all_ = false;
        if (page_ == "recognition") {
            const auto bounds = active[index]->bounds;
            const int top = recognition_viewport_.y, bottom = top + recognition_viewport_.h;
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
    if(page_=="gallery") {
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
        if (key_value == Key::PreviousPage || key_value == Key::NextPage) { selectImageFace(selected_image_face_ + (key_value == Key::PreviousPage ? -image_face_page_size_ : image_face_page_size_),state); return; }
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
    const bool multi = browser_target_ == "library-photo";
    const bool zh = chineseLabels();
    controls_.clear(); const int w = std::min(760, scene_.width - 80), h = std::min(548, scene_.height - 80), x = (scene_.width - w) / 2, y = (scene_.height - h) / 2;
    scene_.box({0, 0, scene_.width, scene_.height}, 0x253342); card({x, y, w, h});
    text(x + 22, y + 34,
        zh ? u8"选择图片" : (multi ? "Choose photos" : "Choose a photo"), ink, w - 44, Font::Title);
    field({x + 22, y + 58, w - 218, 56}, "browser-path", "Directory", browser_directory_);
    button({x + w - 184, y + 79, 74, 34}, "Open", "browser-go"); button({x + w - 100, y + 79, 78, 34}, "Parent", "browser-up");
    const int row_y = y + 136, rh = 34;
    browser_rows_=std::clamp((h-230)/rh,1,8);
    for (int i = 0; i < browser_rows_ && browser_offset_ + i < int(browser_entries_.size()); ++i) {
        const int index = browser_offset_ + i; const auto& e = browser_entries_[index]; std::error_code error; const bool dir = e.is_directory(error);
        const Rect r{x + 22, row_y + i * rh, w - 44, rh - 2}; scene_.box(r, r.contains(pointer_x_, pointer_y_) ? tint : i % 2 ? 0xf7f9fa : surface, 4);
        const bool item = multi && !dir;
        const bool checked = item && std::find(selected_photos_.begin(), selected_photos_.end(),
            e.path().lexically_normal().string()) != selected_photos_.end();
        const bool enabled = !item || checked || selected_photos_.size() < FaceWorkflow::localPhotoLimit;
        if (item) {
            scene_.box({r.x + 10, r.y + 7, 18, 18}, checked ? accent : muted, 4);
            if (checked) {
                scene_.line(r.x + 14, r.y + 16, r.x + 18, r.y + 20, surface, 2);
                scene_.line(r.x + 18, r.y + 20, r.x + 25, r.y + 12, surface, 2);
            } else scene_.box({r.x + 11, r.y + 8, 16, 16}, surface, 3);
        }
        const int inset = item ? 38 : 12;
        text(r.x + inset, r.y + 21, e.path().filename().string() + (dir ? "/" : ""),
             !enabled ? muted : (dir || checked ? accent : ink), r.w - inset - 12);
        if (keyboard_focus_ == "browser-row:" + std::to_string(index)) scene_.box({r.x, r.y + r.h - 2, r.w, 2}, accent);
        controls_.push_back({r, "browser-row:" + std::to_string(index), "", enabled});
    }
    if (!browser_error_.empty()) {
        scene_.box({x+22,row_y,w-44,116},0xffeeeb,8);
        wrap(x+36,row_y+27,browser_error_,danger,w-72,3);
        text(x+36,row_y+96,"Change the directory above or use Parent to go back.",muted,w-72,Font::Small);
    } else if (browser_entries_.empty()) {
        text(x + 32, row_y + 30, "No matching files in this folder", ink, w - 64);
        wrap(x+32,row_y+62,
            "Supported photos: JPEG, PNG, BMP and PPM.",muted,w-64,2,Font::Small);
    }
    const int bottom = y + h - 94;
    button({x + 22, bottom, 90, 30}, "Previous", "browser-prev", 0, browser_offset_ > 0); button({x + 120, bottom, 78, 30}, "Next", "browser-next", 0, browser_offset_ + browser_rows_ < int(browser_entries_.size()));
    if (multi) {
        const auto count = std::to_string(selected_photos_.size()) + " / " + std::to_string(FaceWorkflow::localPhotoLimit);
        text(x + 220, bottom + 20, count, muted, w - 240, Font::Small);
        button({x + w - 224, y + h - 48, 102, 34}, zh ? u8"导入" : "Import", "browser-import", 1, !selected_photos_.empty());
    } else text(x + 220, bottom + 20, std::to_string(browser_entries_.size()) + " items", muted, w - 250, Font::Small);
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
bool DemoUi::showAccessNotice(int code) {
    if (!canShowAccessNotice()) return false;
    if (!isAccessToast(code) && code != 1605 && code != 1608 && code != 1609) return false;
    cancelNavigationPress();
    access_notice_code_ = code;
    return true;
}
void DemoUi::drawAccessNotice() {
    if (!access_notice_code_) return;
    const char* locale = std::setlocale(LC_CTYPE, nullptr);
    const bool zh = locale && std::string_view(locale).rfind("zh", 0) == 0;
    const int w = scene_.width, h = scene_.height;
    if (isAccessToast(access_notice_code_)) {
        const char* message = access_notice_code_ == HIFACE_ACCESS_NOTICE_UPGRADE
            ? (zh ? "SDK版本需要升级" : "The SDK needs an update.")
            : (zh ? "授权已到期，请联系HelloFace" : "Your license has expired. Please contact HelloFace.");
        const int width = std::min(w - 16, measure_(message, Font::Body) + 32);
        const int x = (w - width) / 2;
        const auto lines = wrappedLines(message, width - 32, 3, Font::Body);
        const int height = 21 + 19 * static_cast<int>(lines.size());
        scene_.box({x, h - 36 - height, width, height}, dark, 8);
        int y = h - 10 - height;
        for (const auto& line : lines) {
            text(x + 16, y, line, 0xffffff, width - 32, Font::Body, true);
            y += 19;
        }
        return;
    }
    controls_.clear();
    const int width = std::min(w - 32, 480), x = (w - width) / 2, y = (h - 152) / 2;
    card({x, y, width, 152});
    const char* message = access_notice_code_ == 1605
        ? (zh ? "SDK 已到期，请联系HelloFace SDK（1605）" : "The SDK has expired. Please contact HelloFace SDK. (1605)")
        : access_notice_code_ == 1608
        ? (zh ? "设备时间异常，请校准。如仍有问题，请联系HelloFace SDK（1608）" : "Correct the device time. If the issue persists, please contact HelloFace SDK. (1608)")
        : (zh ? "当前操作不可用，请联系HelloFace SDK（1609）" : "This operation is unavailable. Please contact HelloFace SDK. (1609)");
    wrap(x + 20, y + 45, message, ink, width - 40, 3, Font::Body);
    access_notice_ok_ = {x + width - 120, y + 92, 100, 38};
    button(access_notice_ok_, zh ? "确定" : "OK", "access-dismiss", 1, true);
}
void DemoUi::modal(const ViewState& state) {
    if (uvc_settings_open_) { uvcSettingsDialog(state); return; }
    if (browsing_) { browser(); return; }
    if (metadata_dialog_) {
        controls_.clear();
        const int w = std::min(520, scene_.width - 32), h = 326, x = (scene_.width - w) / 2, y = (scene_.height - h) / 2;
        const int left = x + 16, right = x + w - 16, width = right - left;
        scene_.box({0, 0, scene_.width, scene_.height}, home_colors::canvas);
        card({x, y, w, h});
        text(left, y + 35, "Edit face", ink, width, Font::LargeBold);
        scene_.box({left, y + 49, width, 56}, tint, 8);
        text(left + 10, y + 68, "Face ID", accent, width - 110, Font::Small);
        text(left + 10, y + 90, values_["selected-id"], ink, width - 110, Font::Body);
        button({right - 92, y + 59, 82, 36}, copied_ ? "Copied" : "Copy ID", "copy-face-id", copied_ ? 2 : 0, true, Font::Small);
        const bool enabled = !metadata_pending_ && !state.busy;
        field({left, y + 119, width, 56}, "selected-group", "Group", "", enabled);
        field({left, y + 181, width, 56}, "selected-tag", "Tag", "", enabled);
        if (!notice_.empty() || metadata_error_)
            wrap(left, y + 256, !notice_.empty() ? notice_ : state.failed ? errorPresentation(state).summary : friendly(state.status),
                 danger, width, 2, Font::Small);
        const int action_width = std::min(132, (width - 8) / 2);
        button({left, y + h - 49, action_width, 38}, "Cancel", "cancel", 0, enabled);
        button({right - action_width, y + h - 49, action_width, 38}, metadata_pending_ ? "Saving..." : "Save changes", "metadata", 1, enabled);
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
    text(x + 24, y + 38, enrolling_ ? state.pending_capture_kind == 'C' ? "Use this face photo?" : "Enroll a face" : confirm_title_, ink, w - 48, Font::Title);
    if (enrolling_) {
        picture({x + 24, y + 64, 128, 128}, state.aligned_preview.get(), nullptr, !state.image_first && state.settings.mirror, {});
        const bool editable=!enrollment_saving_ && !state.busy;
        field({x + 176, y + 68, w - 200, 56}, "enroll-id", "Face ID (required)","",editable);
        if (state.pending_capture_kind != 'C') {
            field({x + 176, y + 140, (w - 212) / 2, 56}, "enroll-group", "Group","",editable);
            field({x + 188 + (w - 212) / 2, y + 140, (w - 212) / 2, 56}, "enroll-tag", "Tag","",editable);
        }
        wrap(x + 24, y + 242, !notice_.empty() ? notice_ : state.failed ? errorPresentation(state).summary : state.pending_capture_kind == 'C' ? "Enter a Face ID to save this capture. Saving an existing ID updates its reference." : "Review this capture before saving. Saving replaces the record with this Face ID.",
             !notice_.empty() || state.failed ? danger : muted, w - 48, 3, Font::Small);
        button({x + 146, y + h - 62, 108, 38}, state.image_first ? "Choose again" : "Retake", "enrollment-retake", 0, content_enabled_ && !enrollment_saving_);
        button({x + w - 224, y + h - 62, 200, 38}, enrollment_saving_ ? "Saving..." : state.pending_capture_kind == 'C' ? "Done" : "Confirm and save", "enrollment-start", 1, content_enabled_ && state.pending_enrollment && !enrollment_saving_);
    } else {
        wrap(x + 24, y + (pending_.type == "video-actions" ? 66 : 82), confirm_message_, muted, w - 48, 5);
        if (pending_.type == "video-actions") {
            const bool zh = chineseLabels();
            const bool stack = w < 340;
            const int width = stack ? w - 48 : (w - 64) / 3;
            const auto slot = [&](int index) {
                return Rect{x + 24 + (stack ? 0 : index * (width + 8)), y + h - 60 - (stack ? (2 - index) * 44 : 0), width, 38};
            };
            button(slot(0), zh ? u8"删除" : "Delete", "delete-video", 3, !state.busy);
            button(slot(1), zh ? u8"预览" : "Preview", "open-video", 1, !state.busy);
            button(slot(2), zh ? u8"分享" : "Share", "share-video", 0, !state.busy);
            return;
        }
        button({x + w - 184, y + h - 62, 160, 38}, pending_.type == "ui-quit" ? "Exit" : pending_.type == "delete" ? "Delete" : "Confirm", "confirm",
            pending_.type == "delete" || pending_.type == "delete-captured-reference" ? 3 : 1, !state.busy);
    }
    button({x + 24, y + h - 62, 108, 38}, "Cancel", "cancel", 0, !enrolling_ || !enrollment_saving_ && !state.busy);
}
const Scene& DemoUi::render(const ViewState& state, int width, int height) {
    if (!embeddedDisplay() && page_ == RgbIrSearchPage::route) {
        page_ = "home";
        page_history_.clear();
    }
    scene_.draws.clear();
    scene_.width = width;
    scene_.height = height;
    scene_.clip = {0, 0, width, height};
    controls_.clear();
    image_result_area_ = {};
    library_area_ = {};
    settings_viewport_ = {};
    content_enabled_ = state.ready && !state.busy && !state.importing;
    if ((!state.ready && state.failed && !startup_home_) || error_details_) { startupFailure(state); drawAccessNotice(); return scene_; }
    if (state.ready && !initialized_) {
        initialized_ = true;
        values_["device"] = observed_device_ = state.device;
        resetDraft(state.settings);
        for (const auto& field : settingsFields(state.settings))
            if (faceFlowField(field.key, true) || faceFlowField(field.key, false))
                values_[recognitionKey(field.key.c_str())] = field.value;
        for (const auto& keys : {verification_fields, liveness_fields}) {
            values_[recognitionKey(keys.action_liveness)] = values_.at(recognitionKey(keys.actions)).empty() ? "0" : "1";
            values_[recognitionKey(keys.record_video)] = "0";
        }
        const char* start_search = std::getenv("HIFACE_START_SEARCH");
        const std::string_view start_mode = start_search ? start_search : "";
        const bool dual_camera = embeddedDisplay() && start_mode == "rgbir" && state.rgbir_available;
        if (start_mode == "1" || dual_camera) {
            // Start either mode here exactly once. A second page command would
            // stop and reopen the ISP while its 3A engine is still starting.
            page_ = dual_camera ? RgbIrSearchPage::route : "camera";
            if (!dual_camera) selected_task_ = "S";
            page_history_ = {"home"};
            emit("page", {page_});
        }
    }
    if (state.ready && !state.busy && observed_device_ != state.device) {
        const bool editing_draft = focused_ == "device" && values_["device"] != observed_device_;
        observed_device_ = state.device;
        if (!editing_draft) values_["device"] = state.device;
    }

    // Keep drafts and dialogs until the worker acknowledges their own save attempt.
    if (settings_pending_ && state.settings_attempt > settings_attempt_ && !state.busy) {
        settings_pending_ = false;
        if (!state.failed) {
            resetDraft(state.settings);
            if (page_ == "settings") back(state);
        } else if (uvc_settings_open_ && uvc_settings_tab_ == UvcSettingsTab::display) notice_ = state.status;
    }
    if (uvc_settings_pending_ && state.rgbir_settings_attempt > uvc_settings_attempt_ && !state.busy) {
        uvc_settings_pending_ = false;
        if (state.rgbir_settings_error.empty()) dismissOverlay();
        else notice_ = state.rgbir_settings_error;
    }
    if (metadata_pending_ && state.metadata_attempt > metadata_attempt_ && !state.busy) {
        metadata_pending_ = false;
        metadata_error_ = state.failed;
        if (!state.failed) {
            dismissOverlay();
            clearLibrarySelection();
        }
    }

    // A new capture generation opens the confirmation once, even when frames keep arriving.
    if ((page_ == "enrollment" || page_ == "capture" || page_ == "recognition") && state.pending_enrollment && state.enrollment_generation != enrollment_generation_) {
        enrollment_generation_ = state.enrollment_generation;
        beginOverlay();
        enrolling_ = true;
        enrollment_saving_ = false;
        values_["enroll-id"].clear(); values_["enroll-group"].clear(); values_["enroll-tag"].clear();
        focused_ = "enroll-id"; keyboard_focus_ = "field:enroll-id"; cursor_ = values_[focused_].size();
    }
    if (enrolling_ && !state.pending_enrollment && !state.busy) dismissOverlay();
    if (enrollment_saving_ && state.enrollment_attempt > enrollment_attempt_ && !state.busy) enrollment_saving_ = false;
    if (state.saved_capture_generation != saved_capture_generation_) {
        saved_capture_generation_ = state.saved_capture_generation;
        const bool saved_reference = page_ == "capture" && state.saved_capture_kind == 'C';
        const bool saved_enrollment = page_ == "enrollment" && state.saved_capture_kind == 'E';
        if (saved_reference || saved_enrollment) {
            dismissOverlay();
            back(state);
        }
    }
    if (cameraPage(page_) && state.flow_result_pending && state.flow_result_generation > flow_result_generation_) {
        if (faceFlowCamera(page_)) {
            if (showFaceFlowResult(state, faceFlowResult(state))) {
                flow_result_generation_ = state.flow_result_generation;
                if (!state.failed && state.flow_result_passed && state.recognition_result && state.recognition_result->video) {
                    const auto& file = *state.recognition_result->video;
                    if (file.empty()) notice_ = chineseLabels() ? u8"视频保存失败。" : "Could not save the video.";
                    else {
                        confirm({"video-actions", {file}, {}}, chineseLabels() ? u8"录制视频" : "Record video",
                            chineseLabels() ? u8"视频已录制，请选择操作" : "Video recorded. Choose an action.");
                        keyboard_focus_ = "open-video";
                    }
                }
            }
        } else {
            flow_result_generation_ = state.flow_result_generation;
            beginOverlay(); result_dialog_ = true;
        }
    }
    const Rect bounds{0, 0, width, height};
    if (page_ == "home") home(state, bounds);
    else if (page_ == "recognition") recognition(state, bounds);
    else if (page_ == RgbIrSearchPage::route) uvcCameraFaceSearch(state, bounds);
    else if (cameraPage(page_)) camera(state, bounds);
    else if (detectionSettingsPage(page_, settings_tab_)) detectionSettings(state, bounds);
    else if (page_ == "settings") searchSettings(state, bounds);
    else if (page_ == "images") photos(state, bounds);
    else if (page_ == "image-search") imageSearch(state, bounds);
    else if (page_ == "camera-settings") sdkSettings(state, bounds);
    else {
        scene_.box(bounds, background);
        const auto* feature = demoPage(page_);
        const int header = pageHeader(state, feature ? feature->title : "HelloFace SDK");
        const int body_width = width - 48;
        if (page_ == "gallery") library(state, {24, header + 12, body_width, height - header - 24});
        else if (page_ == "references") {
            references(state, {24, header + 44, body_width, height - header - 142});
            if (state.failed || !notice_.empty())
                wrap(24, height - 52, state.failed ? errorPresentation(state).summary : friendly(notice_),
                     danger, body_width - (state.failed ? 96 : 0), 2, Font::Small);
            if (state.failed) button({width - 112, height - 66, 88, 36}, "Details", "error-details", 0);
        }
    }
    modal(state);
    softKeyboard();
    drawAccessNotice();
    return scene_;
}
void DemoUi::pageForSmoke(unsigned index) {
    page_ = index<smokePageCount(embeddedDisplay())?smoke_pages[index]:"home"; camera_menu_ = false;
    verification_face_id_.clear();
    page_history_ = page_ == "home" ? std::vector<std::string>{} : homePage(page_,embeddedDisplay()) ? std::vector<std::string>{"home"} :
        page_ == "capture" || page_ == "verification" || page_ == "liveness" || page_ == "references" ? std::vector<std::string>{"home", "recognition"} : std::vector<std::string>{"home", "camera"};
    settings_scroll_ = 0;
    if (page_ == "settings") { settings_tab_ = "search"; search_reveal_field_.clear(); }
    if (cameraPage(page_)) selected_task_ = std::string(1, demoPage(page_)->camera_mode);
}
}
