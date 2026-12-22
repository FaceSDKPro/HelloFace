#pragma once
#include <windows.h>
namespace hiface { struct Image; }
namespace hiface_demo {
struct UiRect;
struct ImageFit;
constexpr UINT kRevealFocusedControl = WM_APP + 20;
bool imeOwnsKey(const MSG& message);
namespace colors {
constexpr COLORREF background = RGB(246, 248, 250), surface = RGB(255, 255, 255);
constexpr COLORREF ink = RGB(29, 43, 48), muted = RGB(88, 105, 116), line = RGB(224, 231, 235);
constexpr COLORREF text_on_dark = RGB(255, 255, 255), secondary_on_dark = RGB(197, 200, 204);
constexpr COLORREF error_on_dark = RGB(255, 150, 150);
constexpr COLORREF primary = RGB(16, 119, 109), selected = RGB(231, 246, 242);
constexpr COLORREF canvas = RGB(19, 29, 46), success = RGB(29, 139, 95), error = RGB(196, 55, 65);
}
namespace home_colors {
constexpr COLORREF background = colors::background, text = colors::ink, secondary = RGB(94, 109, 119);
constexpr COLORREF surface = colors::surface, line = colors::line, icon = colors::selected;
constexpr COLORREF hover = RGB(242, 249, 246), pressed = RGB(229, 243, 237);
constexpr COLORREF surface_secondary = secondary, hover_line = RGB(170, 205, 195);
}
// Visual styles used by the owner-drawn native buttons.
//
// 自绘原生按钮使用的视觉样式。
enum class ButtonStyle { Standard, Primary, Enrollment, Back, Shutter, Destructive };
// The UI thread reuses one compatible bitmap for the main window and its custom views.
class PaintBuffer {
public:
    PaintBuffer() = default;
    ~PaintBuffer() { reset(); }
    PaintBuffer(const PaintBuffer&) = delete;
    PaintBuffer& operator=(const PaintBuffer&) = delete;
    void reset();
private:
    friend class BufferedPaint;
    HDC acquire(HDC target, int width, int height);
    HDC memory_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    int width_ = 0, height_ = 0, saved_ = 0;
};
// UI-thread GDI font/brush owner and DPI-aware styling shared by native controls; rebuild resources when
// DPI changes and release them on destruction.
//
// UI 线程中的 GDI 字体/画刷持有者，为原生控件提供 DPI 样式，DPI 变化时重建并在析构时释放资源。
struct Theme {
    PaintBuffer paint_buffer;
    ULONG_PTR graphics_token = 0;
    HFONT body = nullptr, title = nullptr, small = nullptr, result = nullptr, parameter_title = nullptr, recognition = nullptr;
    HFONT enrollment = nullptr, guide_prompt = nullptr, small_bold = nullptr;
    HBRUSH background = nullptr, surface = nullptr, home_background = nullptr;
    HPEN detection_box = nullptr, search_pending = nullptr, search_passed = nullptr, search_rejected = nullptr;
    UINT dpi = 96;
    Theme(); ~Theme();
    void setDpi(UINT value);
    int px(int value) const;
    void style(HWND control);
    void toggle(HWND control);
    void paintControl(HWND control, HDC dc) const;
    void button(const DRAWITEMSTRUCT& item, ButtonStyle style) const;
    void homeButton(const DRAWITEMSTRUCT& item, bool secondary = false) const;
    void homeFeature(const DRAWITEMSTRUCT& item, int index, const wchar_t* title, const wchar_t* description) const;
    void featureIcon(HDC dc, RECT area, int index, COLORREF color) const;
};
// Share the GDI back buffer between WM_PAINT and the owned-window screenshot path.
// Its lifetime covers early returns from any page renderer.
class BufferedPaint {
public:
    BufferedPaint(HWND window, HDC supplied, PaintBuffer& buffer);
    ~BufferedPaint();
    BufferedPaint(const BufferedPaint&) = delete;
    BufferedPaint& operator=(const BufferedPaint&) = delete;

    HDC dc = nullptr;
    RECT client{};
private:
    HWND window_;
    bool owns_paint_;
    PaintBuffer& buffer_;
    PAINTSTRUCT paint_{};
    RECT damage_{};
    HDC target_ = nullptr;
    int direct_saved_ = 0;
};
// SDK pixels are RGBA. Callers convert once to BGRA before publishing the preview.
ImageFit drawBgra(HDC dc, const hiface::Image& image, const RECT& area);
void shadeOutsideGuide(HDC dc, const RECT& area, const UiRect& opening);
void fill(HDC dc, RECT rectangle, COLORREF color);
void card(HDC dc, RECT rectangle, COLORREF color, COLORREF border, int radius);
void label(HDC dc, const wchar_t* value, RECT rectangle, HFONT font, COLORREF color, UINT format = DT_LEFT | DT_VCENTER | DT_SINGLELINE);
SIZE wrappedCaptionSize(HDC dc, const wchar_t* text, int width, HFONT font, UINT format);
void centeredCaption(HDC dc, const wchar_t* text, RECT rectangle, HFONT font, COLORREF color, UINT format,
                     SIZE measured = {});
}
