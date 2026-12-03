#pragma once
#include <windows.h>
namespace hiface_demo {
constexpr UINT kRevealFocusedControl = WM_APP + 20;
namespace colors {
constexpr COLORREF background = RGB(243, 246, 251), surface = RGB(255, 255, 255);
constexpr COLORREF ink = RGB(36, 32, 41), muted = RGB(105, 99, 111), line = RGB(222, 229, 239);
constexpr COLORREF text_on_dark = RGB(255, 255, 255), secondary_on_dark = RGB(197, 200, 204);
constexpr COLORREF error_on_dark = RGB(255, 150, 150);
constexpr COLORREF primary = RGB(42, 97, 222), selected = RGB(231, 239, 255);
constexpr COLORREF canvas = RGB(19, 29, 46), success = RGB(29, 139, 95), error = RGB(196, 55, 65);
}
namespace home_colors {
// GDI draws opaque RGB: composite Android's white overlays over the same teal.
constexpr COLORREF background = RGB(2, 63, 66), text = colors::text_on_dark;
constexpr COLORREF whiteOverlay(COLORREF base, unsigned alpha) {
    return RGB((255 * alpha + GetRValue(base) * (255 - alpha) + 127) / 255,
               (255 * alpha + GetGValue(base) * (255 - alpha) + 127) / 255,
               (255 * alpha + GetBValue(base) * (255 - alpha) + 127) / 255);
}
constexpr COLORREF secondary = whiteOverlay(background, 191), surface = whiteOverlay(background, 38);
constexpr COLORREF line = whiteOverlay(surface, 61), hover = whiteOverlay(surface, 38);
constexpr COLORREF surface_secondary = whiteOverlay(surface, 191), hover_line = whiteOverlay(hover, 61);
}
// Semantic native button variants selecting standard, primary, or enrollment appearance.
//
// 选择普通、主要或录入外观的原生按钮语义类别。
enum class ButtonStyle { Standard, Primary, Enrollment };
// UI-thread GDI font/brush owner and DPI-aware styling shared by native controls; rebuild resources when
// DPI changes and release them on destruction.
//
// UI 线程中的 GDI 字体/画刷持有者，为原生控件提供 DPI 样式，DPI 变化时重建并在析构时释放资源。
struct Theme {
    HFONT body = nullptr, title = nullptr, small = nullptr, result = nullptr, parameter_title = nullptr, recognition = nullptr;
    HFONT enrollment = nullptr;
    HBRUSH background = nullptr, surface = nullptr, home_background = nullptr;
    UINT dpi = 96;
    Theme(); ~Theme();
    void setDpi(UINT value);
    int px(int value) const;
    void style(HWND control);
    void button(const DRAWITEMSTRUCT& item, ButtonStyle style) const;
    void homeButton(const DRAWITEMSTRUCT& item, bool secondary = false) const;
};
void fill(HDC dc, RECT rectangle, COLORREF color);
void card(HDC dc, RECT rectangle, COLORREF color, COLORREF border, int radius);
void label(HDC dc, const wchar_t* value, RECT rectangle, HFONT font, COLORREF color, UINT format = DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}
