#include "theme.h"
#include "types.h"
#include "ui_geometry.h"
#include "ui_language.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <wtypes.h>
#include <gdiplus.h>
#include <algorithm>
#include <stdexcept>
#include <string>

namespace hiface_demo {
namespace {
constexpr UINT_PTR kButtonTheme = 1, kFocusTheme = 2, kSurfaceTheme = 3, kTextTheme = 4;
constexpr wchar_t kImeComposition[] = L"HiFaceImeComposition";
// Keep GDI+ changes scoped so later native text and child printing retain their
// original clipping, mapping and font state.
struct DcState {
    HDC dc; int saved;
    explicit DcState(HDC value):dc(value),saved(SaveDC(value)){}
    ~DcState(){RestoreDC(dc,saved);}
};
struct Canvas {
    DcState state;
    Gdiplus::Graphics graphics;
    explicit Canvas(HDC dc):state(dc),graphics(dc){
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    }
};
Gdiplus::Color color(COLORREF value, BYTE alpha = 255) {
    return {alpha, GetRValue(value), GetGValue(value), GetBValue(value)};
}
void rounded(Gdiplus::GraphicsPath& path, const RECT& r, float radius) {
    const float x = float(r.left), y = float(r.top);
    const float w = float(r.right-r.left-1), h = float(r.bottom-r.top-1);
    const float d = std::max(1.f, std::min({radius*2, w, h}));
    path.AddArc(x,y,d,d,180,90); path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90); path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
}
void outline(HDC dc, RECT r, COLORREF stroke, int radius, float width = 1.f) {
    Canvas canvas(dc); auto& g=canvas.graphics;
    Gdiplus::GraphicsPath path; rounded(path,r,float(radius));
    Gdiplus::Pen pen(color(stroke),width); g.DrawPath(&pen,&path);
}
COLORREF parentColor(HWND window, HDC dc) {
    SendMessageW(GetParent(window),WM_CTLCOLORSTATIC,reinterpret_cast<WPARAM>(dc),reinterpret_cast<LPARAM>(window));
    return GetBkColor(dc);
}
void editFrame(const Theme& theme, HWND window, HDC dc) {
    DcState state(dc);
    RECT outer{};GetWindowRect(window,&outer);
    RECT area{0,0,outer.right-outer.left,outer.bottom-outer.top};
    RECT client{};GetClientRect(window,&client);POINT origin{};ClientToScreen(window,&origin);
    OffsetRect(&client,origin.x-outer.left,origin.y-outer.top);
    ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
    for(const auto bar:{OBJID_VSCROLL,OBJID_HSCROLL}){
        SCROLLBARINFO info{};info.cbSize=sizeof(info);
        if(GetScrollBarInfo(window,bar,&info)&&!(info.rgstate[0]&STATE_SYSTEM_INVISIBLE)){
            auto bounds=info.rcScrollBar;OffsetRect(&bounds,-outer.left,-outer.top);
            ExcludeClipRect(dc,bounds.left,bounds.top,bounds.right,bounds.bottom);
        }
    }
    fill(dc,area,parentColor(window,dc));InflateRect(&area,-1,-1);
    const bool enabled=IsWindowEnabled(window),focused=GetFocus()==window;
    const bool readonly=GetWindowLongPtrW(window,GWL_STYLE)&ES_READONLY;
    card(dc,area,enabled?colors::surface:colors::background,
        enabled&&focused?colors::primary:readonly?colors::surface:enabled&&GetPropW(window,L"HiFaceHover")?RGB(170,193,190):colors::line,theme.px(8));
}
LRESULT CALLBACK textProcedure(HWND window,UINT message,WPARAM wparam,LPARAM lparam,UINT_PTR,DWORD_PTR context){
    if(message==WM_PAINT||message==WM_PRINT||message==WM_PRINTCLIENT){
        const auto& theme=*reinterpret_cast<Theme*>(context);PAINTSTRUCT paint{};
        const auto dc=message==WM_PAINT?BeginPaint(window,&paint):reinterpret_cast<HDC>(wparam);
        {
            DcState state(dc);RECT area{};GetClientRect(window,&area);fill(dc,area,parentColor(window,dc));
            std::wstring text(size_t(GetWindowTextLengthW(window))+1,L'\0');GetWindowTextW(window,text.data(),int(text.size()));
            const auto style=GetWindowLongPtrW(window,GWL_STYLE);const auto type=style&SS_TYPEMASK;
            UINT format=type==SS_CENTER?DT_CENTER:type==SS_RIGHT?DT_RIGHT:DT_LEFT;
            format|=(style&SS_CENTERIMAGE)||type==SS_SIMPLE||type==SS_LEFTNOWORDWRAP?DT_SINGLELINE|DT_VCENTER:DT_WORDBREAK;
            if(style&SS_ENDELLIPSIS)format|=DT_END_ELLIPSIS;
            const auto font=reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0));
            label(dc,text.c_str(),area,font?font:theme.body,GetTextColor(dc),format);
        }
        if(message==WM_PAINT)EndPaint(window,&paint);
        return 0;
    }
    if(message==WM_NCDESTROY)RemoveWindowSubclass(window,textProcedure,kTextTheme);
    return DefSubclassProc(window,message,wparam,lparam);
}
void repaint(HWND window) {
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME);
}
bool showFocus(HWND window, UINT state = 0) {
    return !(state & ODS_NOFOCUSRECT) &&
        !(SendMessageW(window,WM_QUERYUISTATE,0,0) & UISF_HIDEFOCUS);
}
void checkMark(HDC dc, int x, int y, int size, COLORREF ink) {
    Canvas canvas(dc); auto& g=canvas.graphics;
    Gdiplus::Pen pen(color(ink),std::max(1.f,float(size)/6.f));
    pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    const Gdiplus::PointF points[]={{float(x),float(y+size/2)},
        {x+size*.35f,float(y+size)}, {float(x+size),float(y)}};
    g.DrawLines(&pen,points,3);
}
void hover(HWND window, UINT message) {
    if (message == WM_MOUSEMOVE && !GetPropW(window,L"HiFaceHover")) {
        SetPropW(window,L"HiFaceHover",reinterpret_cast<HANDLE>(1));
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,window,0}; TrackMouseEvent(&track); repaint(window);
    } else if (message == WM_MOUSELEAVE) {
        RemovePropW(window,L"HiFaceHover"); repaint(window);
    }
}
LRESULT CALLBACK focusProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    if (message == WM_IME_STARTCOMPOSITION) SetPropW(window,kImeComposition,reinterpret_cast<HANDLE>(1));
    if (message == WM_IME_ENDCOMPOSITION || message == WM_KILLFOCUS || message == WM_NCDESTROY)
        RemovePropW(window,kImeComposition);
    if (message == WM_LBUTTONDOWN)
        SendMessageW(GetAncestor(window,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    if (message == WM_SETFOCUS) SendMessageW(GetParent(window),kRevealFocusedControl,0,reinterpret_cast<LPARAM>(window));
    if (message == WM_KEYDOWN && wparam == 'A' && GetKeyState(VK_CONTROL) < 0) {
        wchar_t type[32]{}; GetClassNameW(window,type,32);
        if (std::wstring(type) == L"Edit") { SendMessageW(window,EM_SETSEL,0,-1); return 0; }
    }
    if (message == WM_CHAR && wparam == 1 && GetKeyState(VK_CONTROL) < 0) return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window,focusProcedure,kFocusTheme);
    return DefSubclassProc(window,message,wparam,lparam);
}
LRESULT CALLBACK buttonProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    if(message==WM_PRINT||message==WM_PRINTCLIENT){
        DRAWITEMSTRUCT item{};item.CtlType=ODT_BUTTON;item.CtlID=GetDlgCtrlID(window);
        item.itemAction=ODA_DRAWENTIRE;item.hwndItem=window;item.hDC=reinterpret_cast<HDC>(wparam);
        GetClientRect(window,&item.rcItem);
        if(!IsWindowEnabled(window))item.itemState|=ODS_DISABLED;
        if(SendMessageW(window,BM_GETSTATE,0,0)&BST_PUSHED)item.itemState|=ODS_SELECTED;
        if(GetFocus()==window)item.itemState|=ODS_FOCUS;
        return SendMessageW(GetParent(window),WM_DRAWITEM,item.CtlID,reinterpret_cast<LPARAM>(&item));
    }
    hover(window,message);
    if (message==WM_SHOWWINDOW&&!wparam) RemovePropW(window,L"HiFaceHover");
    if (message == WM_UPDATEUISTATE) {
        const auto result=DefSubclassProc(window,message,wparam,lparam); repaint(window); return result;
    }
    if (message == WM_SETCURSOR && IsWindowEnabled(window)) { SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE; }
    if (message == WM_NCDESTROY) { RemovePropW(window,L"HiFaceHover"); RemoveWindowSubclass(window,buttonProcedure,kButtonTheme); }
    return DefSubclassProc(window,message,wparam,lparam);
}
// Preserve native editing, dropdown, toggle and accessibility behavior. Only
// presentation and the edit's padding are customized here.
LRESULT CALLBACK surfaceProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR context) {
    auto& theme = *reinterpret_cast<Theme*>(context);
    wchar_t type[32]{}; GetClassNameW(window,type,32);
    const bool edit = std::wstring(type) == L"Edit";
    hover(window,message);
    if(edit&&message==WM_PRINT){
        const auto dc=reinterpret_cast<HDC>(wparam);const int saved=SaveDC(dc);
        RECT outer{},client{};GetWindowRect(window,&outer);GetClientRect(window,&client);
        POINT origin{},viewport{};ClientToScreen(window,&origin);GetViewportOrgEx(dc,&viewport);
        SetViewportOrgEx(dc,viewport.x+origin.x-outer.left,viewport.y+origin.y-outer.top,nullptr);
        IntersectClipRect(dc,0,0,client.right,client.bottom);
        const auto result=DefSubclassProc(window,WM_PRINTCLIENT,wparam,PRF_CLIENT|PRF_ERASEBKGND);
        RestoreDC(dc,saved);
        editFrame(theme,window,dc);return result;
    }
    if (!edit && message == WM_SETCURSOR && IsWindowEnabled(window)) { SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE; }
    if (!edit && (message == WM_PAINT || message == WM_PRINT || message == WM_PRINTCLIENT)) {
        PAINTSTRUCT paint{};
        const auto dc = message != WM_PAINT ? reinterpret_cast<HDC>(wparam) : BeginPaint(window,&paint);
        theme.paintControl(window,dc);
        if (message == WM_PAINT) EndPaint(window,&paint);
        return 0;
    }
    if (edit && message == WM_NCCALCSIZE) {
        const auto result=DefSubclassProc(window,message,wparam,lparam);
        auto* area = wparam ? &reinterpret_cast<NCCALCSIZE_PARAMS*>(lparam)->rgrc[0] : reinterpret_cast<RECT*>(lparam);
        const int inset = theme.px(2);
        const int padding = (GetWindowLongPtrW(window,GWL_STYLE)&ES_MULTILINE) ? theme.px(4) : theme.px(9);
        const int vertical = std::clamp((int(area->bottom-area->top)-theme.px(23))/2,0,padding);
        InflateRect(area,-inset,-vertical);
        return result;
    }
    if (edit && message == WM_NCPAINT) {
        DefSubclassProc(window,message,wparam,lparam);
        const auto dc = GetWindowDC(window);
        if (!dc) return 0;
        editFrame(theme,window,dc);
        ReleaseDC(window,dc); return 0;
    }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_ENABLE ||
        message == WM_UPDATEUISTATE || message == BM_SETCHECK || message == CB_SETCURSEL || message == CB_SETCUEBANNER) {
        const auto result = DefSubclassProc(window,message,wparam,lparam); repaint(window); return result;
    }
    if (message == WM_NCDESTROY) {
        RemovePropW(window,L"HiFaceHover"); RemovePropW(window,L"HiFaceSwitch");
        RemoveWindowSubclass(window,surfaceProcedure,kSurfaceTheme);
    }
    return DefSubclassProc(window,message,wparam,lparam);
}
}
bool imeOwnsKey(const MSG& message) {
    if (message.message != WM_KEYDOWN && message.message != WM_KEYUP) return false;
    return message.wParam == VK_PROCESSKEY ||
        ((message.wParam == VK_RETURN || message.wParam == VK_ESCAPE) && GetPropW(message.hwnd,kImeComposition));
}
void PaintBuffer::reset() {
    if (saved_) return;
    if (memory_) DeleteDC(memory_);
    if (bitmap_) DeleteObject(bitmap_);
    memory_=nullptr; bitmap_=nullptr; width_=height_=0;
}
HDC PaintBuffer::acquire(HDC target, int width, int height) {
    if (saved_) return nullptr;
    if (!memory_) memory_=CreateCompatibleDC(target);
    if (!memory_) return nullptr;
    if (width>width_ || height>height_) {
        width=std::max(width,width_); height=std::max(height,height_);
        const auto replacement=CreateCompatibleBitmap(target,width,height);
        if (!replacement) return nullptr;
        const auto old=SelectObject(memory_,replacement);
        if (!old || old==HGDI_ERROR) { DeleteObject(replacement); return nullptr; }
        if (bitmap_) DeleteObject(bitmap_);
        bitmap_=replacement; width_=width; height_=height;
    }
    saved_=SaveDC(memory_);
    return saved_ ? memory_ : nullptr;
}
BufferedPaint::BufferedPaint(HWND window, HDC supplied, PaintBuffer& buffer)
    : window_(window), owns_paint_(!supplied), buffer_(buffer) {
    target_ = supplied ? supplied : BeginPaint(window_, &paint_);
    GetClientRect(window_, &client);
    damage_ = owns_paint_ ? paint_.rcPaint : client;
    if (!target_ || IsRectEmpty(&damage_)) return;
    dc=buffer_.acquire(target_,damage_.right-damage_.left,damage_.bottom-damage_.top);
    if (dc) {
        SetWindowOrgEx(dc,damage_.left,damage_.top,nullptr);
    } else {
        direct_saved_=SaveDC(target_);
        if (!direct_saved_) return;
        dc=target_;
    }
    IntersectClipRect(dc,damage_.left,damage_.top,damage_.right,damage_.bottom);
}
BufferedPaint::~BufferedPaint() {
    if (direct_saved_) RestoreDC(target_,direct_saved_);
    else if (dc) {
        BitBlt(target_, damage_.left, damage_.top, damage_.right - damage_.left, damage_.bottom - damage_.top,
               dc, damage_.left, damage_.top, SRCCOPY);
        RestoreDC(dc,buffer_.saved_);
        buffer_.saved_=0;
    }
    if (owns_paint_) EndPaint(window_, &paint_);
}
ImageFit drawBgra(HDC dc, const Image& image, const RECT& area) {
    if (image.rgba.empty()) return {};
    const auto fit = fitImage(image.width, image.height, {area.left, area.top, area.right, area.bottom});
    if (!fit.width || !fit.height) return fit;
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = image.width; info.bmiHeader.biHeight = -image.height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, fit.x, fit.y, fit.width, fit.height, 0, 0, image.width, image.height, image.rgba.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    return fit;
}
void shadeOutsideGuide(HDC dc, const RECT& area, const UiRect& opening) {
    Canvas canvas(dc);
    Gdiplus::GraphicsPath mask(Gdiplus::FillModeAlternate);
    mask.AddRectangle(Gdiplus::Rect(area.left, area.top, area.right - area.left, area.bottom - area.top));
    mask.AddEllipse(opening.left, opening.top, opening.width(), opening.height());
    Gdiplus::SolidBrush shade(Gdiplus::Color(128, 0, 0, 0));
    canvas.graphics.FillPath(&shade, &mask);
}
void fill(HDC dc, RECT rectangle, COLORREF value) {
    const auto brush = CreateSolidBrush(value); FillRect(dc,&rectangle,brush); DeleteObject(brush);
}
void card(HDC dc, RECT rectangle, COLORREF value, COLORREF border, int radius) {
    if (rectangle.right<=rectangle.left || rectangle.bottom<=rectangle.top) return;
    Canvas canvas(dc); auto& g=canvas.graphics;
    Gdiplus::GraphicsPath path; rounded(path,rectangle,float(radius));
    Gdiplus::SolidBrush brush(color(value)); Gdiplus::Pen pen(color(border));
    g.FillPath(&brush,&path); g.DrawPath(&pen,&path);
}
void label(HDC dc, const wchar_t* value, RECT rectangle, HFONT font, COLORREF value_color, UINT format) {
    DcState state(dc);
    SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,value_color);
    DrawTextW(dc,value,-1,&rectangle,format|DT_NOPREFIX);
}
Theme::Theme() {
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&graphics_token,&input,nullptr) != Gdiplus::Ok)
        throw std::runtime_error("Cannot initialize Windows UI graphics");
    background=CreateSolidBrush(colors::background); surface=CreateSolidBrush(colors::surface);
    home_background=CreateSolidBrush(home_colors::background); setDpi(96);
}
Theme::~Theme() {
    for (auto pen : {detection_box,search_pending,search_passed,search_rejected}) DeleteObject(pen);
    for (auto font : {body,title,small,result,parameter_title,recognition,enrollment,guide_prompt,small_bold}) DeleteObject(font);
    DeleteObject(background); DeleteObject(surface); DeleteObject(home_background);
    Gdiplus::GdiplusShutdown(graphics_token);
}
int Theme::px(int value) const { return MulDiv(value,int(dpi),96); }
void Theme::setDpi(UINT value) {
    paint_buffer.reset();
    dpi=value;
    for (auto pen : {detection_box,search_pending,search_passed,search_rejected}) DeleteObject(pen);
    detection_box=CreatePen(PS_SOLID,px(2),RGB(156,39,176));
    search_pending=CreatePen(PS_SOLID,px(2),RGB(174,184,198));
    search_passed=CreatePen(PS_SOLID,px(2),RGB(40,220,90));
    search_rejected=CreatePen(PS_SOLID,px(2),RGB(255,120,120));
    for (auto font : {body,title,small,result,parameter_title,recognition,enrollment,guide_prompt,small_bold}) DeleteObject(font);
    const bool chinese=uiLanguage()==UiLanguage::Chinese;
    auto font=[&](int size,int weight){return CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,
        chinese?GB2312_CHARSET:DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,
        chinese?L"Microsoft YaHei UI":L"Segoe UI");};
    body=font(16,FW_NORMAL); title=font(26,FW_SEMIBOLD); small=font(15,FW_NORMAL);
    result=font(20,FW_SEMIBOLD); parameter_title=font(17,FW_SEMIBOLD);
    recognition=font(18,FW_NORMAL); enrollment=font(17,FW_SEMIBOLD);
    guide_prompt=font(20,FW_BOLD); small_bold=font(15,FW_BOLD);
}
void Theme::style(HWND control) {
    SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(body),TRUE);
    SetWindowTheme(control,L"Explorer",nullptr);
    if (GetWindowLongPtrW(control,GWL_STYLE)&WS_TABSTOP) SetWindowSubclass(control,focusProcedure,kFocusTheme,0);
    wchar_t type[32]{}; GetClassNameW(control,type,32); const std::wstring name(type);
    const auto static_type=GetWindowLongPtrW(control,GWL_STYLE)&SS_TYPEMASK;
    if(name==L"Static"&&(static_type==SS_LEFT||static_type==SS_CENTER||static_type==SS_RIGHT||static_type==SS_SIMPLE||static_type==SS_LEFTNOWORDWRAP))
        SetWindowSubclass(control,textProcedure,kTextTheme,reinterpret_cast<DWORD_PTR>(this));
    if (name==L"Button" && (GetWindowLongPtrW(control,GWL_STYLE)&BS_TYPEMASK)==BS_OWNERDRAW)
        SetWindowSubclass(control,buttonProcedure,kButtonTheme,0);
    if (name==L"ComboBox" || name==L"Edit" || (name==L"Button" && (GetWindowLongPtrW(control,GWL_STYLE)&BS_TYPEMASK)==BS_AUTOCHECKBOX))
        SetWindowSubclass(control,surfaceProcedure,kSurfaceTheme,reinterpret_cast<DWORD_PTR>(this));
    if (name==L"ComboBox") {
        SendMessageW(control,CB_SETITEMHEIGHT,static_cast<WPARAM>(-1),px(32));
        SendMessageW(control,CB_SETITEMHEIGHT,0,px(30));
    }
    if (name==L"Edit") {
        SetWindowLongPtrW(control,GWL_EXSTYLE,GetWindowLongPtrW(control,GWL_EXSTYLE)&~WS_EX_CLIENTEDGE);
        SetWindowLongPtrW(control,GWL_STYLE,GetWindowLongPtrW(control,GWL_STYLE)&~WS_BORDER);
        SendMessageW(control,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(px(8),px(8)));
        SetWindowPos(control,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
}
void Theme::toggle(HWND control) { SetPropW(control,L"HiFaceSwitch",reinterpret_cast<HANDLE>(1)); }
SIZE wrappedCaptionSize(HDC dc, const wchar_t* text, int width, HFONT font, UINT format) {
    const auto previous=SelectObject(dc,font);
    RECT lines{0,0,std::max(1,width),0};
    const int height=DrawTextW(dc,text,-1,&lines,format|DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
    SelectObject(dc,previous);
    return {lines.right-lines.left,height};
}
// Keep shorter captions on one line and center longer captions when they fit on multiple lines.
void centeredCaption(HDC dc, const wchar_t* text, RECT area, HFONT font, COLORREF ink, UINT format, SIZE measured) {
    if (!measured.cy) measured=wrappedCaptionSize(dc,text,area.right-area.left,font,format);
    if (measured.cy>0 && measured.cy<=area.bottom-area.top && measured.cx<=area.right-area.left) {
        area.top+=(area.bottom-area.top-measured.cy)/2;
        label(dc,text,area,font,ink,format|DT_WORDBREAK);
    } else {
        label(dc,text,area,font,ink,format|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
}
void Theme::paintControl(HWND control, HDC dc) const {
    RECT r{}; GetClientRect(control,&r); const auto base=parentColor(control,dc); fill(dc,r,base);
    const bool enabled=IsWindowEnabled(control), focused=GetFocus()==control;
    const bool active=enabled && GetPropW(control,L"HiFaceHover");
    wchar_t text[512]{}; GetWindowTextW(control,text,512);
    wchar_t type[32]{}; GetClassNameW(control,type,32);
    RECT caption=r; caption.left+=px(12); caption.right-=px(12);
    RECT edge=r; InflateRect(&edge,-1,-1);
    const auto ink=enabled?colors::ink:colors::muted;
    const auto assigned=reinterpret_cast<HFONT>(SendMessageW(control,WM_GETFONT,0,0));
    const auto control_font=assigned?assigned:body;
    if (std::wstring(type)==L"ComboBox") {
        const bool placeholder=!text[0] && SendMessageW(control,CB_GETCURSEL,0,0)==CB_ERR;
        if (placeholder) SendMessageW(control,CB_GETCUEBANNER,reinterpret_cast<WPARAM>(text),512);
        card(dc,edge,enabled?colors::surface:colors::background,focused?colors::primary:active?RGB(170,193,190):colors::line,px(8));
        caption.right-=px(22);
        label(dc,text,caption,control_font,placeholder?colors::muted:ink,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        Canvas canvas(dc);auto& g=canvas.graphics;
        Gdiplus::Pen pen(color(ink),float(px(1)));pen.SetStartCap(Gdiplus::LineCapRound);pen.SetEndCap(Gdiplus::LineCapRound);
        const float x=float(r.right-px(20)),y=float((r.top+r.bottom)/2-px(2));
        Gdiplus::PointF points[]={{x-float(px(4)),y},{x,y+float(px(4))},{x+float(px(4)),y}};
        g.DrawLines(&pen,points,3);return;
    }
    const auto style=GetWindowLongPtrW(control,GWL_STYLE);
    const bool checked=SendMessageW(control,BM_GETCHECK,0,0)==BST_CHECKED;
    const bool chip=style&BS_PUSHLIKE, toggle=GetPropW(control,L"HiFaceSwitch")!=nullptr;
    const auto selected_ink=enabled?colors::primary:colors::muted;
    const auto selected_fill=enabled?colors::selected:colors::background;
    if (chip) {
        card(dc,edge,!enabled?colors::background:checked?selected_fill:active?colors::background:colors::surface,
            checked&&enabled?RGB(137,195,181):colors::line,px(9));
        if (checked) {
            checkMark(dc,r.left+px(9),(r.top+r.bottom-px(9))/2,px(9),selected_ink);
            caption.left=r.left+px(22); caption.right=r.right-px(6);
        }
        label(dc,text,caption,control_font,checked?selected_ink:ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    } else {
        if(active)card(dc,edge,colors::background,colors::background,px(8));
        const int center=(r.top+r.bottom)/2;
        RECT marker=toggle?RECT{r.right-px(44),center-px(10),r.right-px(8),center+px(10)}
                          :RECT{px(3),center-px(8),px(19),center+px(8)};
        const auto marker_color=checked&&enabled?colors::primary:checked?RGB(173,185,190):colors::line;
        card(dc,marker,marker_color,marker_color,px(toggle?10:4));
        if(toggle){
            Canvas canvas(dc);auto& g=canvas.graphics;
            Gdiplus::SolidBrush brush(color(colors::surface));
            g.FillEllipse(&brush,marker.left+px(checked?18:2),marker.top+px(2),px(16),px(16));
            caption.left=px(8);caption.right=marker.left-px(10);
        } else {
            if(checked){
                checkMark(dc,marker.left+px(3),center-px(4),px(9),colors::surface);
            }
            caption.left=px(26);
        }
        if (style & BS_MULTILINE)
            centeredCaption(dc,text,caption,control_font,ink,DT_LEFT);
        else
            label(dc,text,caption,control_font,ink,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    }
    if(focused&&showFocus(control))outline(dc,edge,colors::primary,px(8),float(px(2)));
}
void Theme::button(const DRAWITEMSTRUCT& item, ButtonStyle style) const {
    const bool enabled=!(item.itemState&ODS_DISABLED), pressed=item.itemState&ODS_SELECTED;
    const bool active=enabled && GetPropW(item.hwndItem,L"HiFaceHover");
    RECT area = item.rcItem;
    fill(item.hDC, area, style == ButtonStyle::Shutter ? colors::canvas : parentColor(item.hwndItem, item.hDC));
    InflateRect(&area,-1,-1);
    if (style == ButtonStyle::Shutter) {
        Canvas canvas(item.hDC);
        const auto ink = color(enabled ? colors::text_on_dark : colors::muted);
        Gdiplus::Pen ring(ink, float(px(3)));
        Gdiplus::SolidBrush disk(ink);
        const int rim = px(2), inset = px(pressed ? 11 : 8);
        const int size = item.rcItem.right - item.rcItem.left;
        canvas.graphics.DrawEllipse(&ring, rim, rim, size - 2*rim, size - 2*rim);
        canvas.graphics.FillEllipse(&disk, inset, inset, size - 2*inset, size - 2*inset);
        if (enabled && (item.itemState & ODS_FOCUS)) DrawFocusRect(item.hDC, &area);
        return;
    }
    if (style == ButtonStyle::Back) {
        // The native caption is for accessibility. Paint only the arrow and translucent circle.
        Canvas canvas(item.hDC);
        auto& graphics = canvas.graphics;
        const int size = std::min({px(34),int(area.right-area.left),int(area.bottom-area.top)});
        if (size <= 0) return;
        const int x = (area.left+area.right-size)/2, y = (area.top+area.bottom-size)/2;
        const BYTE opacity = !enabled ? 65 : pressed ? 205 : active ? 165 : 120;
        Gdiplus::SolidBrush brush(color(RGB(202,205,208),opacity));
        graphics.FillEllipse(&brush,x,y,size,size);
        Gdiplus::Pen pen(color(enabled?RGB(66,74,80):colors::muted),float(px(2)));
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        const int cx = x+size/2, cy = y+size/2;
        const Gdiplus::Point arrow[] = {{cx+px(1),cy-px(5)},{cx-px(4),cy},{cx+px(1),cy+px(5)}};
        graphics.DrawLines(&pen,arrow,3);
        graphics.DrawLine(&pen,cx-px(4),cy,cx+px(6),cy);
        if ((item.itemState&ODS_FOCUS) && showFocus(item.hwndItem,item.itemState)) {
            const int gap = px(2);
            Gdiplus::Pen focus(color(colors::primary),float(px(1)));
            graphics.DrawEllipse(&focus,x-gap,y-gap,size+2*gap,size+2*gap);
        }
        return;
    }
    COLORREF value=colors::surface,ink=colors::ink,border=colors::line;
    if(style==ButtonStyle::Primary){value=enabled?(pressed?RGB(10,87,80):active?RGB(13,103,95):colors::primary):RGB(225,231,234);border=value;ink=enabled?colors::surface:colors::muted;}
    else if(style==ButtonStyle::Destructive){value=pressed?RGB(255,225,223):active?RGB(255,241,240):colors::surface;ink=colors::error;border=active?RGB(234,191,189):colors::line;}
    else if(style==ButtonStyle::Enrollment){value=pressed?RGB(216,238,230):active?colors::selected:RGB(242,248,246);border=RGB(207,226,219);ink=colors::primary;}
    else if(active||pressed){value=pressed?colors::selected:RGB(246,250,249);border=RGB(174,205,196);}
    if(!enabled){value=colors::background;ink=RGB(147,158,166);border=RGB(234,239,242);}
    card(item.hDC,area,value,border,px(9));
    wchar_t text[256]{};GetWindowTextW(item.hwndItem,text,256);RECT caption=area;InflateRect(&caption,-px(10),0);
    const auto font=reinterpret_cast<HFONT>(SendMessageW(item.hwndItem,WM_GETFONT,0,0));
    centeredCaption(item.hDC,text,caption,font?font:body,ink,DT_CENTER);
    if((item.itemState&ODS_FOCUS)&&showFocus(item.hwndItem,item.itemState)){InflateRect(&area,-px(3),-px(3));outline(item.hDC,area,style==ButtonStyle::Primary?RGB(181,231,219):colors::primary,px(7));}
}
void Theme::homeButton(const DRAWITEMSTRUCT& item, bool secondary) const {
    const bool active=IsWindowEnabled(item.hwndItem)&&((item.itemState&ODS_SELECTED)||GetPropW(item.hwndItem,L"HiFaceHover"));
    RECT area=item.rcItem;fill(item.hDC,area,home_colors::background);InflateRect(&area,-1,-1);
    if(!secondary||active)card(item.hDC,area,active?home_colors::hover:home_colors::surface,
        secondary?home_colors::hover:active?home_colors::hover_line:home_colors::line,px(8));
    wchar_t text[256]{};GetWindowTextW(item.hwndItem,text,256);
    const auto font=reinterpret_cast<HFONT>(SendMessageW(item.hwndItem,WM_GETFONT,0,0));
    label(item.hDC,text,area,font?font:body,active?colors::primary:secondary?home_colors::secondary:home_colors::text,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    if((item.itemState&ODS_FOCUS)&&showFocus(item.hwndItem,item.itemState)){InflateRect(&area,-px(3),-px(3));outline(item.hDC,area,home_colors::secondary,px(8));}
}
void Theme::featureIcon(HDC dc, RECT area, int index, COLORREF ink) const {
    Canvas canvas(dc);auto& g=canvas.graphics;
    const float unit=float(std::min(area.right-area.left,area.bottom-area.top))/24.f;
    g.TranslateTransform(float(area.left),float(area.top));g.ScaleTransform(unit,unit);
    Gdiplus::Pen pen(color(ink),1.45f);pen.SetStartCap(Gdiplus::LineCapRound);pen.SetEndCap(Gdiplus::LineCapRound);pen.SetLineJoin(Gdiplus::LineJoinRound);
    if(index==0){
        for(const auto& p:{Gdiplus::Point(3,3),Gdiplus::Point(21,3),Gdiplus::Point(3,21),Gdiplus::Point(21,21)}){
            const int dx=p.X==3?4:-4,dy=p.Y==3?4:-4;g.DrawLine(&pen,p.X,p.Y,p.X+dx,p.Y);g.DrawLine(&pen,p.X,p.Y,p.X,p.Y+dy);}
        g.DrawEllipse(&pen,7,6,10,12);g.DrawLine(&pen,10,10,10,10);g.DrawLine(&pen,14,10,14,10);g.DrawArc(&pen,10,11,4,3,0,180);
    }else if(index==1){const Gdiplus::Point pts[]={{12,3},{20,6},{19,14},{12,21},{5,14},{4,6},{12,3}};g.DrawLines(&pen,pts,7);const Gdiplus::Point check[]={{8,12},{11,15},{16,9}};g.DrawLines(&pen,check,3);
    }else if(index==2){g.DrawEllipse(&pen,3,3,13,13);g.DrawLine(&pen,15,15,21,21);g.DrawEllipse(&pen,7,6,5,6);g.DrawArc(&pen,6,11,7,4,180,180);
    }else if(index==3){g.DrawRectangle(&pen,2,5,8,12);g.DrawRectangle(&pen,14,5,8,12);g.DrawLine(&pen,10,11,14,11);g.DrawLine(&pen,12,9,14,11);g.DrawLine(&pen,12,13,14,11);
    }else if(index==4){g.DrawRectangle(&pen,3,4,18,16);g.DrawEllipse(&pen,6,7,3,3);const Gdiplus::Point pts[]={{5,17},{10,12},{13,15},{16,11},{20,17}};g.DrawLines(&pen,pts,5);
    }else{g.DrawRectangle(&pen,3,7,18,13);g.DrawEllipse(&pen,8,10,8,8);g.DrawLine(&pen,7,7,9,3);g.DrawLine(&pen,9,3,15,3);g.DrawLine(&pen,15,3,17,7);}
}
void Theme::homeFeature(const DRAWITEMSTRUCT& item, int index, const wchar_t* title_text, const wchar_t* description) const {
    const bool enabled=!(item.itemState&ODS_DISABLED);
    const bool pressed=enabled&&(item.itemState&ODS_SELECTED);
    const bool active=enabled&&(pressed||GetPropW(item.hwndItem,L"HiFaceHover"));
    RECT area=item.rcItem;fill(item.hDC,area,home_colors::background);InflateRect(&area,-1,-1);
    card(item.hDC,area,pressed?home_colors::pressed:active?home_colors::hover:home_colors::surface,
        active?home_colors::hover_line:home_colors::line,px(12));
    const bool compact=area.right-area.left<px(300);
    const int inset=px(compact?12:18),center=(area.top+area.bottom)/2;
    RECT icon{area.left+inset,center-px(21),area.left+inset+px(42),center+px(21)};
    int padding=px(8);
    RECT title_area{icon.right-padding+px(compact?16:24),center-px(40),area.right-px(26),center-px(8)};
    RECT detail{title_area.left,title_area.bottom+px(4),title_area.right,center+px(42)};
    int arrow_y=center;
    // Give long descriptions the full card width below the icon and title.
    if(wrappedCaptionSize(item.hDC,description,detail.right-detail.left,small,DT_LEFT).cy>detail.bottom-detail.top){
        detail.left=area.left+inset;
        detail.right=area.right-inset;
        const int height=wrappedCaptionSize(item.hDC,description,detail.right-detail.left,small,DT_LEFT).cy;
        const int top=area.top+std::max(px(4),int(area.bottom-area.top-height-px(34))/2);
        icon={detail.left,top,detail.left+px(30),top+px(30)};
        padding=px(5);
        title_area={icon.right+px(10),icon.top,title_area.right,icon.bottom};
        detail.top=icon.bottom+px(4);
        detail.bottom=area.bottom-px(2);
        arrow_y=top+px(15);
    }
    card(item.hDC,icon,home_colors::icon,home_colors::icon,px(12));
    InflateRect(&icon,-padding,-padding);featureIcon(item.hDC,icon,index,enabled?colors::primary:colors::muted);
    label(item.hDC,title_text,title_area,result,enabled?home_colors::text:home_colors::surface_secondary,
        DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    if(detail.bottom-detail.top>=px(12))label(item.hDC,description,detail,small,home_colors::surface_secondary,DT_LEFT|DT_WORDBREAK|DT_END_ELLIPSIS);
    {
        Canvas canvas(item.hDC);auto& g=canvas.graphics;
        Gdiplus::Pen pen(color(home_colors::secondary),float(px(1)));pen.SetLineJoin(Gdiplus::LineJoinRound);
        const int x=area.right-px(active?16:18),y=arrow_y;
        const Gdiplus::Point points[]={{x-px(3),y-px(4)},{x+px(1),y},{x-px(3),y+px(4)}};
        g.DrawLines(&pen,points,3);
    }
    if((item.itemState&ODS_FOCUS)&&showFocus(item.hwndItem,item.itemState)){InflateRect(&area,-px(3),-px(3));outline(item.hDC,area,colors::primary,px(10),float(px(2)));}
}
}
