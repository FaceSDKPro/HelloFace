#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string_view>

namespace hiface_demo {
enum class UiLanguage { Chinese, English };

// Win32 LANGIDs store the primary language in the low ten bits.
constexpr unsigned primaryWindowsLanguage(std::uint16_t id) noexcept { return id & 0x03ff; }
constexpr UiLanguage languageForWindowsDisplay(std::uint16_t id) noexcept {
    return primaryWindowsLanguage(id) == 0x04 ? UiLanguage::Chinese : UiLanguage::English;
}
constexpr std::uint16_t preferredSpeechLanguage(UiLanguage ui, std::uint16_t display) noexcept {
    const std::uint16_t fallback = ui == UiLanguage::Chinese ? 0x0804 : 0x0409;
    return primaryWindowsLanguage(display) == primaryWindowsLanguage(fallback) ? display : fallback;
}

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
inline int compare(const char* a, const char* b) noexcept { return std::strcmp(a,b); }
inline int compare(const wchar_t* a, const wchar_t* b) noexcept { return std::wcscmp(a,b); }

template<class Entry, size_t N>
auto sortedCatalog(const Entry (&catalog)[N]) {
    std::array<Entry,N> sorted;
    std::copy_n(catalog,N,sorted.begin());
    std::sort(sorted.begin(),sorted.end(),[](const Entry& a,const Entry& b){return compare(a.original,b.original)<0;});
    return sorted;
}
template<class Catalog, class Char>
const Char* lookup(const Catalog& sorted, const Char* original) noexcept {
    const auto found=std::lower_bound(sorted.begin(),sorted.end(),original,
        [](const auto& entry,const Char* key){return compare(entry.original,key)<0;});
    return found!=sorted.end() && compare(found->original,original)==0 ? found->english : original;
}
}

// Translate marked presentation literals only. IDs, group names, tags, file
// names and SDK payloads must never pass through a replacement operation.
inline const char* uiText(const char* original) noexcept {
    if (!original || uiLanguage() == UiLanguage::Chinese) return original;
    static const auto index=ui_language_detail::sortedCatalog(ui_language_detail::utf8_catalog);
    return ui_language_detail::lookup(index,original);
}
inline const wchar_t* uiText(const wchar_t* original) noexcept {
    if (!original || uiLanguage() == UiLanguage::Chinese) return original;
    static const auto index=ui_language_detail::sortedCatalog(ui_language_detail::wide_catalog);
    return ui_language_detail::lookup(index,original);
}
}
