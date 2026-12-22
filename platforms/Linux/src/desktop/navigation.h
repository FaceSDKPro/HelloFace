#pragma once
#include "rgbir/page.h"
#include <string_view>
namespace hiface_linux_demo {
// Navigation route metadata and optional camera-mode key, separate from active SDK/session ownership.
//
// 导航路由资料及可选相机模式键，独立于活动 SDK/会话持有关系。
struct DemoPage {
    const char* route;
    const char* title;
    const char* description;
    char camera_mode;
    const char* description_zh = nullptr;
};
// Each feature owns a route; camera rendering and SDK lifetime stay shared.
//
// 每个功能拥有独立路由，相机绘制与 SDK 生命周期仍共用。
inline constexpr DemoPage demo_pages[] = {
    {"detection", "Live Detection",
     "Detect facial landmarks, contours, and head pose in real time. Face occlusion detection (Beta)", 'D',
     u8"实时检测人脸多个关键点、轮廓和头部姿态，人脸遮挡检测Beta中"},
    {"capture", "Face Capture", "Capture a face and save its feature", 'C'},
    {"verification", "1:1 Verification + Liveness", "Choose a Face ID for liveness and verification", 'V'},
    {"liveness", "Liveness Detection", "Passive liveness with optional actions", 'L'},
    {"camera", "Face Search", "RGB search and 1:N liveness checks", 'S'},
    {RgbIrSearchPage::route, RgbIrSearchPage::title, "RGB search and IR liveness checks", 0},
    {"images", "1:1 Photo Comparison", "Compare faces in two photos", 0},
    {"image-search", "Photo Search", "Search the library for faces in a photo", 0},
    {"camera-settings", "SDK Settings", "Choose camera resolution, mirroring and rotation", 0},
    {"enrollment", "Face enrollment", "Capture a face, review it and confirm enrollment", 'E'},
    {"gallery", "Face library", "Manage identities and import or export HF1 JSON", 0},
    {"settings", "Feature settings", "Adjust parameters, then apply to save", 0},
    {"references", "Select a Face ID", "Choose a reference saved by Face Capture", 0},
    {"recognition", "Face Recognition", "1:1 verification and liveness checks", 0},
};
// Recognition owns capture/verification/liveness; ordinary desktop omits RGB/IR.
inline constexpr int home_page_indices[] = {0, 13, 4, 5, 6, 7, 8};
inline constexpr int home_page_count = sizeof(home_page_indices) / sizeof(home_page_indices[0]);
inline int homePageCount(bool embedded) { return embedded ? home_page_count : home_page_count-1; }
inline const DemoPage& homePageAt(int index,bool embedded) { return demo_pages[home_page_indices[index+(!embedded && index>=3?1:0)]]; }
inline bool homePage(std::string_view route,bool embedded=true) {
    for (int i = 0; i < homePageCount(embedded); ++i) if (homePageAt(i,embedded).route == route) return true;
    return false;
}
inline const DemoPage* demoPage(std::string_view route) {
    for (const auto& page : demo_pages) if (page.route == route) return &page;
    return nullptr;
}
inline bool cameraPage(std::string_view route) {
    const auto* page = demoPage(route);
    return page && page->camera_mode;
}
inline bool pageAvailable(std::string_view route,bool embedded) {
    return demoPage(route) && (embedded || route!=RgbIrSearchPage::route);
}
inline constexpr const char* smoke_pages[] = {
    "camera", "images", "gallery", "settings", "image-search", "home",
    "detection", "capture", "verification", "liveness", "enrollment", "camera-settings", "references",
    "recognition",
    RgbIrSearchPage::route
};
inline constexpr unsigned smoke_page_count = sizeof(smoke_pages) / sizeof(smoke_pages[0]);
inline unsigned smokePageCount(bool embedded) { return smoke_page_count-(embedded?0:1); }
}
