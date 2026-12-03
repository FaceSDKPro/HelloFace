#include "lighting.h"

namespace hiface_linux_demo {
const char* lightingBackend() noexcept { return "external"; }
const char* lightingCapabilities() noexcept { return R"({"lightingBackend":"external","lightingContract":"HIFACE-LIGHTING1:external"})"; }
// Ordinary desktop placeholder leaving camera illumination to the attached hardware; board builds select
// their own implementation.
//
// 由所连接硬件自行补光的普通桌面占位后端，板级构建选择自己的实现。
struct CameraLighting::Board {};
CameraLighting::CameraLighting() = default;
CameraLighting::~CameraLighting() = default;
void CameraLighting::bindCamera(const std::string&) {}
bool CameraLighting::setActive(bool) noexcept { return true; }

// Complete desktop placeholder type for the optional board-only infrared controller.
//
// 可选板级红外控制器在桌面端使用的完整占位类型。
struct InfraredLighting::Board {};
InfraredLighting::InfraredLighting(const std::string&) {}
InfraredLighting::~InfraredLighting() = default;
bool InfraredLighting::setActive(bool) noexcept { return false; }

// Complete desktop placeholder type for the optional board search-status lamps.
//
// 可选板级搜索状态灯在桌面端使用的完整占位类型。
struct SearchStatusLighting::Board {};
SearchStatusLighting::SearchStatusLighting() = default;
SearchStatusLighting::~SearchStatusLighting() = default;
void SearchStatusLighting::setColor(SearchLightColor) noexcept {}
}
