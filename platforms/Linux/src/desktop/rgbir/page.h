#pragma once
#include "sdk_helpers.h"
#include "search_frame_image.h"
#include <memory>

namespace hiface_linux_demo {
struct CameraFrame;

// Published dual-camera display snapshot; newest preview frames advance independently of the completed
// analyzed pair.
//
// 已发布的双目展示快照，最新预览帧独立于已完成分析配对推进。
struct RgbIrView {
    std::shared_ptr<const SearchFrameImage> frame_image;
    bool running = true;
    bool idle = false; // The renderer can reduce paint cadence while the RGB preview remains live.
    std::string guidance = "Waiting...";
    CameraSearchScores scores;
    std::shared_ptr<const CameraFrame> rgb;
    uint64_t preview_sequence = 0, analysis_sequence = 0;
};

// Stable dual-camera route/title/help metadata shared by navigation and the dedicated search page.
//
// 导航与专用搜索页共用的稳定双目路由、标题及说明资料。
struct RgbIrSearchPage {
    static constexpr const char* route = "uvc-camera-face-search";
    static constexpr const char* title = "Dual-Camera Face Search";
    static constexpr const char* status = "Connect both cameras, then select their devices in Settings.";
};
}
