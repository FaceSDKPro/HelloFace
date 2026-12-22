#include "window.h"
#include "app_icon.h"
#include "desktop_layout.h"
#include "ui.h"
#include <X11/Xlib.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <clocale>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <iconv.h>
#include <poll.h>
#include <spawn.h>
#include <sstream>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

extern char** environ;

namespace hiface_linux_demo {
namespace {
XRectangle xRectangle(Rect r) {
    return {static_cast<short>(r.x), static_cast<short>(r.y),
            static_cast<unsigned short>(r.w), static_cast<unsigned short>(r.h)};
}

// Keep Xrender optional at build time just like Xlib. These declarations are
// the small ABI subset needed to rotate the completed HiFace scene, not Xorg.
//
// 与 Xlib 一样，构建时可不依赖 Xrender；这里只声明旋转完整 HiFace 场景所需的最小 ABI，不包含 Xorg 实现。
using RenderPicture = unsigned long;
using RenderFixed = int32_t;
// Fixed-point 3x3 transform layout passed to dynamically loaded XRender functions; preserve its native
// field layout.
//
// 传给动态加载 XRender 函数的定点 3×3 变换布局，须保持原生字段布局。
struct RenderTransform { RenderFixed matrix[3][3]; };
struct RenderPictFormat;
struct RenderPictureAttributes;
using SharedMemorySegment = unsigned long;
// XShm segment metadata mirrored for the optional shared-memory image backend. Preserve native layout
// when passing to extension entry points.
//
// 可选共享内存图像后端使用的 XShm 段资料镜像，传给扩展入口时须保持原生布局。
struct SharedMemorySegmentInfo {
    SharedMemorySegment segment;
    int id;
    char* address;
    Bool read_only;
};
constexpr int kPictOpSrc = 1;
RenderFixed fixed(double value) { return static_cast<RenderFixed>(std::llround(value * 65536)); }

// Load sd-bus only for sharing and keep the connection alive while the chooser is visible.
struct VideoChooser {
    struct Bus;
    struct Error;
    struct Message;
    using Open = int (*)(Bus**);
    using Property = int (*)(Bus*, const char*, const char*, const char*, const char*, Error*, char, void*);
    using Call = int (*)(Bus*, const char*, const char*, const char*, const char*, Error*, Message**, const char*, ...);
    using Close = Bus* (*)(Bus*);
    void* library = dlopen("libsystemd.so.0", RTLD_NOW | RTLD_LOCAL);
    Open openBus = library ? reinterpret_cast<Open>(dlsym(library, "sd_bus_open_user")) : nullptr;
    Property property = library ? reinterpret_cast<Property>(dlsym(library, "sd_bus_get_property_trivial")) : nullptr;
    Call call = library ? reinterpret_cast<Call>(dlsym(library, "sd_bus_call_method")) : nullptr;
    Close closeBus = library ? reinterpret_cast<Close>(dlsym(library, "sd_bus_flush_close_unref")) : nullptr;
    Bus* bus = nullptr;

    bool show(Window window, const std::string& path) {
        constexpr auto service = "org.freedesktop.portal.Desktop", object = "/org/freedesktop/portal/desktop";
        constexpr auto interface = "org.freedesktop.portal.OpenURI";
        if (!openBus || !property || !call || !closeBus || (!bus && openBus(&bus) < 0)) return false;
        // Older portals may ignore "ask" and send the file straight to the default player.
        uint32_t version = 0;
        if (property(bus, service, object, interface, "version", nullptr, 'u', &version) < 0 || version < 3) {
            bus = closeBus(bus);
            return false;
        }
        std::ostringstream parent;
        parent << "x11:" << std::hex << window;
        const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd < 0) return false;
        const int status = call(bus, service, object, interface, "OpenFile", nullptr, nullptr, "sha{sv}",
            parent.str().c_str(), fd, 1, "ask", "b", 1);
        ::close(fd);
        if (status < 0) bus = closeBus(bus);
        return status >= 0;
    }
    ~VideoChooser() {
        if (bus) closeBus(bus);
        if (library) dlclose(library);
    }
};
}
// UI-thread X11 backend owner for loaded libraries, window/render resources, image buffers, fonts, and
// input contexts. SDK work stays outside this native event/render adapter.
//
// UI 线程 X11 后端持有者，管理加载库、窗口/绘图资源、图像缓冲、字体及输入上下文；SDK 任务不在此原生事件/绘制适配器执行。
struct DesktopWindow::Impl {
    void* library = nullptr; void* render_library = nullptr; void* xext_library = nullptr; Display* display = nullptr; Window window = 0; Pixmap back_buffer = 0; GC gc = nullptr; Visual* visual = nullptr; XImage* image = nullptr;
    SharedMemorySegmentInfo shared_image{};
    bool shared_image_attached = false, shared_memory_disabled = false;
    RenderPicture source_picture = 0, destination_picture = 0;
    std::array<XFontSet, size_t(Font::Tiny) + 1> fonts{}; XIM input_method = nullptr; XIC input_context = nullptr;
    XFontStruct* unicode_title_font = nullptr;
    GC unicode_title_gc = nullptr;
    iconv_t unicode_title_encoding = (iconv_t)-1;
    Atom delete_window = 0, clipboard = 0, utf8 = 0, paste_property = 0, targets = 0, atom_type = 0, string_type = 0;
    int depth = 0, width = 1060, height = 740, physical_width = 1060, physical_height = 740;
    int min_width = 600, min_height = 540, buffer_width = 0, buffer_height = 0;
    bool embedded = false;
    int available_width = 1060, available_height = 740;
    double scale = 1;
    int rotation = 0, buffer_rotation = -1;
    Cursor mouse_cursor = 0;
    int pointer_x = -1, pointer_y = -1;
    bool software_cursor = false, pointer_inside = false;
    bool cursor_moved = false;
    Rect cursor_area{};
    Scene cursor;
    std::chrono::steady_clock::time_point last_input_wake{};
    bool redraw = true;
    std::atomic<bool> foreground{false};
    std::atomic<bool> canPresentNotice{true};
    std::atomic<uint64_t> incomingNotice{0}, noticeReceipt{0}, closedDialog{0};
    uint64_t paintingNotice = 0;
    uint64_t visibleDialog = 0;
    std::chrono::steady_clock::time_point accessToastUntil{};

