#pragma once
#include "types.h"
#include <windows.h>
#include <filesystem>
#include <string>

namespace hiface_demo {
int wheelDistance(int unit, int page, bool horizontal = false);
void checkHr(HRESULT status, const char* operation);
std::wstring widen(const std::string& utf8);
std::string utf8(const std::wstring& text);
std::filesystem::path executableDirectory();
std::filesystem::path demoDataDirectory();
void initializeLog(const char* application);
void writeLog(const std::string& message) noexcept;
std::filesystem::path logDirectory();
// Fitted imports use even dimensions within the limit; ordinary reads retain supported odd sizes.
//
// 适配导入使用上限内的偶数尺寸，普通读取保留已支持的奇数尺寸。
Image readImage(const std::filesystem::path& path, bool fit_to_sdk_limit = false, unsigned limit = HIFACE_MAX_IMAGE_DIMENSION);
// Decode bounded downloaded bytes in memory; imported images use Android's even <=1080px input.
Image readImageBytes(const std::vector<uint8_t>& encoded);
void writeImage(const std::filesystem::path& path, const Image& image);
// Read a bounded HF1 file; save by atomic replacement so a failed export keeps the old file.
//
// HF1 读入有长度限制；写出原子替换，失败时保留已有文件。
std::string readFeatureFile(const std::filesystem::path& path);
void writeFeatureFile(const std::filesystem::path& path, const std::string& text);
void testWindowsImageDecoder();
// Thread-scoped COM initialization guard; destroy on the same thread after dependent native camera/UI
// resources.
//
// 线程作用域内的 COM 初始化守卫，在同一线程、依赖的原生相机/UI 资源之后析构。
class ComApartment {
public:
    explicit ComApartment(bool sta = false);
    ~ComApartment();
    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;
};
}
