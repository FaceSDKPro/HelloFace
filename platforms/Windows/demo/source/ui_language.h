#pragma once
#include <atomic>
#include <cstring>
#include <cwchar>
#include <string_view>

namespace hiface_demo {
enum class UiLanguage { Chinese, English };

// The GUI selects its language before constructing controls or starting the
// worker. Existing non-GUI consumers retain their original message language.
inline std::atomic<UiLanguage> selected_ui_language{UiLanguage::Chinese};
inline UiLanguage uiLanguage() noexcept { return selected_ui_language.load(std::memory_order_relaxed); }
inline void setUiLanguage(UiLanguage language) noexcept {
    selected_ui_language.store(language, std::memory_order_relaxed);
}
inline bool parseUiLanguage(std::wstring_view value, UiLanguage& language) noexcept {
    if (value == L"en") language = UiLanguage::English;
    else if (value == L"zh-CN") language = UiLanguage::Chinese;
    else return false;
    return true;
}

namespace ui_language_detail {
struct Utf8Entry { const char* original; const char* english; };
struct WideEntry { const wchar_t* original; const wchar_t* english; };
#define HIFACE_UI_TEXT(original, english) {u8##original, u8##english},
inline constexpr Utf8Entry utf8_catalog[] = {
#include "ui_text.inc"
};
#undef HIFACE_UI_TEXT
#define HIFACE_UI_TEXT(original, english) {L##original, L##english},
inline constexpr WideEntry wide_catalog[] = {
#include "ui_text.inc"
};
#undef HIFACE_UI_TEXT
}

// Translate marked presentation literals only. IDs, group names, tags, file
// names and SDK payloads must never pass through a replacement operation.
inline const char* uiText(const char* original) noexcept {
    if (!original || uiLanguage() == UiLanguage::Chinese) return original;
    for (const auto& entry : ui_language_detail::utf8_catalog)
        if (std::strcmp(original, entry.original) == 0) return entry.english;
    return original;
}
inline const wchar_t* uiText(const wchar_t* original) noexcept {
    if (!original || uiLanguage() == UiLanguage::Chinese) return original;
    for (const auto& entry : ui_language_detail::wide_catalog)
        if (std::wcscmp(original, entry.original) == 0) return entry.english;
    return original;
}
}
