#include "camera_preferences.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <string>
#include <chrono>
#include <stdexcept>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
namespace hiface_demo {
int cameraPresetIndex(unsigned width, unsigned height) {
    for (std::size_t index = 0; index < camera_presets.size(); ++index) {
        const auto size = camera_presets[index];
        if (width == size.width && height == size.height) return static_cast<int>(index);
    }
    return -1;
}
namespace {
constexpr std::size_t max_camera_link = 2048;
constexpr char camera_preferences_header[] = "HiFace-camera-v4";
bool valid(const CameraPreferences& p) {
    return cameraPresetIndex(p.width, p.height) >= 0 && p.rotation >= 0 && p.rotation <= 270 && p.rotation % 90 == 0
        && p.zoom_percent > 0
        && p.default_camera_link.size() <= max_camera_link
        && p.default_camera_link.find_first_of("\r\n\0", 0, 3) == std::string::npos;
}
}
CameraPreferences loadCameraPreferences(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto size = input.tellg();
    if (size < 0 || size > static_cast<std::streamoff>(2 * max_camera_link + 128)) return {};
    input.seekg(0);
    std::string header;
    if (!std::getline(input, header)) return {};
    if (!header.empty() && header.back() == '\r') header.pop_back();
    if (header != camera_preferences_header) return {};
    CameraPreferences p;
    int mirror = 0, overridden = 0;
    if (!(input >> p.width >> p.height >> p.rotation >> mirror >> overridden
        >> p.zoom_percent >> std::quoted(p.default_camera_link))) return {};
    if ((mirror != 0 && mirror != 1) || (overridden != 0 && overridden != 1)) return {};
    if (!valid(p)) return {};
    p.zoom_percent = std::clamp(p.zoom_percent, 100, 200);
    input >> std::ws;
    if (!input.eof()) return {};
    p.mirror = mirror != 0;
    p.resolution_overridden = overridden != 0;
    return p;
}
void saveCameraPreferences(const std::filesystem::path& file, const CameraPreferences& p) {
    if (!valid(p)) throw std::runtime_error("Invalid camera preferences");
    auto temporary = file; temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    // Scope guard removing an uncommitted temporary camera-preferences file on exit.
    //
    // 作用域退出时清理未提交的相机偏好临时文件的守卫。
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); } } cleanup{temporary};
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    // One complete format, including the default zoom and an empty device link.
    output << camera_preferences_header << '\n' << p.width << ' ' << p.height << ' ' << p.rotation << ' '
        << p.mirror << ' ' << p.resolution_overridden << ' ' << std::clamp(p.zoom_percent, 100, 200) << ' '
        << std::quoted(p.default_camera_link) << '\n';
    output.close();
    if (!output) throw std::runtime_error("Cannot save camera preferences");
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace camera preferences");
#else
    std::filesystem::rename(temporary, file);
#endif
}
}
