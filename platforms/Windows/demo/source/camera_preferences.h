#pragma once
#include <array>
#include <filesystem>
#include <string>
namespace hiface_demo {
// Requested camera width/height pair, distinct from negotiated capture dimensions.
//
// 请求的相机宽/高对，与实际协商采集尺寸分离。
struct CameraSize { unsigned width, height; };
inline constexpr std::array<CameraSize, 3> camera_presets{{{640, 480}, {1280, 960}, {1440, 1080}}};
int cameraPresetIndex(unsigned width, unsigned height);

inline constexpr int default_camera_resolution = static_cast<int>(camera_presets.size());
inline bool isCameraPreset(int selection) { return selection >= 0 && selection < default_camera_resolution; }
// The feature default uses High for live search and Low for other camera features.
inline CameraSize cameraSizeForSelection(int preset, bool searching) {
    if (isCameraPreset(preset)) return camera_presets[preset];
    return camera_presets[searching ? 2 : 0];
}

// Persisted Demo camera choices. Resolution applies across features only after an explicit user
// override; saved device links still require availability checks.
//
// 持久化的 Demo 相机选择；仅用户明确覆盖后分辨率才跨功能沿用，保存的设备链接仍须检查可用性。
struct CameraPreferences {
    unsigned width = camera_presets.front().width, height = camera_presets.front().height;
    int rotation = 0;
    bool mirror = false;
    // Width and height can contain the last feature default. Only a user selection applies across pages.
    bool resolution_overridden = false;
    int zoom_percent = 100;
    std::string default_camera_link = {};
};
CameraPreferences loadCameraPreferences(const std::filesystem::path& file);
void saveCameraPreferences(const std::filesystem::path& file, const CameraPreferences& value);
}