    WindowNoticeApi notices;
    void finishNotice() {
        if (const auto receipt = noticeReceipt.exchange(0))
            notices.finish(receipt >> 2, receipt & 3);
        if (const auto ticket = closedDialog.exchange(0))
            notices.finish(ticket, 1);
    }
    void receiveNotice() {
        if (visibleDialog && ui.canShowAccessNotice()) {
            closedDialog = visibleDialog;
            visibleDialog = 0;
        }
        if (accessToastUntil != std::chrono::steady_clock::time_point{} &&
            std::chrono::steady_clock::now() >= accessToastUntil) {
            ui.clearAccessToast();
            accessToastUntil = {};
            redraw = true;
        }
        const auto ticket = incomingNotice.exchange(0);
        if (!ticket) return;
        if (foreground && notices.current(ticket) && ui.showAccessNotice(ticket & 0xffff)) {
            paintingNotice = ticket;
            redraw = true;
            if ((ticket & 0xffff) == HIFACE_ACCESS_NOTICE_UPGRADE)
                accessToastUntil = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        } else noticeReceipt = ticket << 2;
    }
    uint64_t painted_revision = 0, painted_preview = 0, presented_sequence = 0;
    const CameraFrame* painted_frame = nullptr;
    std::shared_ptr<const std::vector<Box>> painted_camera_boxes;
    std::string paste_target, clipboard_text;
    struct Launch { pid_t pid; bool video; };
    std::vector<Launch> launches;
    std::chrono::steady_clock::time_point website_toast_until{};
    bool reference_press_pending = false;
    int reference_press_x = 0, reference_press_y = 0;
    Time reference_press_time = 0;
#define FN(name) decltype(&name) name##_fn = nullptr
    FN(XOpenDisplay); FN(XCloseDisplay); FN(XDefaultScreen); FN(XDisplayWidth); FN(XDisplayHeight); FN(XDefaultVisual); FN(XDefaultDepth); FN(XRootWindow);
    FN(XCreateSimpleWindow); FN(XDestroyWindow); FN(XMapWindow); FN(XResizeWindow); FN(XStoreName); FN(XSelectInput);
    FN(XCreateGC); FN(XFreeGC); FN(XPending); FN(XNextEvent); FN(XSetForeground); FN(XFillRectangle); FN(XFillArc); FN(XDrawString);
    FN(XCreateImage); FN(XPutImage); FN(XFlush); FN(XSync); FN(XInternAtom); FN(XSetWMProtocols); FN(XCreatePixmap); FN(XFreePixmap); FN(XCopyArea);
    FN(XCreateFontSet); FN(XFreeFontSet); FN(XFreeStringList); FN(Xutf8DrawString); FN(Xutf8TextExtents);
    FN(XLoadQueryFont); FN(XFreeFont); FN(XTextWidth16); FN(XDrawString16);
    FN(XOpenIM); FN(XCloseIM); FN(XCreateIC); FN(XDestroyIC); FN(XSetICFocus); FN(XUnsetICFocus); FN(Xutf8LookupString); FN(XFilterEvent);
    FN(XConvertSelection); FN(XGetWindowProperty); FN(XDeleteProperty); FN(XFree); FN(XSetSelectionOwner); FN(XChangeProperty); FN(XSendEvent);
    FN(XSetClipRectangles); FN(XSetClipMask);
    FN(XDrawSegments); FN(XFillRectangles); FN(XFillArcs); FN(XSetLineAttributes);
    FN(XSetErrorHandler); FN(XNextRequest);
    FN(XCreateBitmapFromData); FN(XCreatePixmapCursor); FN(XDefineCursor); FN(XFreeCursor); FN(XQueryPointer); FN(XSetInputFocus);
    FN(XUndefineCursor); FN(XResourceManagerString);
#undef FN
    RenderPictFormat* (*XRenderFindVisualFormat_fn)(Display*, Visual*) = nullptr;
    RenderPicture (*XRenderCreatePicture_fn)(Display*, Drawable, const RenderPictFormat*, unsigned long, const RenderPictureAttributes*) = nullptr;
    void (*XRenderFreePicture_fn)(Display*, RenderPicture) = nullptr;
    void (*XRenderSetPictureTransform_fn)(Display*, RenderPicture, RenderTransform*) = nullptr;
    void (*XRenderComposite_fn)(Display*, int, RenderPicture, RenderPicture, RenderPicture,
        int, int, int, int, int, int, unsigned, unsigned) = nullptr;
    Bool (*XShmQueryExtension_fn)(Display*) = nullptr;
    XImage* (*XShmCreateImage_fn)(Display*, Visual*, unsigned, int, char*, SharedMemorySegmentInfo*, unsigned, unsigned) = nullptr;
    Bool (*XShmAttach_fn)(Display*, SharedMemorySegmentInfo*) = nullptr;
    Bool (*XShmDetach_fn)(Display*, SharedMemorySegmentInfo*) = nullptr;
    Bool (*XShmPutImage_fn)(Display*, Drawable, GC, XImage*, int, int, int, int, unsigned, unsigned, Bool) = nullptr;
    int (*lookup)(XKeyEvent*, char*, int, KeySym*, void*) = nullptr;
    Impl(AccessErrorMapper mapper, WindowNoticeApi noticeApi)
        : notices(noticeApi), ui([this](const std::string& text, Font font) { return measure(text, font); }, mapper) {}
    DemoUi ui;
    void initialize() {
        std::setlocale(LC_CTYPE, ""); library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL); require(library, "X11 runtime missing: install libx11-6");
#define LOAD(name) name##_fn = reinterpret_cast<decltype(name##_fn)>(dlsym(library, #name)); require(name##_fn, "Missing X11 function: " #name)
        LOAD(XOpenDisplay); LOAD(XCloseDisplay); LOAD(XDefaultScreen); LOAD(XDisplayWidth); LOAD(XDisplayHeight); LOAD(XDefaultVisual); LOAD(XDefaultDepth); LOAD(XRootWindow);
        LOAD(XCreateSimpleWindow); LOAD(XDestroyWindow); LOAD(XMapWindow); LOAD(XResizeWindow); LOAD(XStoreName); LOAD(XSelectInput);
        LOAD(XCreateGC); LOAD(XFreeGC); LOAD(XPending); LOAD(XNextEvent); LOAD(XSetForeground); LOAD(XFillRectangle); LOAD(XFillArc); LOAD(XDrawString);
        LOAD(XCreateImage); LOAD(XPutImage); LOAD(XFlush); LOAD(XSync); LOAD(XInternAtom); LOAD(XSetWMProtocols); LOAD(XCreatePixmap); LOAD(XFreePixmap); LOAD(XCopyArea);
        LOAD(XCreateFontSet); LOAD(XFreeFontSet); LOAD(XFreeStringList); LOAD(Xutf8DrawString); LOAD(Xutf8TextExtents);
        LOAD(XLoadQueryFont); LOAD(XFreeFont); LOAD(XTextWidth16); LOAD(XDrawString16);
        LOAD(XDrawSegments); LOAD(XFillRectangles); LOAD(XFillArcs); LOAD(XSetLineAttributes);
        LOAD(XOpenIM); LOAD(XCloseIM); LOAD(XCreateIC); LOAD(XDestroyIC); LOAD(XSetICFocus); LOAD(XUnsetICFocus); LOAD(Xutf8LookupString); LOAD(XFilterEvent);
        LOAD(XConvertSelection); LOAD(XGetWindowProperty); LOAD(XDeleteProperty); LOAD(XFree); LOAD(XSetSelectionOwner); LOAD(XChangeProperty); LOAD(XSendEvent);
        LOAD(XSetClipRectangles); LOAD(XSetClipMask);
        LOAD(XSetErrorHandler); LOAD(XNextRequest);
        LOAD(XCreateBitmapFromData); LOAD(XCreatePixmapCursor); LOAD(XDefineCursor); LOAD(XFreeCursor); LOAD(XQueryPointer); LOAD(XSetInputFocus);
        LOAD(XUndefineCursor); LOAD(XResourceManagerString);
#undef LOAD
        lookup = reinterpret_cast<decltype(lookup)>(dlsym(library, "XLookupString")); require(lookup, "Missing X11 keyboard support");
        display = XOpenDisplay_fn(nullptr); require(display, "Cannot open DISPLAY. Start from an Ubuntu desktop terminal (X11 or XWayland).");
        xext_library = dlopen("libXext.so.6", RTLD_NOW | RTLD_LOCAL);
        if (xext_library) {
#define XLOAD(name) name##_fn = reinterpret_cast<decltype(name##_fn)>(dlsym(xext_library, #name))
            XLOAD(XShmQueryExtension); XLOAD(XShmCreateImage); XLOAD(XShmAttach); XLOAD(XShmDetach); XLOAD(XShmPutImage);
#undef XLOAD
            if (!XShmQueryExtension_fn || !XShmCreateImage_fn || !XShmAttach_fn || !XShmDetach_fn ||
                    !XShmPutImage_fn || !XShmQueryExtension_fn(display)) {
                dlclose(xext_library); xext_library = nullptr;
            }
        }
        const int screen = XDefaultScreen_fn(display); visual = XDefaultVisual_fn(display, screen); depth = XDefaultDepth_fn(display, screen); require(depth == 24 || depth == 32, "This Demo requires a 24/32-bit desktop visual");
        const int screen_width = XDisplayWidth_fn(display, screen), screen_height = XDisplayHeight_fn(display, screen);
        embedded = embeddedDisplay();
        rotation = embedded ? initialUiRotation() : 0;
        available_width = std::max(1,screen_width-48);available_height=std::max(1,screen_height-80);
        if (!embedded) {
            double dpi = 96;
            if(const char* resources=XResourceManagerString_fn(display)) {
                std::istringstream lines(resources);std::string line;
                while(std::getline(lines,line))if(line.rfind("Xft.dpi:",0)==0){std::istringstream value(line.substr(8));double requested=0;if(value>>requested && std::isfinite(requested) && requested>=72 && requested<=384)dpi=requested;}
            }
            scale=dpi/96;
            if(const char* requested=std::getenv("HIFACE_UI_SCALE")) {
                size_t end=0;try{scale=std::stod(requested,&end);}catch(...){throw DemoError{"HIFACE_UI_SCALE must be between 1 and 3"};}
                require(end==std::strlen(requested) && std::isfinite(scale) && scale>=1 && scale<=3,"HIFACE_UI_SCALE must be between 1 and 3");
            }
            scale=std::clamp(scale,1.0,std::max(1.0,std::min(available_width/960.0,available_height/600.0)));
            const auto size=landscapeSize(int(physical_width*scale),int(physical_height*scale),available_width,available_height,scale);
            physical_width=size.width;physical_height=size.height;
        } else { physical_width=screen_width;physical_height=screen_height; }
        updateLogicalSize();
        min_width = std::min(min_width, width); min_height = std::min(min_height, height);
        const int window_x = embedded ? 0 : 20, window_y = embedded ? 0 : 20;
        window = XCreateSimpleWindow_fn(display, XRootWindow_fn(display, screen), window_x, window_y, physical_width, physical_height, 0, 0, pixel(0xf5f5f7)); require(window, "Cannot create window");
        // X11 stores format-32 properties in native unsigned longs (also on LP64).
        // Embedded panels have no launcher/taskbar and keep their existing display.
        if (!embedded) {
            std::vector<unsigned long> icon{appIconSize, appIconSize};
            icon.insert(icon.end(), std::begin(appIconPixels), std::end(appIconPixels));
            XChangeProperty_fn(display, window, XInternAtom_fn(display, "_NET_WM_ICON", False),
                XInternAtom_fn(display, "CARDINAL", False), 32, PropModeReplace,
                reinterpret_cast<const unsigned char*>(icon.data()), static_cast<int>(icon.size()));
        }
        XStoreName_fn(display, window, HIFACE_DEMO_APP_NAME); XSelectInput_fn(display, window, ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask | StructureNotifyMask | FocusChangeMask | PropertyChangeMask);
        initializeCursor(embedded);
        delete_window = XInternAtom_fn(display, "WM_DELETE_WINDOW", False); clipboard = XInternAtom_fn(display, "CLIPBOARD", False); utf8 = XInternAtom_fn(display, "UTF8_STRING", False);
        paste_property = XInternAtom_fn(display, "HIFACE_PASTE", False); targets = XInternAtom_fn(display, "TARGETS", False); atom_type = XInternAtom_fn(display, "ATOM", False); string_type = XInternAtom_fn(display, "STRING", False);
        XSetWMProtocols_fn(display, window, &delete_window, 1);
        XGCValues graphics{};
        graphics.graphics_exposures = False;
        gc = XCreateGC_fn(display, window, GCGraphicsExposures, &graphics);
        require(gc, "Cannot create graphics context");
        if (embedded) {
            const Atom wm_state = XInternAtom_fn(display, "_NET_WM_STATE", False);
            const Atom fullscreen = XInternAtom_fn(display, "_NET_WM_STATE_FULLSCREEN", False);
            XChangeProperty_fn(display, window, wm_state, atom_type, 32, PropModeReplace,
                reinterpret_cast<const unsigned char*>(&fullscreen), 1);
        }
        if (rotation != 0 || scale != 1) ensureRotationRenderer();
        // The target Buildroot image ships the X11 misc bitmap font family,
        // not Helvetica. Name its installed aliases first so kiosk typography
        // retains the requested pixel sizes instead of silently using `fixed`.
        //
        // 目标 Buildroot 镜像自带 X11 misc 位图字体而非 Helvetica；优先指定已安装别名，以保留要求的像素字号，避免静默回退 fixed。
        const char* patterns[] = {"7x14,fixed", "6x12,fixed", "10x20,9x18B,fixed", "9x18B,10x20,fixed", "9x15bold,9x15,7x14,fixed",
            "-misc-fixed-medium-r-normal--30-*-*-*-*-*-iso10646-1,10x20,fixed", "9x18B,9x15bold,fixed", "6x10,6x12,fixed"};
        for (size_t i = 0; i < fonts.size(); ++i) { char** missing = nullptr; int count = 0; char* fallback = nullptr; fonts[i] = XCreateFontSet_fn(display, patterns[i], &missing, &count, &fallback); if (missing) XFreeStringList_fn(missing); }
        if (embedded) {
            XRectangle ink{}, logical{};
            if (const auto title_font = fonts[size_t(Font::Title)])
                Xutf8TextExtents_fn(title_font, u8"中", sizeof(u8"中") - 1, &ink, &logical);
            // The Buildroot C locale drops CJK glyphs in Xutf8DrawString even when the bitmap font is installed.
            if (!ink.width) {
                unicode_title_font = XLoadQueryFont_fn(display, "-misc-fixed-medium-r-normal-ja-18-*-*-*-*-*-iso10646-1");
                if (unicode_title_font) {
                    unicode_title_encoding = iconv_open("UCS-2BE", "UTF-8");
                    XGCValues values{};
                    values.font = unicode_title_font->fid;
                    unicode_title_gc = XCreateGC_fn(display, window, GCFont, &values);
                }
            }
        }
        input_method = XOpenIM_fn(display, nullptr, nullptr, nullptr);
        if (input_method) input_context = XCreateIC_fn(input_method, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, window, XNFocusWindow, window, static_cast<char*>(nullptr));
        XMapWindow_fn(display, window); XFlush_fn(display); queryPointer();
    }
    void initializeCursor(bool embedded_display) {
        const char* keyboard = std::getenv("HIFACE_SOFT_KEYBOARD");
        const std::string keyboard_mode = keyboard ? keyboard : "auto";
        require(keyboard_mode == "auto" || keyboard_mode == "0" || keyboard_mode == "1", "HIFACE_SOFT_KEYBOARD must be auto, 0 or 1");
        ui.setSoftKeyboardEnabled(keyboard_mode == "1" || keyboard_mode == "auto" && embedded_display);
        const char* requested = std::getenv("HIFACE_MOUSE_CURSOR");
        const std::string mode = requested ? requested : "auto";
        software_cursor = useSoftwareMouseCursor(mode, embedded_display);
        updateCursor();
    }
    void updateCursor() {
        if (!software_cursor && !embedded && rotation == 0) {
            XUndefineCursor_fn(display,window);
            if(mouse_cursor){XFreeCursor_fn(display,mouse_cursor);mouse_cursor=0;}
            return;
        }
        const auto& bitmap = mouseCursorBitmap(rotation);
        const std::array<uint8_t, MouseCursorBitmap::stride * MouseCursorBitmap::height> blank{};
        const auto& source_bits = software_cursor ? blank : bitmap.source;
        const auto& mask_bits = software_cursor ? blank : bitmap.mask;
        const Pixmap source = XCreateBitmapFromData_fn(display, window,
            reinterpret_cast<const char*>(source_bits.data()), bitmap.width, bitmap.height);
        const Pixmap mask = XCreateBitmapFromData_fn(display, window,
            reinterpret_cast<const char*>(mask_bits.data()), bitmap.width, bitmap.height);
        if (!source || !mask) {
            if (source) XFreePixmap_fn(display, source);
            if (mask) XFreePixmap_fn(display, mask);
            throw DemoError{"Cannot create mouse cursor bitmaps"};
        }
        XColor foreground{}, background{};
        foreground.red = foreground.green = foreground.blue = 65535;
        foreground.flags = background.flags = DoRed | DoGreen | DoBlue;
        const Cursor created = XCreatePixmapCursor_fn(display, source, mask, &foreground, &background,
            bitmap.hotspot_x, bitmap.hotspot_y);
        XFreePixmap_fn(display, source); XFreePixmap_fn(display, mask);
        require(created, "Cannot create mouse cursor");
        // A transparent native cursor prevents a duplicate arrow in software
        // mode, including kiosk X servers started with -nocursor.
        //
        // 软件模式隐藏原生箭头，避免双光标；也兼容以 -nocursor 启动的嵌入式 X Server。
        XDefineCursor_fn(display, window, created);
        if (mouse_cursor) XFreeCursor_fn(display, mouse_cursor);
        mouse_cursor = created;
    }
    void pointer(int x, int y, bool inside) {
        pointer_x = x; pointer_y = y;
        pointer_inside = inside && x >= 0 && y >= 0 && x < physical_width && y < physical_height;
        const auto logical = pointer_inside ? logicalPoint(x, y) : std::pair<int, int>{-1, -1};
        if (ui.pointer(logical.first, logical.second)) redraw = true;
        cursor_moved = software_cursor;
    }
    void queryPointer() {
        Window root = 0, child = 0; int root_x = 0, root_y = 0, x = 0, y = 0; unsigned mask = 0;
        const bool same_screen = XQueryPointer_fn(display, window, &root, &child, &root_x, &root_y, &x, &y, &mask);
        pointer(x, y, same_screen);
    }
    void ensureRotationRenderer() {
        if (destination_picture) return;
        if (!render_library)
            render_library = dlopen("libXrender.so.1", RTLD_NOW | RTLD_LOCAL);
        require(render_library, "Internal display rotation needs libXrender.so.1");
#define RLOAD(name) name##_fn = reinterpret_cast<decltype(name##_fn)>(dlsym(render_library, #name)); require(name##_fn, "Missing Xrender function: " #name)
        RLOAD(XRenderFindVisualFormat); RLOAD(XRenderCreatePicture); RLOAD(XRenderFreePicture);
        RLOAD(XRenderSetPictureTransform); RLOAD(XRenderComposite);
#undef RLOAD
        auto* format = XRenderFindVisualFormat_fn(display, visual); require(format, "Xrender does not support the desktop visual");
        destination_picture = XRenderCreatePicture_fn(display, window, format, 0, nullptr);
        require(destination_picture, "Cannot create rotated display target");
    }
    void updateLogicalSize() {
        const bool swap = DisplayTransform{rotation}.swapsAxes();
        width = int(std::ceil((swap ? physical_height : physical_width)/scale));
        height = int(std::ceil((swap ? physical_width : physical_height)/scale));
    }
    void syncRotation(const ViewState& state) {
        if (!embedded || !state.ready || rotation == state.settings.ui_rotation) return;
        if (state.settings.ui_rotation) ensureRotationRenderer();
        rotation = state.settings.ui_rotation;
        updateCursor();
        updateLogicalSize();
        pointer(pointer_x, pointer_y, pointer_inside);
        ui.render(state, width, height);
        redraw = true;
    }
    ~Impl() {
        if (source_picture) XRenderFreePicture_fn(display, source_picture);
        if (destination_picture) XRenderFreePicture_fn(display, destination_picture);
        destroyPreviewImage(); if (back_buffer) XFreePixmap_fn(display, back_buffer);
        if (input_context) XDestroyIC_fn(input_context); if (input_method) XCloseIM_fn(input_method);
        if (unicode_title_encoding != (iconv_t)-1) iconv_close(unicode_title_encoding);
        if (unicode_title_gc) XFreeGC_fn(display, unicode_title_gc);
        if (unicode_title_font) XFreeFont_fn(display, unicode_title_font);
        for (auto font : fonts) if (font) XFreeFontSet_fn(display, font);
        if (mouse_cursor) XFreeCursor_fn(display, mouse_cursor);
        if (gc) XFreeGC_fn(display, gc); if (window) XDestroyWindow_fn(display, window); if (display) XCloseDisplay_fn(display);
        if (render_library) dlclose(render_library); if (xext_library) dlclose(xext_library); if (library) dlclose(library);
    }
    unsigned long pixel(uint32_t rgb) const {
        if (visual->red_mask == 0xff0000 && visual->green_mask == 0xff00 && visual->blue_mask == 0xff) return rgb;
        auto channel = [](uint32_t v, unsigned long mask) { if (!mask) return 0UL; unsigned shift = 0; while (!((mask >> shift) & 1)) ++shift; return ((v * (mask >> shift) + 127) / 255 << shift) & mask; };
        return channel((rgb >> 16) & 255, visual->red_mask) | channel((rgb >> 8) & 255, visual->green_mask) | channel(rgb & 255, visual->blue_mask);
    }
    std::vector<XChar2b> fallbackGlyphs(const std::string& text, Font font) const {
        if (!unicode_title_gc || unicode_title_encoding == (iconv_t)-1 ||
                (font != Font::Title && font != Font::Caption && font != Font::LargeBold) ||
                std::none_of(text.begin(), text.end(), [](unsigned char c) { return c >= 0x80; })) return {};
        static_assert(sizeof(XChar2b) == 2);
        std::vector<XChar2b> glyphs(text.size());
        auto* input = const_cast<char*>(text.data());
        auto* output = reinterpret_cast<char*>(glyphs.data());
        size_t remaining_input = text.size(), remaining_output = glyphs.size() * sizeof(XChar2b);
        if (iconv(unicode_title_encoding, &input, &remaining_input, &output, &remaining_output) == size_t(-1)) return {};
        glyphs.resize(glyphs.size() - remaining_output / sizeof(XChar2b));
        return glyphs;
    }
    int measure(const std::string& text, Font font) const {
        const auto glyphs = fallbackGlyphs(text, font);
        if (!glyphs.empty())
            return XTextWidth16_fn(unicode_title_font, glyphs.data(), glyphs.size()) + (font == Font::Caption || font == Font::LargeBold);
        if (fonts[size_t(font)]) { XRectangle ink{}, logical{}; Xutf8TextExtents_fn(fonts[size_t(font)], text.c_str(), text.size(), &ink, &logical); return logical.width; }
        return int(text.size()) * 7;
    }
    void paintText(const Draw& draw, Rect clip) {
        const auto glyphs = fallbackGlyphs(draw.text, draw.font);
        if (!glyphs.empty()) {
            auto rectangle = xRectangle(clip);
            XSetClipRectangles_fn(display, unicode_title_gc, 0, 0, &rectangle, 1, Unsorted);
            XSetForeground_fn(display, unicode_title_gc, pixel(draw.color));
            XDrawString16_fn(display, back_buffer, unicode_title_gc, draw.bounds.x, draw.bounds.y, glyphs.data(), glyphs.size());
            // The embedded CJK bitmap font has only a regular face.
            if (draw.font == Font::Caption || draw.font == Font::LargeBold)
                XDrawString16_fn(display, back_buffer, unicode_title_gc, draw.bounds.x + 1, draw.bounds.y, glyphs.data(), glyphs.size());
            return;
        }
        XSetForeground_fn(display, gc, pixel(draw.color));
        if (const auto font = fonts[size_t(draw.font)])
            Xutf8DrawString_fn(display, back_buffer, font, gc, draw.bounds.x, draw.bounds.y, draw.text.c_str(), draw.text.size());
        else XDrawString_fn(display, back_buffer, gc, draw.bounds.x, draw.bounds.y, draw.text.c_str(), draw.text.size());
    }
    void box(const Draw& d, Drawable target = 0) {
        if (!target) target = back_buffer;
        const auto r = d.bounds; if (r.w <= 0 || r.h <= 0) return; const int radius = std::min({d.radius, r.w / 2, r.h / 2});
        XSetForeground_fn(display, gc, pixel(d.color));
        if (!radius) { XFillRectangle_fn(display, target, gc, r.x, r.y, r.w, r.h); return; }
        XFillRectangle_fn(display, target, gc, r.x + radius, r.y, r.w - radius * 2, r.h); XFillRectangle_fn(display, target, gc, r.x, r.y + radius, r.w, r.h - radius * 2);
        XFillArc_fn(display, target, gc, r.x, r.y, radius * 2, radius * 2, 90 * 64, 90 * 64);
        XFillArc_fn(display, target, gc, r.x + r.w - radius * 2, r.y, radius * 2, radius * 2, 0, 90 * 64);
        XFillArc_fn(display, target, gc, r.x, r.y + r.h - radius * 2, radius * 2, radius * 2, 180 * 64, 90 * 64);
        XFillArc_fn(display, target, gc, r.x + r.w - radius * 2, r.y + r.h - radius * 2, radius * 2, radius * 2, 270 * 64, 90 * 64);
    }
    void destroyPreviewImage() {
        if (!image) return;
        if (shared_image_attached) {
            XShmDetach_fn(display, &shared_image);
            XSync_fn(display, False);
            const auto address = shared_image.address;
            image->data = nullptr;
            image->f.destroy_image(image);
            shmdt(address);
            shmctl(shared_image.id, IPC_RMID, nullptr);
            shared_image = {};
            shared_image_attached = false;
        } else image->f.destroy_image(image);
        image = nullptr;
    }
    void createPreviewImage(int w, int h) {
        destroyPreviewImage();
        if (xext_library && !shared_memory_disabled) {
            shared_image = {};
            auto* shared = XShmCreateImage_fn(display, visual, depth, ZPixmap, nullptr, &shared_image, w, h);
            if (shared && shared->bits_per_pixel == 32) {
                const size_t bytes = static_cast<size_t>(shared->bytes_per_line) * shared->height;
                shared_image.id = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
                if (shared_image.id >= 0) {
                    shared_image.address = static_cast<char*>(shmat(shared_image.id, nullptr, 0));
                    shared_image.read_only = False;
                    if (shared_image.address != reinterpret_cast<char*>(-1)) {
                        shared->data = shared_image.address;
                        const bool attached = tryOptionalX11Request<Display, XErrorEvent>(display, XSetErrorHandler_fn, XSync_fn,
                            XNextRequest_fn, [&] { return XShmAttach_fn(display, &shared_image) != False; });
                        if (attached) {
                            // Remove the kernel name immediately. Both Xorg and
                            // the client keep their attachments, and a crash or
                            // service restart can no longer leak the segment.
                            //
                            // 立即删除内核名称；Xorg 与客户端仍保留各自连接，崩溃或服务重启后不再泄漏共享段。
                            shmctl(shared_image.id, IPC_RMID, nullptr);
                            image = shared;
                            shared_image_attached = true;
                            return;
                        }
                        shared_memory_disabled = true;
                        shared->data = nullptr;
                        shmdt(shared_image.address);
                    }
                    shmctl(shared_image.id, IPC_RMID, nullptr);
                }
                shared->data = nullptr;
            }
            if (shared) shared->f.destroy_image(shared);
            shared_image = {};
        }
        image = XCreateImage_fn(display, visual, depth, ZPixmap, 0, nullptr, w, h, 32, 0);
        require(image && image->bits_per_pixel == 32, "Unsupported X11 image format");
        image->data = static_cast<char*>(std::calloc(image->bytes_per_line, image->height));
        require(image->data, "Cannot allocate preview image");
    }
    void picture(const Draw& d) {
        const int w = d.bounds.w, h = d.bounds.h; if (!d.pixels || w < 1 || h < 1) return;
        if (!image || image->width != w || image->height != h) {
            createPreviewImage(w, h);
        }
        // XShm uploads remain asynchronous. Finish the previous frame before
        // reusing its shared storage; the local round trip is still much less
        // work than copying the complete image through the X11 socket.
        //
        // XShm 上传是异步的；复用共享缓冲前先完成上一帧，本地往返仍比经 X11 套接字复制完整图像更省。
        if (shared_image_attached && !shared_memory_disabled) XSync_fn(display, False);
        const bool native = d.x11_bgrx && d.source_width == w && d.source_height == h &&
            visual->red_mask == 0xff0000 && visual->green_mask == 0xff00 && visual->blue_mask == 0xff;
        if (native && !d.mirror) {
            for (int y = 0; y < h; ++y)
                std::memcpy(image->data + size_t(y) * image->bytes_per_line,
                    d.pixels + size_t(y) * w * 4, size_t(w) * 4);
        } else for (int y = 0; y < h; ++y) {
            auto* row = reinterpret_cast<uint32_t*>(image->data + size_t(y) * image->bytes_per_line);
            for (int x = 0; x < w; ++x) {
                int sx = x * d.source_width / w; if (d.mirror) sx = d.source_width - 1 - sx;
                const auto* p = d.pixels + (size_t(y * d.source_height / h) * d.source_width + sx) * 4;
                row[x] = native ? *reinterpret_cast<const uint32_t*>(p)
                    : d.x11_bgrx ? pixel(uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0])
                    : pixel(uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]);
            }
        }
        if (shared_image_attached && !shared_memory_disabled) {
            if (XShmPutImage_fn(display, back_buffer, gc, image, 0, 0, d.bounds.x, d.bounds.y, w, h, False))
                return;
            shared_memory_disabled = true;
        }
        XPutImage_fn(display, back_buffer, gc, image, 0, 0, d.bounds.x, d.bounds.y, w, h);
    }
    void present(Rect area) {
        if (!area.w || !area.h) return;
        if (rotation == 0 && scale == 1)
            XCopyArea_fn(display, back_buffer, window, gc, area.x, area.y, area.w, area.h, area.x, area.y);
        else XRenderComposite_fn(display, kPictOpSrc, source_picture, 0, destination_picture,
                                 area.x, area.y, 0, 0, area.x, area.y, area.w, area.h);
    }
    void drawCursor() {
        cursor_moved = false;
        cursor_area = {};
        if (!software_cursor || !pointer_inside) return;
        cursor.width = physical_width;
        cursor.height = physical_height;
        cursor.clip = {0, 0, physical_width, physical_height};
        cursor.draws.clear();
        cursor_area = cursor.mouseCursor(pointer_x, pointer_y, rotation);
        // The black and white runs never overlap. Batch them into two X11 requests.
        std::array<XRectangle, MouseCursorBitmap::width * MouseCursorBitmap::height> runs;
        for (uint32_t color : {0u, 0xffffffu}) {
            int count = 0;
            for (const auto& draw : cursor.draws) {
                if (draw.color == color) runs[count++] = xRectangle(draw.bounds);
            }
            if (count) {
                XSetForeground_fn(display, gc, pixel(color));
                XFillRectangles_fn(display, window, gc, runs.data(), count);
            }
        }
    }
    void paint(const ViewState& state, bool preview_due) {
        if (!window || !ui.open()) return;
        syncRotation(state);
        const bool same_frame = painted_revision == state.visual_revision && painted_preview == state.preview_sequence &&
            painted_frame == state.frame.get() && painted_camera_boxes == state.camera_boxes;
        const bool buffer_valid = back_buffer && width == buffer_width && height == buffer_height && rotation == buffer_rotation;
        if (buffer_valid) {
            if (cursor_moved) {
                // Move the arrow before the next preview upload. The back buffer has no cursor.
                present(cursor_area);
                drawCursor();
                XFlush_fn(display);
            }
            if (!redraw && (!preview_due || same_frame)) return;
        } else {
            if (source_picture) { XRenderFreePicture_fn(display, source_picture); source_picture = 0; }
            if (back_buffer) XFreePixmap_fn(display, back_buffer);
            back_buffer = XCreatePixmap_fn(display, window, width, height, depth); require(back_buffer, "Cannot create back buffer");
            buffer_width = width; buffer_height = height; buffer_rotation = rotation;
            if (rotation != 0 || scale != 1) {
                auto* format = XRenderFindVisualFormat_fn(display, visual);
                source_picture = XRenderCreatePicture_fn(display, back_buffer, format, 0, nullptr);
                require(source_picture, "Cannot create rotated scene source");
                RenderTransform transform{};
                const auto matrix = ScaledDisplayTransform{{rotation,width,height},scale}.inverseMatrix();
                for (int i = 0; i < 9; ++i) transform.matrix[i / 3][i % 3] = fixed(matrix[i]);
                XRenderSetPictureTransform_fn(display, source_picture, &transform);
            }
        }
        const auto& scene = ui.render(state, width, height);
        const auto* camera = state.rgbir ? state.rgbir->rgb.get() : state.frame.get();
        bool drew_camera = false;
        Rect previous_clip{};
        std::array<XSegment,256> segments{};
        std::array<XRectangle,256> rectangles{};
        std::array<XArc,256> dots{};
        for (size_t index = 0; index < scene.draws.size();) {
            const auto end = scene.batchEnd(index);
            const auto& d = scene.draws[index];
            const auto begin = index; index = end;
            const auto clip = d.clip.intersect({0, 0, width, height}); if (!clip.w || !clip.h) continue;
            if (clip.x != previous_clip.x || clip.y != previous_clip.y || clip.w != previous_clip.w || clip.h != previous_clip.h) {
                auto rectangle = xRectangle(clip);
                XSetClipRectangles_fn(display, gc, 0, 0, &rectangle, 1, Unsorted);
                previous_clip = clip;
            }
            if (d.kind == Draw::Line || d.kind == Draw::Dot || (d.kind == Draw::Box && !d.radius)) {
                XSetForeground_fn(display, gc, pixel(d.color));
                size_t count = 0;
                for (size_t item = begin; item < end; ++item) {
                    const auto r = scene.draws[item].bounds;
                    if (d.kind == Draw::Line) segments[count++] = {static_cast<short>(r.x),static_cast<short>(r.y),static_cast<short>(r.x+r.w),static_cast<short>(r.y+r.h)};
                    else if (r.w > 0 && r.h > 0) {
                        if (d.kind == Draw::Dot) dots[count++] = {static_cast<short>(r.x),static_cast<short>(r.y),static_cast<unsigned short>(r.w),static_cast<unsigned short>(r.h),0,360*64};
                        else rectangles[count++] = xRectangle(r);
                    }
                }
                if (count && d.kind == Draw::Line) {
                    XSetLineAttributes_fn(display, gc, d.line_width, LineSolid, CapRound, JoinRound);
                    XDrawSegments_fn(display, back_buffer, gc, segments.data(), count);
                } else if (count && d.kind == Draw::Dot) XFillArcs_fn(display, back_buffer, gc, dots.data(), count);
                else if (count) XFillRectangles_fn(display, back_buffer, gc, rectangles.data(), count);
            }
            else if (d.kind == Draw::Box) box(d);
            else if (d.kind == Draw::Image) {
                picture(d);
                if (camera && d.pixels && d.pixels == camera->rgba.data() && d.bounds.w > 0 && d.bounds.h > 0)
                    drew_camera = true;
            }
            else paintText(d, clip);
        }
        XSetClipMask_fn(display, gc, None);
        present({0, 0, physical_width, physical_height});
        drawCursor();
        XFlush_fn(display);
        // A redraw of the same pixels must not count as a new camera frame.
        if (drew_camera) presented_sequence = state.rgbir ? state.rgbir->preview_sequence : state.preview_sequence;
        painted_revision = state.visual_revision; painted_preview = state.preview_sequence;
        painted_camera_boxes = state.camera_boxes;
        painted_frame = state.frame.get(); redraw = false;
        if (paintingNotice) {
            if ((paintingNotice & 0xffff) == HIFACE_ACCESS_NOTICE_UPGRADE)
                noticeReceipt = (paintingNotice << 2) | 1;
            else {
                visibleDialog = paintingNotice;
                noticeReceipt = (paintingNotice << 2) | HIFACE_ACCESS_NOTICE_DIALOG_VISIBLE;
            }
            paintingNotice = 0;
        }
    }
    void key(XKeyEvent& event, const ViewState& state) {
        char buffer[256]{}; KeySym symbol = 0; Status status = 0;
        int count = input_context ? Xutf8LookupString_fn(input_context, &event, buffer, sizeof(buffer), &symbol, &status) : lookup(&event, buffer, sizeof(buffer), &symbol, nullptr);
        if (count < 0 || count > int(sizeof(buffer))) count = 0;
        const bool ctrl = event.state & ControlMask, shift = event.state & ShiftMask;
        if (ctrl && (symbol == 'v' || symbol == 'V') && !ui.focusedField().empty()) { paste_target = ui.focusedField(); XConvertSelection_fn(display, clipboard, utf8, paste_property, window, event.time); return; }
        if (ctrl && (symbol == 'c' || symbol == 'C')) { const auto text = ui.selectedText(); if (!text.empty()) { clipboard_text = text; XSetSelectionOwner_fn(display, clipboard, window, event.time); } else ui.key(Key::Copy,"",shift,state);return; }
        Key key = Key::Text;
        if (ctrl && (symbol == 'a' || symbol == 'A')) key = Key::SelectAll;
        else if (ctrl && (symbol == 'o' || symbol == 'O')) key = Key::OpenPhoto;
        else if (ctrl && symbol == 0xff50) key = Key::HomePage;
        else switch (symbol) {
            case 0xff1b: key = Key::Escape; break; case 0xff0d: key = Key::Enter; break; case 0xff08: key = Key::Backspace; break; case 0xffff: key = Key::Delete; break;
            case 0xff51: key = Key::Left; break; case 0xff53: key = Key::Right; break; case 0xff52: key = Key::Up; break; case 0xff54: key = Key::Down; break; case 0xff55: key = Key::PreviousPage; break; case 0xff56: key = Key::NextPage; break; case 0xff50: key = Key::Home; break; case 0xff57: key = Key::End; break;
            case 0xff09: case 0xfe20: key = Key::Tab; break;
            case 0xffbe: key = Key::Page1; break; case 0xffbf: key = Key::Page2; break; case 0xffc0: key = Key::Page3; break; case 0xffc1: key = Key::Page4; break; case 0xffc2: key = ctrl ? Key::Page5 : Key::Refresh; break;
            default: if (ctrl) return;
        }
        if (key != Key::Text || count) ui.key(key, std::string(buffer, count), shift, state);
    }
    void selection(const XSelectionRequestEvent& request) {
        const auto property = request.property ? request.property : request.target; XEvent reply{}; auto& e = reply.xselection;
        e.type = SelectionNotify; e.display = display; e.requestor = request.requestor; e.selection = request.selection; e.target = request.target; e.time = request.time; e.property = None;
        if (request.target == targets) { const Atom types[] = {targets, utf8}; XChangeProperty_fn(display, request.requestor, property, atom_type, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(types), 2); e.property = property; }
        else if (request.target == utf8 || request.target == string_type && std::all_of(clipboard_text.begin(), clipboard_text.end(), [](unsigned char c) { return c < 128; })) {
            XChangeProperty_fn(display, request.requestor, property, request.target, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(clipboard_text.data()), clipboard_text.size()); e.property = property;
        }
        XSendEvent_fn(display, request.requestor, False, 0, &reply); XFlush_fn(display);
    }
    std::pair<int, int> logicalPoint(int x, int y) const {
        return ScaledDisplayTransform{{rotation,width,height},scale}.logicalPoint(x,y);
    }
};
DesktopWindow::DesktopWindow(AccessErrorMapper mapper, WindowNoticeApi notices) : impl_(new Impl(mapper, notices)) {
    impl_->initialize();
    if (!notices.setPresenter) return;
    notices.setPresenter([](void* data) -> int32_t {
        auto* window = static_cast<Impl*>(data);
        window->finishNotice();
        return window->foreground.load() && window->canPresentNotice.load();
    }, [](void* data, uint64_t ticket) {
        static_cast<Impl*>(data)->incomingNotice.store(ticket);
    }, impl_.get());
}
DesktopWindow::~DesktopWindow() {
    if (!impl_->notices.setPresenter) return;
    impl_->finishNotice();
    impl_->notices.setPresenter(nullptr, nullptr, nullptr);
}
bool DesktopWindow::open() const { return impl_->window && impl_->ui.open(); }
bool DesktopWindow::watchingSearch(const ViewState& state) const { return open() && impl_->ui.watchingSearch(state); }
uint64_t DesktopWindow::presentedSequence() const { return impl_->presented_sequence; }
void DesktopWindow::paint(const ViewState& state, bool preview_due) {
    impl_->receiveNotice();
    impl_->paint(state, preview_due);
    impl_->canPresentNotice = impl_->ui.canShowAccessNotice();
}
void DesktopWindow::waitForInput(int timeout_ms) {
    if (timeout_ms <= 0) return;
    auto& ui = *impl_;
    using namespace std::chrono;
    if (!ui.software_cursor) {
        std::this_thread::sleep_for(milliseconds(timeout_ms));
        return;
    }
    constexpr auto input_interval = milliseconds(16);
    const auto deadline = steady_clock::now() + milliseconds(timeout_ms);
    pollfd connection{ConnectionNumber(ui.display), POLLIN, 0};
    if (!ui.XPending_fn(ui.display) && ::poll(&connection, 1, timeout_ms) <= 0) return;
    // Keep motion bursts near display cadence without delaying the next scheduled preview.
    std::this_thread::sleep_until(std::min(deadline, ui.last_input_wake + input_interval));
    ui.last_input_wake = steady_clock::now();
}
void DesktopWindow::smokePage(unsigned index) { impl_->ui.pageForSmoke(index); impl_->redraw = true; }
std::vector<Command> DesktopWindow::events(const ViewState& state) {
    auto& ui = *impl_;
    const auto now = std::chrono::steady_clock::now();
    const auto showWebsiteToast = [&] {
        ui.website_toast_until = now + std::chrono::seconds(3);
        ui.ui.showWebsiteToast(true);
        ui.redraw = true;
    };
    if (ui.website_toast_until != std::chrono::steady_clock::time_point{} && now >= ui.website_toast_until) {
        ui.website_toast_until = {};
        ui.ui.showWebsiteToast(false);
        ui.redraw = true;
    }
    const auto launchFailed = [&](bool video) {
        if (video) { ui.ui.reportVideoOpenError(false); ui.redraw = true; }
        else showWebsiteToast();
    };
    auto& launches = ui.launches;
    launches.erase(std::remove_if(launches.begin(), launches.end(), [&](const auto& launch) {
        int status = 0;
        const auto result = waitpid(launch.pid, &status, WNOHANG);
        if (result == 0 || (result < 0 && errno == EINTR)) return false;
        if (result < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) launchFailed(launch.video);
        return true;
    }), launches.end());
    ui.syncRotation(state);
    // Leave time for the next paint and heartbeat even if touch motion keeps
    // arriving. Xlib retains pending events, including releases, in order.
    constexpr int events_per_frame = 128;
    for (int handled = 0; handled < events_per_frame && ui.XPending_fn(ui.display); ++handled) {
        XEvent event{}; ui.XNextEvent_fn(ui.display, &event); if (ui.XFilterEvent_fn(&event, ui.window)) continue;
        if (event.type != MotionNotify || !ui.software_cursor || (event.xmotion.state & Button1Mask))
            ui.redraw = true;
        if (event.type == ClientMessage && static_cast<Atom>(event.xclient.data.l[0]) == ui.delete_window) ui.ui.requestClose(state);
        if (event.type == DestroyNotify) { ui.window = 0; break; }
        if (event.type == FocusIn || (event.type == MapNotify && ui.embedded)) ui.foreground = true;
        if (event.type == FocusOut || event.type == UnmapNotify) {
            ui.foreground = false;
            ui.ui.clearAccessNotice();
            ui.accessToastUntil = {};
        }
        if (event.type == FocusIn && ui.input_context) ui.XSetICFocus_fn(ui.input_context);
        if (event.type == FocusOut) {
            if (ui.input_context) ui.XUnsetICFocus_fn(ui.input_context);
            ui.ui.cancelNavigationPress();
        }
        if (event.type == ConfigureNotify) {
            const bool swap = DisplayTransform{ui.rotation}.swapsAxes();
            const int min_physical_width = swap ? ui.min_height : ui.min_width;
            const int min_physical_height = swap ? ui.min_width : ui.min_height;
            ui.physical_width = std::max(min_physical_width, event.xconfigure.width);
            ui.physical_height = std::max(min_physical_height, event.xconfigure.height);
            if(!ui.embedded && ui.rotation==0){
                // Accept the window manager's maximized work area; initial margins are not resize limits.
                //
                // 接受窗口管理器的最大化工作区，不能把启动时的边距当成缩放上限。
                const auto size=landscapeSize(event.xconfigure.width,event.xconfigure.height,
                    std::max(ui.available_width,event.xconfigure.width),std::max(ui.available_height,event.xconfigure.height),ui.scale);
                ui.physical_width=size.width;ui.physical_height=size.height;
            }
            ui.updateLogicalSize();
            if (ui.physical_width != event.xconfigure.width || ui.physical_height != event.xconfigure.height)
                ui.XResizeWindow_fn(ui.display, ui.window, ui.physical_width, ui.physical_height);
            ui.queryPointer();
            ui.ui.render(state, ui.width, ui.height);
        }
        try {
            if (event.type == EnterNotify) ui.pointer(event.xcrossing.x, event.xcrossing.y, true);
            if (event.type == LeaveNotify) ui.pointer(event.xcrossing.x, event.xcrossing.y, false);
            if (event.type == MotionNotify) {
                ui.pointer(event.xmotion.x, event.xmotion.y, true);
                if (event.xmotion.state & Button1Mask) {
                    const auto point=ui.logicalPoint(event.xmotion.x,event.xmotion.y);
                    if(ui.reference_press_pending && (std::abs(point.first-ui.reference_press_x)>12 || std::abs(point.second-ui.reference_press_y)>12))
                        ui.reference_press_pending=false;
                    ui.ui.drag(point.first,point.second,state);
                }
            }
            if (event.type == ButtonRelease) {
                if (event.xbutton.button == Button1) {
                    ui.pointer(event.xbutton.x, event.xbutton.y, true);
                    const auto point = ui.logicalPoint(event.xbutton.x, event.xbutton.y);
                    ui.ui.finishNavigationPress(point.first, point.second, state);
                    if(ui.reference_press_pending) {
                        const bool still=ui.pointer_inside && std::abs(point.first-ui.reference_press_x)<=12 && std::abs(point.second-ui.reference_press_y)<=12;
                        if(still && event.xbutton.time-ui.reference_press_time>=500)ui.ui.longPress(point.first,point.second,state);
                        else if(still)ui.ui.click(point.first,point.second,state);
                        ui.reference_press_pending=false;
                    }
                }
                ui.ui.releasePointer(&state);
            }
            if (event.type == KeyPress) ui.key(event.xkey, state);
            if (event.type == ButtonPress) {
                // A click may arrive before motion, or in the same batch as
                // a menu/resize. Hit-test the current layout at its own position.
                //
                // 点击可先于移动事件，或与菜单/缩放同批到达；按本次坐标和当前布局命中控件。
                ui.pointer(event.xbutton.x, event.xbutton.y, true);
                ui.ui.render(state, ui.width, ui.height);
                const auto point = ui.logicalPoint(event.xbutton.x, event.xbutton.y);
                if (ui.pointer_inside && event.xbutton.button == Button1) {
                    // Embedded X11 sessions may have no window manager to focus
                    // the clicked window before typing into an input field.
                    //
                    // 无窗口管理器的嵌入式 X11 会话也能点击取得键盘输入焦点。
                    ui.XSetInputFocus_fn(ui.display, ui.window, RevertToParent, event.xbutton.time);
                    if(ui.ui.defersClick(point.first,point.second)) {
                        ui.reference_press_pending=true;ui.reference_press_x=point.first;ui.reference_press_y=point.second;
                        ui.reference_press_time=event.xbutton.time;
                        ui.ui.beginDeferredClick(point.first);
                    } else if (!ui.ui.beginNavigationPress(point.first, point.second)) {
                        ui.ui.click(point.first, point.second, state);
                    }
                }
                if (ui.pointer_inside && (event.xbutton.button == Button4 || event.xbutton.button == Button5))
                    ui.ui.scroll(event.xbutton.button == Button4 ? -1 : 1, point.first, point.second, state);
            }
            if (event.type == SelectionRequest) ui.selection(event.xselectionrequest);
            if (event.type == SelectionClear) ui.clipboard_text.clear();
            if (event.type == SelectionNotify && event.xselection.property == ui.paste_property) {
                Atom type = 0; int format = 0; unsigned long count = 0, remaining = 0; unsigned char* value = nullptr;
                if (ui.XGetWindowProperty_fn(ui.display, ui.window, ui.paste_property, 0, 1024, True, ui.utf8, &type, &format, &count, &remaining, &value) == Success && type == ui.utf8 && format == 8 && !remaining && value) ui.ui.paste(std::string(reinterpret_cast<char*>(value), count), ui.paste_target);
                if (value) ui.XFree_fn(value); ui.XDeleteProperty_fn(ui.display, ui.window, ui.paste_property); ui.paste_target.clear();
            }
        } catch (const DemoError& error) { ui.ui.reportError(error.message); }
        catch (const std::exception& error) { ui.ui.reportError(error.what()); }
    }
    auto commands = ui.ui.takeCommands();
    commands.erase(std::remove_if(commands.begin(), commands.end(), [&](const Command& command) {
        if (command.type == "share-video") {
            static VideoChooser chooser;
            if (!chooser.show(ui.window, command.values.front())) ui.ui.reportVideoOpenError(true);
            ui.redraw = true;
            return true;
        }
        if (command.type == "open-website" || command.type == "open-video") {
            const bool video = command.type == "open-video";
            char opener[] = "xdg-open";
            std::string url = command.values.front();
            char* args[] = {opener, url.data(), nullptr};
            pid_t pid = 0;
            if (posix_spawnp(&pid, opener, nullptr, nullptr, args, environ) == 0) {
                launches.push_back({pid, video});
                ui.website_toast_until = {};
                ui.ui.showWebsiteToast(false);
                ui.redraw = true;
            } else {
                launchFailed(video);
            }
            return true;
        }
        if (command.type == "copy-text" && !command.values.empty()) {
            ui.clipboard_text = command.values.front();
            ui.XSetSelectionOwner_fn(ui.display, ui.clipboard, ui.window, CurrentTime);
            return true;
        }
        if (command.type != "settings") return false;
        try {
            if (parseSettings(command.fields).ui_rotation && ui.embedded) ui.ensureRotationRenderer();
            return false;
        } catch (const DemoError& error) { ui.ui.rejectSettings(error.message); return true; }
    }), commands.end());
    return commands;
}
}
