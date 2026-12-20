#include "page.h"
#include "ui.h"
#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace hiface_linux_demo {
namespace {
constexpr uint32_t background = 0x09292d, preview_color = 0x0e1522;

const char* infraredModeCaption() {
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(variable);
        if (!value || !*value) continue;
        const std::string_view language = value;
        if (language == "zh" || language.substr(0, 3) == "zh_" || language.substr(0, 3) == "zh-")
            return u8"1:N | 红外活体开启";
        break;
    }
    return "1:N | IR liveness on";
}
}

void DemoUi::uvcCameraFaceSearch(const ViewState& state, Rect bounds) {
    scene_.box(bounds, background);
    const int result_height = search_result_height + search_control_gap + search_button_height + search_bottom_padding;
    const Rect preview{bounds.x, bounds.y, bounds.w,
        std::max(0, bounds.h - result_height)};
    const Rect panel{bounds.x, preview.y + preview.h, bounds.w, search_result_height};
    const auto* live = state.rgbir.get();
    const bool configured = state.rgbir_settings.hasDevices();
    const bool running = live && live->running;
    const bool show_results = !state.busy && state.rgbir_available && running && !live->waiting_to_reopen &&
        state.rgbir_settings_error.empty();

    if (preview.w > 0 && preview.h > 0) {
        const auto has_frame = [](const CameraFrame* frame) {
            return frame && frame->width > 0 && frame->height > 0 && !frame->rgba.empty();
        };
        if (live && has_frame(live->rgb.get())) {
            const auto& color = *live->rgb;
            // Both images are upright. Analysis may run at half the preview resolution.
            const bool aligned = show_results && live->boxes && live->analysis_width && live->analysis_height &&
                int64_t(color.width) * live->analysis_height == int64_t(color.height) * live->analysis_width;
            static const std::vector<Box> empty;
            picture(preview, nullptr, &color, false, aligned ? *live->boxes : empty, true, {},
                aligned ? double(color.width) / live->analysis_width : 1.0);
        } else {
            scene_.box(preview, preview_color);
            searchPlaceholder(preview, running ? "Waiting for paired cameras" : "No preview");
        }
    }

    navigationHeader("", canNavigate(state), false, {{"Settings", "uvc-settings", 90, content_enabled_}});

    const auto* mode = infraredModeCaption();
    if (show_results && live->scores.available()) {
        const auto& settings = state.rgbir_settings;
        drawSearchScores(panel, mode, live->scores, settings.similarity, settings.ir_threshold, Font::Title);
    } else {
        const bool failed = !state.rgbir_settings_error.empty() || (live && !running);
        const std::string summary = !state.rgbir_available ? "Dual-camera search unavailable"
            : !state.rgbir_settings_error.empty() ? state.rgbir_settings_error
            : state.busy ? "Preparing search..." : live ? live->guidance :
            configured ? "Ready to start search" : "Select both cameras in Settings";
        drawSearchResults(panel, mode, summary, failed, Font::Title);
    }

    constexpr int inset = 12, gap = 6;
    const int action_y = panel.y + panel.h + search_control_gap;
    const int action_w = (bounds.w - inset * 2 - gap) / 2;
    const char* label = running ? "Stop search" : live ? "Retry search" : "Start search";
    button({bounds.x + inset, action_y, action_w, search_button_height}, label, "uvc-toggle", 1,
        content_enabled_ && state.rgbir_available && (running || configured));
    button({bounds.x + inset + action_w + gap, action_y, bounds.w - inset * 2 - action_w - gap, search_button_height},
        "Face library", "page:gallery", 0, content_enabled_);
}
}
