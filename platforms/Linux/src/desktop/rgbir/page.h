#pragma once
#include "workflow.h"
#include <memory>

namespace hiface_linux_demo {
// Published dual-camera display snapshot; newest preview frames advance independently of the completed
// analyzed pair.
//
// 已发布的双目展示快照，最新预览帧独立于已完成分析配对推进。
struct RgbIrView {
    std::shared_ptr<const SearchFrameImage> frame_image;
    bool running = true;
    bool waiting_to_reopen = false; // Both streams are closed during the scheduled retry delay.
    bool idle = false; // The renderer can reduce paint cadence while the RGB preview remains live.
    std::string guidance = "Waiting...";
    CameraSearchScores scores;
    std::shared_ptr<const std::vector<Box>> boxes;
    uint32_t analysis_width = 0, analysis_height = 0;
    std::shared_ptr<const CameraFrame> rgb;
    uint64_t preview_sequence = 0, analysis_sequence = 0;
};

namespace rgbir {
struct Sample;
// Worker-only display state. Preview updates can expire a match even between analyzed pairs.
struct PairedOverlay {
    void update(RgbIrView& view, const Sample& sample, const SearchFeedback& feedback, int64_t now);
    void advance(RgbIrView& view, int64_t now);
    void clear(RgbIrView& view);
private:
    uint64_t source = 0, pair = 0;
    int64_t last_frame = -1, match_until = 0, result_until = 0, next_refresh = 0;
    uint32_t reason = 0;
    bool rejected = false;
    CameraSearchScores pending;
};
}

// Stable dual-camera route/title/help metadata shared by navigation and the dedicated search page.
//
// 导航与专用搜索页共用的稳定双目路由、标题及说明资料。
struct RgbIrSearchPage {
    static constexpr const char* route = "uvc-camera-face-search";
    static constexpr const char* title = "Dual-Camera Face Search";
    static constexpr const char* status = "Connect both cameras, then select their devices in Settings.";
};
}
