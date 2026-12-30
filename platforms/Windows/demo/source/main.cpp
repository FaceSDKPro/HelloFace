#include "ui_language.h"
#include "app.h"
#include "camera_preferences.h"
#include "camera_zoom.h"
#include "win_util.h"
#include "theme.h"
#include "image_search_view.h"
#include "enrollment_draft.h"
#include "search_power.h"
#include "search_overlay.h"
#include "ui_geometry.h"
#include "workflow_state.h"
#include "face_photo_store.h"
#include "protected_text.h"
#include "prompt_speech.h"
#include "window_snapshot.h"
#include "import_presentation.h"
#include <wtsapi32.h>
#include <dbt.h>
#include <unordered_map>
#include <unordered_set>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <chrono>
#include <iomanip>
#include <iterator>
#include <numeric>
#include <random>
#include <sstream>
#include <utility>
#include <windowsx.h>


namespace {
using namespace hiface_demo;
constexpr UINT kReturnAfterSave = WM_APP + 21;
constexpr UINT_PTR kWebsiteToastTimer = 1;
constexpr UINT_PTR kDisplayTimer = 2, kGalleryQueryTimer = 3;
constexpr UINT_PTR kSnapshotTimer = 4;
constexpr UINT_PTR kSearchCopyTimer = 5, kGalleryCopyTimer = 6;
constexpr UINT_PTR kDeviceChangeTimer = 7;
constexpr int kNoActionPreset = 0;
constexpr int kCustomActionPreset = 7;

bool chineseUi() {
    return uiLanguage() == UiLanguage::Chinese;
}

int uiMessageBox(HWND window, LPCWSTR text, LPCWSTR caption, UINT type) {
    const WORD language = chineseUi() ? MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED)
                                     : MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    return MessageBoxExW(window, text, caption, type, language);
}

// Invoke Explorer's ModernSharing handler directly so other context-menu verbs cannot run.
bool shareVideo(HWND window, const std::filesystem::path& video) {
    using Microsoft::WRL::ComPtr;
    constexpr CLSID modernSharing{0xe2bf9676, 0x5f8f, 0x435c, {0x97, 0xeb, 0x11, 0x60, 0x7a, 0x5b, 0xed, 0xf7}};
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    ComPtr<IShellExtInit> handler;
    ComPtr<IContextMenu> commands;
    if (FAILED(SHCreateItemFromParsingName(video.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        FAILED(item->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(&data))) ||
        FAILED(CoCreateInstance(modernSharing, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&handler))) ||
        FAILED(handler->Initialize(nullptr, data.Get(), nullptr)) || FAILED(handler.As(&commands))) return false;
    HMENU menu = CreatePopupMenu();
    if (!menu) return false;
    const auto result = commands->QueryContextMenu(menu, 0, 1, 0x7fff, CMF_NORMAL);
    const bool available = SUCCEEDED(result) && HRESULT_CODE(result) == 1 &&
        !(GetMenuState(menu, 1, MF_BYCOMMAND) & (MF_DISABLED | MF_GRAYED));
    CMINVOKECOMMANDINFO invoke{};
    invoke.cbSize = sizeof(invoke);
    invoke.hwnd = window;
    invoke.lpVerb = MAKEINTRESOURCEA(0);
    invoke.nShow = SW_SHOWNORMAL;
    const bool opened = available && SUCCEEDED(commands->InvokeCommand(&invoke));
    DestroyMenu(menu);
    return opened;
}

void showVideoActions(HWND window, const std::filesystem::path& video) {
    const auto title = uiText(L"录制视频");
    const auto warn = [&](LPCWSTR message) { uiMessageBox(window, message, title, MB_OK | MB_ICONWARNING); };
    if (video.empty()) { warn(uiText(L"视频保存失败。")); return; }
    enum { DeleteVideo = 100, PreviewVideo, ShareVideo };
    const TASKDIALOG_BUTTON buttons[] = {
        {DeleteVideo, uiText(L"删除")}, {PreviewVideo, uiText(L"预览")}, {ShareVideo, uiText(L"分享")}
    };
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize = sizeof(dialog);
    dialog.hwndParent = window;
    dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    dialog.pszWindowTitle = title;
    dialog.pszMainInstruction = uiText(L"视频已录制，请选择操作");
    dialog.cButtons = static_cast<UINT>(std::size(buttons));
    dialog.pButtons = buttons;
    dialog.nDefaultButton = PreviewVideo;
    int choice = IDCANCEL;
    if (FAILED(TaskDialogIndirect(&dialog, &choice, nullptr, nullptr))) return;
    if (choice == DeleteVideo && !DeleteFileW(video.c_str())) warn(uiText(L"视频删除失败。"));
    if (choice == PreviewVideo && reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", video.c_str(),
            nullptr, nullptr, SW_SHOWNORMAL)) <= 32) warn(uiText(L"视频无法播放。"));
    if (choice == ShareVideo && !shareVideo(window, video)) warn(uiText(L"视频分享失败。"));
}

std::wstring aboutTitle() {
    return std::wstring(chineseUi() ? uiText(L"关于 HelloFace SDK ") : L"About HelloFace SDK ") + widen(HIFACE_DEMO_SDK_VERSION);
}
// Win32 control/message identifiers routed by the UI thread; values are not SDK operation or result
// codes.
//
// UI 线程分派的 Win32 控件/消息标识，数值不是 SDK 操作或结果码。
enum Control {
    Device = 100, RefreshDevices, Open, Close, Resolution, Rotation, Mirror, Apply, Logs, Help,
    PersonId, Group, Tag, MaxFaces, Details, SearchMode, Silent, Threshold, RgbThreshold, Interval, Timeout,
    Actions, CustomActions, Multiple, StartFlow, Enroll, Cancel, Pause, PickA, PickB,
    ImageReference, ImportReference, ExportFeature, ExportPreview, ImageEnroll,
    RefreshGallery, NextPage, DeletePerson, UpdatePerson,
    ImportImages, PickSearchImage, SearchImageAgain, GoGallery, SearchGuide, SaveEnrollment, People, Status = kStatusControl, Metrics, Primary,
    SearchResults, SearchCaption, CopySearch, Back = kBackControl, Parameters = kParametersControl, HomePrevious = kHomePreviousControl, HomeNext = kHomeNextControl,
    QueryId = 920, LookupPerson, ClearQuery, GalleryMenu, ResetSearch, CancelSettings, ImportSynthetic, SaveReference, ReferenceChoice, ShowFlowResult,
    DetectionBoxes, CameraZoom, CameraZoomLabel, CameraZoomReset, DefaultDevice, DefaultDeviceLabel, ImportImageUrls, DetectionShutter,
    GalleryAdd = 970, GalleryCopy, ImportHeading, ImportDetails, ImportBar, ImportAction,
    ComparisonClearA = 980, ComparisonClearB, ComparisonSummary, ComparisonNote, ComparisonThresholdHint, ParameterErrorHint, IntervalHint,
    RecognitionVerifyVideo = 4898, RecognitionLiveVideo,
    RecognitionSilent = 4900, RecognitionVerifyActions, RecognitionVerifyBlink, RecognitionVerifyMouth,
    RecognitionVerifyShake, RecognitionVerifyNod, RecognitionLiveActions, RecognitionLiveBlink, RecognitionLiveMouth,
    RecognitionLiveShake, RecognitionLiveNod, RecognitionStart, RecognitionAlbum, RecognitionAdd, RecognitionScroll, RecognitionPageScroll,
    RecognitionReferenceBase = 8000,
    HomeVersion = 4998, WebsiteToast, ParameterPane = 5000, RecognitionViewport, NavBase = 6000, HomeBase = 7000
};
constexpr int kLabelOffset = 1000;
// Demo presentation status also covers cancellation and technical errors.
//
// Demo 展示状态也包含取消和技术错误。
enum class DemoFlowOutcome { Passed, Rejected, Canceled, Error };
RECT workingArea(HWND window) {
    MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) return monitor.rcWork;
    RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0); return area;
}
WindowSize fittedWindow(HWND window,int width,int height,bool responsive=false){
    const UINT dpi=GetDpiForWindow(window)?GetDpiForWindow(window):96;
    RECT frame{};const auto restored_style=static_cast<DWORD>(GetWindowLongPtrW(window,GWL_STYLE))&~(WS_MAXIMIZE|WS_MINIMIZE);
    AdjustWindowRectExForDpi(&frame,restored_style,FALSE,static_cast<DWORD>(GetWindowLongPtrW(window,GWL_EXSTYLE)),dpi);
    const int dx=frame.right-frame.left,dy=frame.bottom-frame.top;const auto work=workingArea(window);
    const auto fit=responsive?responsiveWindowSize:standardWindowSize;
    const auto size=fit(MulDiv(std::max(1,width-dx),96,dpi),MulDiv(std::max(1,height-dy),96,dpi),MulDiv(std::max(1,static_cast<int>(work.right-work.left)-dx),96,dpi),MulDiv(std::max(1,static_cast<int>(work.bottom-work.top)-dy),96,dpi));
    return {MulDiv(size.width,dpi,96)+dx,MulDiv(size.height,dpi,96)+dy};
}
std::wstring searchThresholdText(float threshold);
const auto defaultRgbThresholdText = searchThresholdText(HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD);
const auto defaultSearchIntervalText = std::to_wstring(hiface::SearchOptions{}.interval_ms);

// UI-thread owner of controls, drafts, dialogs, and rendered snapshots. App is the asynchronous worker
// boundary: submit value commands and render current snapshots instead of invoking SDK/database work from
// window events.
// Face occlusion detection is in beta testing.
//
// UI 线程持有控件、草稿、弹窗及展示快照；App 是异步工作线程边界，窗口事件提交值命令并读取当前快照，不直接执行 SDK/数据库任务。
// 人脸遮挡检测Beta验证中。
struct Ui {
    // Per-page editable form values retained independently of the last settings snapshot accepted by the
    // worker.
    //
    // 按页面保留的可编辑表单值，独立于工作线程最后接纳的设置快照。
    struct Draft {
        std::wstring max_faces = L"3", threshold = L"0.80", rgb_threshold = defaultRgbThresholdText, actions = L"2,1", interval = defaultSearchIntervalText, timeout = L"3000";
        std::wstring id = L"person-001", group, tag;
        int action_preset = 6, search_mode = 0;
        bool silent = true, multiple = false, detailed = true;
    };
    // Pointer-gesture context preserving the pressed Face ID, view generation, and horizontal-swipe
    // state until release.
    //
    // 保留按下时 Face ID、页面代次及水平滑动状态直到释放的指针手势上下文。
    struct ReferencePress {
        HWND tile;
        std::string id;
        uint64_t generation;
        ReferenceSwipe swipe;
    };
    Theme theme;
    ImageSearchView image_search;
    HWND pane = nullptr, recognition_viewport = nullptr;
    std::vector<HWND> layout_controls;
    RECT canvas{}, parameters{};
    int scroll = 0, content_height = 0, view_height = 0;
    // pending_command tracks the worker reply. search_request_generation identifies the current photo search.
    uint64_t pending_command = 0, search_request_generation = 0;
    uint64_t rendered_controls_revision = 0;
    bool display_timer = false;
    bool creating = true, dirty = false, rendering_list = false;
    Page page = Page::Home;
    PageHistory history;
    // Index of the first visible reference tile and capacity of the horizontal strip.
    int recognition_offset = 0;
    int recognition_visible = 1;
    // Avoid posting duplicate navigation while a flow result is on its way back to the recognition page.
    bool recognition_return_pending = false;
    // Keep the outcome and optional terminal image available after the worker leaves the camera page.
    DemoFlowOutcome recognition_outcome = DemoFlowOutcome::Canceled;
    RecognitionResultText recognition_result;
    std::shared_ptr<const Image> recognition_result_frame;
    UiRect recognition_strip;
    std::optional<ReferencePress> reference_press;
    std::shared_ptr<const FaceThumbnails> recognition_photos;
    std::vector<std::string> visible_reference_ids;
    uint64_t reference_photo_view=0;
    bool parameters_open = false;
    bool capture_preview = false;
    bool focus_capture_id = false;
    bool album_reference = false; // The shared reference preview hides camera controls for album input.
    // Handle each completed flow once.
    uint64_t handled_flow_completion = 0;
    std::shared_ptr<const std::vector<std::string>> rendered_reference_ids=std::make_shared<const std::vector<std::string>>();
    // Suppress an old score immediately after admission, before the worker acknowledges a slot edit.
    std::array<uint64_t,2> comparison_requests{};
    uint64_t comparison_run = 0;
    int comparison_hover = -1;
    int comparison_pressed = -1;
    RECT comparison_click_area{};
    uint64_t close_settings_after = 0;
    bool gallery_append_queued = false;
    bool metadata_editor_open = false;
    uint64_t dismissed_import = 0, stopping_import = 0;
    bool import_panel = false, import_marquee = false;
    std::optional<GalleryLayout> gallery_layout;
    int gallery_icon_height=0;
    int home_scroll = 0;
    WheelMotion page_wheel, strip_wheel;
    int home_focus = 0;
    // Command IDs for returning after a successful gallery or 1:1 reference write. Zero means no return requested.
    uint64_t return_after_save = 0, return_after_reference = 0;
    unsigned initial_camera = 0;
    std::filesystem::path snapshot_directory;
    std::vector<std::filesystem::path> snapshot_samples;
    bool snapshot_all_pages = false, snapshot_sample_failed = false;
    unsigned snapshot_step = 0, snapshot_sample_step = 0;
    ULONGLONG snapshot_deadline = 0;
    std::string default_camera_link;
    std::shared_ptr<const CameraList> camera_list = std::make_shared<CameraList>();
    bool temporary_camera_selected = false;
    std::shared_ptr<const GalleryRows> rendered_gallery=emptyGalleryRows();
    std::array<Draft, kPageCount> drafts;
    int invalid_field = 0;
    std::wstring parameter_notice;
    std::wstring last_search_results;
    Control search_action = Open;
    std::optional<CameraSearchLayout> search_layout;
    bool parameters_only=false;
    std::optional<FaceFlowLayout> flow_layout;
    bool search_overlay_fresh = false;
    SearchOverlay search_overlay;
    std::shared_ptr<const Snapshot> search_snapshot;
    bool search_has_caption = false;
    struct SearchLabel { std::wstring text; SIZE extent{}; };
    std::array<SearchLabel,HIFACE_SEARCH_MAX_FACES> search_labels;
    PromptSpeech speech;
    uint64_t speech_generation = 0;
    bool minimized = false, session_locked = false, system_sleeping = false;
    bool system_window_transition=false;
    int content_offset=0,header_left=24,header_right=24,guide_subtitle_left=0;
    int card_top = 160, main_left = 24, parameter_width = 296;
    bool isCurrent(const Snapshot& state) const {
        return state.settings.page == page && state.view_generation == app.generation;
    }
    // Last member dies first: stop/join even on exceptions before releasing UI state.
    //
    // 最后声明、最先析构：异常退出也先停止工作线程，再释放主题与页面状态。
    HIMAGELIST face_icons = nullptr;
    ~Ui() { if (face_icons) ImageList_Destroy(face_icons); }
    App app;
};
bool inRecognitionViewport(int id) {
    return (id >= RecognitionVerifyVideo && id <= RecognitionScroll) ||
        (id >= RecognitionReferenceBase && id < RecognitionReferenceBase + 24);
}
HWND child(HWND window, int id) {
    if (inRecognitionViewport(id)) return GetDlgItem(GetDlgItem(window, RecognitionViewport), id);
    if (const auto direct = GetDlgItem(window, id)) return direct;
    return GetDlgItem(GetDlgItem(window, ParameterPane), id);
}
LRESULT send(HWND window, int id, UINT message, WPARAM wparam, LPARAM lparam) { return SendMessageW(child(window, id), message, wparam, lparam); }
std::wstring text(HWND window, int id) {
    HWND control = child(window, id);
    const auto length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1); value.resize(length); return value;
}
void setText(HWND window, int id, const std::wstring& value) {
    // Unchanged captions must not invalidate controls or emit edit notifications on every camera frame.
    if (text(window, id) != value) SetWindowTextW(child(window, id), value.c_str());
}
void copyWithFeedback(HWND window, int id, UINT_PTR timer, const std::wstring& value) {
    bool copied = false;
    if (OpenClipboard(window)) {
        if (auto memory = GlobalAlloc(GMEM_MOVEABLE, (value.size()+1)*sizeof(wchar_t))) {
            if (auto data = static_cast<wchar_t*>(GlobalLock(memory))) {
                std::copy_n(value.c_str(), value.size()+1, data);
                GlobalUnlock(memory);
                copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
            }
            if (!copied) GlobalFree(memory);
        }
        CloseClipboard();
    }
    setText(window,id,uiText(copied ? L"已复制" : L"复制失败"));
    SetTimer(window,timer,1600,nullptr);
}
bool checked(HWND window, int id) { return send(window, id, BM_GETCHECK, 0, 0) == BST_CHECKED; }
void checkBox(HWND window, int id, bool value) { send(window, id, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0); }
int actionToggle(bool verification) { return verification ? RecognitionVerifyActions : RecognitionLiveActions; }
int firstRecognitionAction(bool verification) { return verification ? RecognitionVerifyBlink : RecognitionLiveBlink; }
bool hasRecognitionAction(HWND window, bool verification) {
    const int first = firstRecognitionAction(verification);
    for (int i = 0; i < 4; ++i)
        if (checked(window, first + i)) return true;
    return false;
}
int selection(HWND window, int id) { return static_cast<int>(send(window, id, CB_GETCURSEL, 0, 0)); }
struct ParameterError : std::runtime_error {
    int field;
    ParameterError(int field, const std::wstring& message) : std::runtime_error(utf8(message)), field(field) {}
};
std::wstring numericParameterText(HWND window, int id) {
    auto value = text(window, id);
    // Chinese IMEs can enter full-width digits and punctuation in numeric parameters.
    for (auto& ch : value) {
        if (ch >= L'！' && ch <= L'～') ch = static_cast<wchar_t>(L'!' + (ch - L'！'));
        else if (ch == L'\u3000') ch = L' ';
    }
    const auto last = value.find_last_not_of(L" \t\r\n");
    if (last != std::wstring::npos) value.resize(last + 1);
    return value;
}
unsigned integer(HWND window, int id, unsigned minimum, unsigned maximum) {
    try {
        const auto value = numericParameterText(window, id); size_t end = 0;
        const auto parsed = std::stoll(value, &end);
        if ((id == Interval || id == Timeout) && end == value.size())
            return static_cast<unsigned>(std::clamp<long long>(parsed, minimum, maximum));
        if (end == value.size() && parsed >= minimum && parsed <= maximum) return static_cast<unsigned>(parsed);
    } catch (const std::exception&) {}
    if (id == Interval) throw ParameterError(id, uiText(L"匹配后间隔请输入整数毫秒数。"));
    if (id == Timeout) throw ParameterError(id, uiText(L"搜索超时请输入整数毫秒数。"));
    throw ParameterError(id, text(window, id + kLabelOffset) + uiText(L"：请输入 ") + std::to_wstring(minimum) + L"–" + std::to_wstring(maximum) + uiText(L" 范围内的整数。"));
}
float threshold(HWND window, Page page) {
    const bool search = page == Page::Search;
    try {
        const auto value = numericParameterText(window, Threshold); size_t end = 0;
        const float parsed = std::stof(value, &end);
        if (end == value.size() && std::isfinite(parsed) && parsed >= (search ? .75f : 0.f) && parsed <= (search ? .85f : 1.f)) return parsed;
    } catch (const std::exception&) {}
    throw ParameterError(Threshold, uiText(search ? L"搜索相似度阈值：请输入 0.75–0.85 范围内的数字。" : L"相似度阈值：请输入 0–1 范围内的数字。"));
}
float rgbLivenessThreshold(HWND window) {
    try {
        const auto value = numericParameterText(window, RgbThreshold);
        size_t end = 0;
        const float parsed = std::stof(value, &end);
        if (end == value.size() && parsed >= HIFACE_SEARCH_RGB_LIVENESS_MIN &&
                parsed <= HIFACE_SEARCH_RGB_LIVENESS_MAX) return parsed;
    } catch (const std::exception&) {}
    throw ParameterError(RgbThreshold, uiText(L"RGB 活体检测阈值请输入 0.80–0.99 之间的数字。"));
}
std::wstring searchThresholdText(float threshold) {
    char buffer[32];
    const auto end = std::to_chars(std::begin(buffer), std::end(buffer), threshold).ptr;
    std::wstring value(buffer, end);
    // Preserve the familiar two decimal places for tenths and every significant digit for finer thresholds.
    if (value.size() == 3 && value[1] == L'.') value += L'0';
    return value;
}
std::vector<HiFaceFlowActionV1> customActions(const std::wstring& input) {
    std::vector<HiFaceFlowActionV1> actions;
    std::wistringstream values(input);
    int code = 0;
    while (actions.size() < 4 && (values >> code) && code >= 0 && code <= 3) {
        actions.push_back(static_cast<HiFaceFlowActionV1>(code));
        values >> std::ws;
        if (values.eof()) return actions;
        if (values.get() != L',') break;
    }
    throw ParameterError(CustomActions, uiText(L"请输入 1–4 个动作编号，用逗号分隔。0 摇头，1 点头，2 眨眼，3 张嘴。"));
}
HWND control(Ui& ui, const wchar_t* type, const wchar_t* label, int id, DWORD style = 0) {
    if (std::wstring(type) == L"STATIC") style |= SS_NOPREFIX;
    HWND value = CreateWindowExW(std::wstring(type) == L"EDIT" || std::wstring(type) == L"LISTBOX" ? WS_EX_CLIENTEDGE : 0,
        type, label, WS_CHILD | WS_CLIPSIBLINGS | style, 0, 0, 10, 10,
        inRecognitionViewport(id) ? ui.recognition_viewport : ui.app.window,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (!value) throw std::runtime_error("Cannot create Demo controls");
    if (id != WebsiteToast && id != Status && id != Metrics)
        ui.layout_controls.push_back(value);
    ui.theme.style(value); return value;
}
void field(Ui& ui, int id, const wchar_t* label, const wchar_t* initial) {
    control(ui, L"STATIC", label, id + kLabelOffset);
    const auto edit = control(ui, L"EDIT", initial, id, ES_AUTOHSCROLL | WS_TABSTOP);
    SendMessageW(edit, EM_SETLIMITTEXT, id == PersonId || id == Group || id == Tag ? 256 : 32, 0);
}
void combo(Ui& ui, int id, std::initializer_list<const wchar_t*> items) {
    const auto box = control(ui, L"COMBOBOX", L"", id, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
    for (const auto item : items) SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
    SendMessageW(box, CB_SETCURSEL, 0, 0);
}
void button(Ui& ui, int id, const wchar_t* label) { control(ui, L"BUTTON", label, id, BS_OWNERDRAW | WS_TABSTOP); }
std::vector<std::filesystem::path> choose(HWND owner, bool save, const wchar_t* filter,
                                         const wchar_t* extension = nullptr, const wchar_t* title = nullptr,
                                         bool multiple = false) {
    std::vector<wchar_t> buffer(65536, 0);
    const auto local = executableDirectory() / L"data";
    const auto directory = std::filesystem::is_directory(local) ? local : executableDirectory().parent_path() / L"data";
    OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = owner;
    dialog.lpstrFilter = filter; dialog.lpstrFile = buffer.data(); dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrDefExt = extension; dialog.lpstrInitialDir = directory.c_str(); dialog.lpstrTitle = title;
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (multiple) dialog.Flags |= OFN_ALLOWMULTISELECT;
    if (!(save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))) {
        if (CommDlgExtendedError()) throw std::runtime_error("Windows file picker failed");
        return {};
    }
    // Explorer returns either a full path, or a directory followed by NUL-separated file names.
    const std::filesystem::path first(buffer.data());
    if (!multiple || dialog.nFileOffset <= first.native().size()) return {first};
    std::vector<std::filesystem::path> files;
    for (auto name = buffer.data() + dialog.nFileOffset; *name; name += std::wcslen(name) + 1) {
        if (files.size() == localPhotoLimit) throw std::runtime_error(uiText(u8"一次最多选择 100 张图片"));
        files.emplace_back(first / name);
    }
    return files;
}

void showCameraZoom(HWND window, int percent) {
    std::wostringstream label;
    label << (chineseUi() ? uiText(L"数字变焦 ") : L"Digital zoom ") << std::fixed << std::setprecision(2)
        << percent / 100.0 << L"× · " << std::setprecision(0)
        << demo_zoom::minimum / 100.0 << L"×–" << demo_zoom::maximum / 100.0 << L"×";
    setText(window, CameraZoomLabel, label.str());
    EnableWindow(child(window, CameraZoomReset), percent != demo_zoom::minimum);
}
constexpr wchar_t kImages[] = L"Images (JPEG/PNG/BMP/TIFF)\0*.jpg;*.jpeg;*.png;*.bmp;*.tif;*.tiff\0All files\0*.*\0";

constexpr wchar_t kFeature[] = L"HiFace HF1 feature (*.hf1;*.txt)\0*.hf1;*.txt\0";
// Camera switching keeps the applied SDK parameters; a draft threshold/action
// must neither block switching nor silently become active with the new device.
//
// 切换相机沿用已应用的 SDK 参数，不校验或偷偷应用尚未确认的阈值/动作草稿。
void readCameraSettings(Ui& ui, Settings& settings) {
    const auto window = ui.app.window;
    settings.camera_link.clear();
    settings.camera_index = ui.initial_camera;
    settings.preferred_camera_link = widen(ui.default_camera_link);
    const int device = selection(window, Device);
    if (device >= 0 && static_cast<size_t>(device) < ui.camera_list->devices.size()) {
        settings.camera_index = static_cast<unsigned>(device); settings.camera_link = ui.camera_list->devices[static_cast<size_t>(device)].symbolic_link;
    }
    const auto size = cameraSizeForSelection(selection(window, Resolution), settings.page == Page::Search);
    settings.width = size.width;
    settings.height = size.height;
    settings.rotation = std::max(0, selection(window, Rotation)) * 90; settings.mirror = checked(window, Mirror);
    settings.zoom_percent = static_cast<int>(send(window, CameraZoom, TBM_GETPOS, 0, 0));
}
// Build and validate one settings snapshot from the active page's controls. This reads draft values and
// can throw before enqueueing; SDK operations must use the accepted snapshot rather than rereading
// editable controls later.
//
// 从当前页面控件生成并校验一份设置快照；此处读取草稿，可在入队前抛错，SDK 操作须使用已接纳快照，不能稍后再读取可编辑控件。
Settings readSettings(Ui& ui) {
    const auto window = ui.app.window;
    Settings settings; settings.page = ui.page;
    settings.id = normalizeMetadata(utf8(text(window, PersonId))); settings.group = normalizeMetadata(utf8(text(window, Group))); settings.tag = normalizeMetadata(utf8(text(window, Tag)));
    settings.query_id = normalizeMetadata(utf8(text(window, QueryId)));
    const int reference = selection(window, ReferenceChoice);
    if (reference >= 0 && static_cast<size_t>(reference) < ui.rendered_reference_ids->size()) settings.reference_id = (*ui.rendered_reference_ids)[static_cast<size_t>(reference)];
    if(ui.page==Page::Gallery){settings.group.clear();settings.tag.clear();settings.filter_group.clear();settings.filter_tag.clear();}
    readCameraSettings(ui, settings);
    settings.detailed = checked(window, Details);
    if (ui.page == Page::Detection) settings.detection_max = integer(window, MaxFaces, 1, 10);
    settings.flow.kind = ui.page == Page::Liveness ? FlowKind::Liveness : ui.page == Page::Verification ? FlowKind::Verification : FlowKind::Capture;
    settings.flow.silent_liveness = checked(window, Silent);
    settings.flow.allow_multiple = ui.page == Page::Verification && checked(window, Multiple);
    if (ui.page == Page::Verification) settings.flow.threshold = threshold(window, ui.page);
    if (ui.page == Page::Verification || ui.page == Page::Liveness) {
        // Standalone liveness always runs the passive RGB check. For 1:1, silent_liveness controls it.
        // Its threshold (0.80–0.99 inclusive, default 0.88) is independent of identity and search settings.
        //
        // 独立活体始终执行 RGB 静默检测，1:1 由 silent_liveness 控制。
        // 活体阈值默认 0.88，范围 0.80–0.99，含边界，与身份相似度和搜索页阈值分别设置。
        settings.flow.rgb_liveness_threshold = HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD;
        settings.flow.recordVideo = checked(window, ui.page == Page::Verification ? RecognitionVerifyVideo : RecognitionLiveVideo);
        const int preset = selection(window, Actions);
        if (preset == 1) {
            settings.flow.actions = {0, 1, 2, 3};
            std::mt19937 random(GetTickCount()); std::shuffle(settings.flow.actions.begin(), settings.flow.actions.end(), random);
            settings.flow.actions.resize(ui.page == Page::Verification ? 2 : 3);
        } else if (preset >= 2 && preset <= 5) settings.flow.actions = {preset == 2 ? HIFACE_ACTION_BLINK : preset == 3 ? HIFACE_ACTION_NOD_HEAD : preset == 4 ? HIFACE_ACTION_SHAKE_HEAD : HIFACE_ACTION_MOUTH_OPEN};
        else if (preset == 6) settings.flow.actions = {HIFACE_ACTION_BLINK, HIFACE_ACTION_NOD_HEAD};
        else if (preset == kCustomActionPreset) settings.flow.actions = customActions(numericParameterText(window, CustomActions));
    }
    if (ui.page == Page::Search) {
        settings.search.multi_face = selection(window, SearchMode) == 1;
        settings.search.liveness = !settings.search.multi_face && checked(window, Silent);
        settings.search.max_faces = settings.search.multi_face ? integer(window, MaxFaces, 1, 5) : 1;
        settings.search.threshold = threshold(window, ui.page);
        if (settings.search.liveness) settings.search.rgb_liveness_threshold = rgbLivenessThreshold(window);
        settings.search.interval_ms = integer(window, Interval, 100, 6000);
        settings.search.timeout_ms = integer(window, Timeout, 1000, 15000);
        setText(window, Interval, std::to_wstring(settings.search.interval_ms));
        setText(window, Timeout, std::to_wstring(settings.search.timeout_ms));
        settings.search.group = settings.group; settings.search.tag = settings.tag;
    }
    return settings;
}
std::wstring selectedCameraLink(const Ui& ui);
void showDeviceChoices(Ui& ui, const std::wstring& old, bool prefer_default);
// Validate/persist the draft before enqueueing. The queue advances the view epoch
// only on successful admission, so invalid edits cannot silently stop analysis.
//
// 先校验参数再入队，成功入队才推进代次，避免错误输入静默停止当前分析。
void submit(Ui& ui, Action action, std::vector<std::filesystem::path> files = {}) {
    if (action == Action::OpenCamera && !ui.temporary_camera_selected && !ui.default_camera_link.empty())
        showDeviceChoices(ui, selectedCameraLink(ui), true);
    if (action == Action::OpenCamera && selectedCameraLink(ui).empty())
        throw std::runtime_error(uiText(u8"未找到摄像头，请连接设备后刷新并重试"));
    const bool independent = action == Action::Cancel || action == Action::CloseCamera || action == Action::Pause
        || action == Action::SetImageReference || action == Action::NextPage
        || action == Action::ExportPreview || action == Action::ExportFeature;
    auto settings = independent ? ui.app.current()->settings : readSettings(ui);
    if (action == Action::Pause && !ui.app.current()->paused && ui.dirty)
        ui.parameter_notice = uiText(L"搜索已暂停；修改后的参数仍需点击应用修改。");
    if (action == Action::Apply || action == Action::OpenCamera)
        saveCameraPreferences(demoDataDirectory() / HIFACE_DEMO_TEXT(L"camera-settings.txt"), {settings.width, settings.height,
            settings.rotation, settings.mirror, isCameraPreset(selection(ui.app.window, Resolution)), settings.zoom_percent, ui.default_camera_link});
    ui.pending_command = ui.app.enqueue({action, std::move(settings), std::move(files), 0});
    if (ui.page == Page::Comparison) {
        if (action == Action::LoadA || action == Action::ClearComparisonA) ui.comparison_requests[0] = ui.pending_command;
        if (action == Action::LoadB || action == Action::ClearComparisonB) ui.comparison_requests[1] = ui.pending_command;
        if (action == Action::Compare) ui.comparison_run = ui.pending_command;
    }
    if (action == Action::SearchPhoto || action == Action::SearchPhotoAgain)
        ui.search_request_generation = ui.app.generation;
    if (action == Action::Apply && ui.page == Page::Search && ui.parameters_open) ui.close_settings_after = ui.pending_command;
    if (action != Action::Pause) ui.parameter_notice.clear();
    if (action == Action::Apply || action == Action::OpenCamera) ui.dirty = false;
}
void submitReferenceDeletion(Ui& ui, const std::string& id) {
    auto settings = ui.app.current()->settings;
    settings.id = id;
    ui.pending_command = ui.app.enqueue({Action::DeleteReference, std::move(settings), {}, 0});
    ui.parameter_notice.clear();
}
// Resolve the visible tile index to a Face ID before opening the confirmation dialog.
bool confirmReferenceDeletion(Ui& ui, int index) {
    const auto state = ui.app.current();
    if (ui.page != Page::Recognition || ui.pending_command || state->busy || index < 0 || index >= int(ui.rendered_reference_ids->size())) return false;
    const auto id = (*ui.rendered_reference_ids)[index];
    const auto message = uiText(L"Face ID：") + widen(id) + uiText(L"\n\n删除后需重新录入。");
    if (uiMessageBox(ui.app.window, message.c_str(), uiText(L"删除这条人脸？"), MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES)
        submitReferenceDeletion(ui, id);
    return true;
}
std::wstring selectedCameraLink(const Ui& ui) {
    const auto index = selection(ui.app.window, Device);
    return index >= 0 && static_cast<size_t>(index) < ui.camera_list->devices.size()
        ? ui.camera_list->devices[static_cast<size_t>(index)].symbolic_link : std::wstring();
}
void showDeviceChoices(Ui& ui, const std::wstring& old, [[maybe_unused]] bool prefer_default) {
    const auto window = ui.app.window;
    const auto& cameras = ui.camera_list->devices;
    send(window, Device, CB_RESETCONTENT, 0, 0);
    size_t selected = cameras.empty() ? 0 : std::min(static_cast<size_t>(ui.initial_camera), cameras.size() - 1);
    send(window, DefaultDevice, CB_RESETCONTENT, 0, 0);
    send(window, DefaultDevice, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(chineseUi() ? uiText(L"自动选择") : L"Automatic"));
    int default_choice = 0;
    for (size_t i = 0; i < cameras.size(); ++i) {
        const auto& camera = cameras[i];
        auto name = camera.name;
        if (std::count_if(cameras.begin(), cameras.end(), [&](const auto& item) { return item.name == camera.name; }) > 1)
            name += L" (" + std::to_wstring(i + 1) + L")";
        send(window, DefaultDevice, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        if (!ui.default_camera_link.empty() && utf8(camera.symbolic_link) == ui.default_camera_link)
            default_choice = static_cast<int>(i + 1);
        send(window, Device, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        if (camera.symbolic_link == old) selected = i;
    }
    if (!ui.default_camera_link.empty() && !default_choice) {
        default_choice = static_cast<int>(send(window, DefaultDevice, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(chineseUi() ? uiText(L"已保存的设备未连接") : L"Saved camera disconnected")));
    }
    send(window, DefaultDevice, CB_SETCURSEL, default_choice, 0);
    if (prefer_default && !ui.default_camera_link.empty())
        selected = default_choice > 0 && static_cast<size_t>(default_choice) <= cameras.size()
            ? static_cast<size_t>(default_choice - 1) : 0;
    if (cameras.empty()) {
        const auto caption=uiText(ui.camera_list->error.empty()?L"未检测到摄像头":L"设备列表不可用");
        send(window,Device,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(caption));
    }
    send(window, Device, CB_SETCURSEL, selected, 0);
}
std::optional<Person> selectedPerson(Ui& ui) {
    const auto state = ui.app.current();
    if (ui.page != Page::Gallery || state->settings.page != Page::Gallery || state->view_generation != ui.app.generation
        || state->busy || ui.pending_command || ui.gallery_append_queued || state->fatal || state->error) return {};
    const int index = ListView_GetNextItem(child(ui.app.window,People),-1,LVNI_SELECTED);
    if(index<0||static_cast<size_t>(index)>=ui.rendered_gallery->people.size()||static_cast<size_t>(index)>=state->gallery_rows->people.size())return {};
    const auto& person=state->gallery_rows->people[static_cast<size_t>(index)];
    if(person.id!=ui.rendered_gallery->people[static_cast<size_t>(index)].id)return {};
    return person;
}
void prefetchGallery(Ui& ui) {
    const auto state=ui.app.current();
    if (ui.page!=Page::Gallery || ui.metadata_editor_open || !state->gallery_more || state->busy || state->fatal || state->error || ui.pending_command || ui.gallery_append_queued
        || state->view_generation!=ui.app.generation || ui.rendered_gallery->people.empty()) return;
    const auto list=child(ui.app.window,People);
    if (ListView_GetTopIndex(list)+ListView_GetCountPerPage(list) < static_cast<int>(ui.rendered_gallery->people.size())-10) return;
    ui.gallery_append_queued=true;
    PostMessageW(ui.app.window,WM_COMMAND,MAKEWPARAM(NextPage,BN_CLICKED),0);
}
void galleryMenu(Ui& ui, POINT position) {
    const auto state=ui.app.current();
    if(ui.page!=Page::Gallery||state->busy||ui.pending_command||state->fatal)return;
    const auto menu=CreatePopupMenu(); if (!menu) throw std::runtime_error("Cannot create library menu");
    // Scope guard destroying the temporary native popup menu even if menu handling exits through an
    // exception.
    //
    // 即使菜单处理异常退出也销毁临时原生弹出菜单的作用域守卫。
    struct Cleanup { HMENU value; ~Cleanup(){DestroyMenu(value);} } cleanup{menu};
    AppendMenuW(menu, MF_STRING, ImportImages, uiText(L"导入本地人脸图"));
    AppendMenuW(menu, MF_STRING, ImportSynthetic, uiText(L"导入人脸特征编码"));
    AppendMenuW(menu, MF_STRING, ImportImageUrls, uiText(L"导入网络人脸图"));
    const auto command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,position.x,position.y,0,ui.app.window,nullptr);
    if(command)PostMessageW(ui.app.window,WM_COMMAND,MAKEWPARAM(command,BN_CLICKED),0);
}
// Dialog context holding the selected person draft and the admitted save sequence awaiting worker
// acknowledgment.
//
// 持有所选人员草稿及等待工作线程确认的已接纳保存序号的弹窗上下文。
struct MetadataEditor { Ui* ui; Person person; Theme theme{}; uint64_t saving=0; };
void arrangeMetadata(HWND dialog,MetadataEditor& editor){
    RECT client{};GetClientRect(dialog,&client);auto& theme=editor.theme;
    const MetadataLayout view(MulDiv(client.right,96,theme.dpi),MulDiv(client.bottom,96,theme.dpi));
    const auto place=[&](int id,UiRect r){SetWindowPos(GetDlgItem(dialog,id),nullptr,theme.px(r.left),theme.px(r.top),theme.px(r.width()),theme.px(r.height()),SWP_NOZORDER|SWP_NOACTIVATE);};
    place(20,view.id_label);place(12,view.id);place(21,view.group_label);place(10,view.group);
    place(22,view.tag_label);place(11,view.tag);place(IDOK,view.save);place(IDCANCEL,view.cancel);
    InvalidateRect(dialog,nullptr,TRUE);
}
INT_PTR CALLBACK metadataProcedure(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* editor=reinterpret_cast<MetadataEditor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG){
        editor=reinterpret_cast<MetadataEditor*>(lparam);SetWindowLongPtrW(dialog,DWLP_USER,lparam);
        auto& theme=editor->theme;theme.setDpi(GetDpiForWindow(dialog)?GetDpiForWindow(dialog):96);
        const auto add=[&](const wchar_t* type,const wchar_t* value,int id,DWORD style){
            const auto field=CreateWindowExW(0,type,value,WS_CHILD|WS_VISIBLE|style,0,0,1,1,dialog,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            theme.style(field);if(std::wstring(type)==L"EDIT")SendMessageW(field,EM_SETLIMITTEXT,256,0);
        };
        add(L"STATIC",L"Face ID",20,0);add(L"EDIT",widen(editor->person.id).c_str(),12,ES_READONLY|ES_AUTOHSCROLL|WS_TABSTOP);
        add(L"STATIC",uiText(L"分组"),21,0);add(L"EDIT",widen(editor->person.group).c_str(),10,ES_AUTOHSCROLL|WS_TABSTOP);
        add(L"STATIC",uiText(L"标签"),22,0);add(L"EDIT",widen(editor->person.tag).c_str(),11,ES_AUTOHSCROLL|WS_TABSTOP);
        add(L"BUTTON",uiText(L"保存"),IDOK,BS_OWNERDRAW|WS_TABSTOP);add(L"BUTTON",uiText(L"取消"),IDCANCEL,BS_OWNERDRAW|WS_TABSTOP);
        RECT parent{};GetWindowRect(editor->ui->app.window,&parent);const auto work=workingArea(editor->ui->app.window);
        const int width=std::min(theme.px(500),int(work.right-work.left)),height=std::min(theme.px(364),int(work.bottom-work.top));
        const int left=std::clamp(int(parent.left+(parent.right-parent.left-width)/2),int(work.left),int(work.right)-width);
        const int top=std::clamp(int(parent.top+(parent.bottom-parent.top-height)/2),int(work.top),int(work.bottom)-height);
        SetWindowPos(dialog,nullptr,left,top,width,height,SWP_NOZORDER|SWP_NOACTIVATE);arrangeMetadata(dialog,*editor);
        if(!editor->ui->snapshot_directory.empty())SetTimer(dialog,2,150,nullptr);
        SendMessageW(dialog,DM_SETDEFID,IDOK,0);SetFocus(GetDlgItem(dialog,10));
        return FALSE;
    }
    if(!editor)return FALSE;
    if(message==WM_SIZE){arrangeMetadata(dialog,*editor);return TRUE;}
    if(message==WM_GETMINMAXINFO){
        const auto work=workingArea(dialog);auto* info=reinterpret_cast<MINMAXINFO*>(lparam);
        info->ptMinTrackSize={std::min(editor->theme.px(360),int(work.right-work.left)),std::min(editor->theme.px(320),int(work.bottom-work.top))};return TRUE;
    }
    if(message==WM_DPICHANGED){
        editor->theme.setDpi(HIWORD(wparam));
        EnumChildWindows(dialog,[](HWND child,LPARAM context)->BOOL{reinterpret_cast<Theme*>(context)->style(child);return TRUE;},reinterpret_cast<LPARAM>(&editor->theme));
        const auto& area=*reinterpret_cast<RECT*>(lparam);SetWindowPos(dialog,nullptr,area.left,area.top,area.right-area.left,area.bottom-area.top,SWP_NOZORDER|SWP_NOACTIVATE);
        arrangeMetadata(dialog,*editor);return TRUE;
    }
    if(message==WM_ERASEBKGND||message==WM_PRINTCLIENT){
        RECT client{};GetClientRect(dialog,&client);fill(reinterpret_cast<HDC>(wparam),client,colors::surface);return TRUE;
    }
    if(message==WM_DRAWITEM){const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(lparam);editor->theme.button(item,item.CtlID==IDOK?ButtonStyle::Primary:ButtonStyle::Standard);return TRUE;}
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLOREDIT||message==WM_CTLCOLORBTN){
        const auto dc=reinterpret_cast<HDC>(wparam);SetTextColor(dc,IsWindowEnabled(reinterpret_cast<HWND>(lparam))?colors::ink:colors::muted);
        SetBkColor(dc,colors::surface);return reinterpret_cast<INT_PTR>(editor->theme.surface);
    }

    if(message==WM_COMMAND && LOWORD(wparam)==IDOK && !editor->saving){
        try {
            const auto read=[&](int id){const auto field=GetDlgItem(dialog,id);std::wstring value(static_cast<size_t>(GetWindowTextLengthW(field))+1,L'\0');GetWindowTextW(field,value.data(),static_cast<int>(value.size()));value.resize(wcslen(value.c_str()));return normalizeMetadata(utf8(value));};
            auto settings=editor->ui->app.current()->settings;settings.id=editor->person.id;settings.group=read(10);settings.tag=read(11);
            EnrollmentDraft::validateMetadata(settings.id,settings.group,settings.tag);
            editor->saving=editor->ui->app.enqueue({Action::UpdatePerson,std::move(settings),{},0});
            for(int id:{10,11,IDOK,IDCANCEL})EnableWindow(GetDlgItem(dialog,id),FALSE);
            SetTimer(dialog,1,50,nullptr);
        }catch(const std::exception& error){uiMessageBox(dialog,widen(demoErrorMessage(std::current_exception())).c_str(),uiText(L"保存失败"),MB_OK|MB_ICONERROR);}
        return TRUE;
    }
    if(message==WM_TIMER&&wparam==2&&!editor->ui->snapshot_directory.empty()){
        KillTimer(dialog,2);
        try{saveWindowSnapshot(dialog,editor->ui->snapshot_directory/L"26-library-editor-en.png",320,260);}
        catch(const std::exception& error){writeLog(error.what());}
        EndDialog(dialog,IDCANCEL);return TRUE;
    }
    if(message==WM_TIMER && editor->saving){
        const auto state=editor->ui->app.current();
        if(state->fatal||state->completed_command>=editor->saving){
            KillTimer(dialog,1);editor->saving=0;
            if(!state->error&&!state->fatal){EndDialog(dialog,IDOK);return TRUE;}
            for(int id:{10,11,IDOK,IDCANCEL})EnableWindow(GetDlgItem(dialog,id),TRUE);
            if(state->fatal)EnableWindow(GetDlgItem(dialog,IDOK),FALSE);
            uiMessageBox(dialog,widen(state->update.message).c_str(),uiText(L"保存失败，可修改后重试"),MB_OK|MB_ICONERROR);
        }
        return TRUE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND&&LOWORD(wparam)==IDCANCEL)){if(!editor->saving)EndDialog(dialog,IDCANCEL);return TRUE;}
    return FALSE;
}
void editMetadata(Ui& ui,const Person& person){
    ui.metadata_editor_open=true;
    // Restore the UI editor-open flag when the metadata-dialog scope ends, including early/exceptional
    // exits.
    //
    // 资料弹窗作用域结束时恢复 UI 编辑器打开标志，覆盖提前或异常退出。
    struct EditorScope{Ui& ui;~EditorScope(){ui.metadata_editor_open=false;}} scope{ui};
    std::vector<WORD> storage(128,0);auto* form=reinterpret_cast<DLGTEMPLATE*>(storage.data());
    form->style=WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|DS_MODALFRAME;form->cx=300;form->cy=180;
    auto* title=reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(form)+sizeof(DLGTEMPLATE)+2*sizeof(WORD));
    const auto caption = uiText(L"编辑人员资料");
    std::copy_n(caption, std::wcslen(caption) + 1, title);
    MetadataEditor editor{&ui,person};
    if(DialogBoxIndirectParamW(GetModuleHandleW(nullptr),form,ui.app.window,metadataProcedure,reinterpret_cast<LPARAM>(&editor))==-1)
        throw std::runtime_error("Cannot open metadata editor");
}
int primaryAction(Page page) {
    switch (page) {
        case Page::Reference: case Page::Verification: case Page::Liveness: case Page::Enrollment: return StartFlow;
        case Page::Search: return Pause;
        case Page::ImageSearch: return PickSearchImage;
        case Page::Gallery: return RefreshGallery;
        default: return PickA;
    }
}
const wchar_t* primaryTitle(Page page) {
    switch (page) {
        case Page::Reference: return uiText(L"开始采集基准");
        case Page::Verification: return uiText(L"开始 1:1 验证");
        case Page::Liveness: return uiText(L"开始活体检测");
        case Page::Search: return uiText(L"暂停搜索");
        case Page::Enrollment: return uiText(L"重新采集");
        case Page::ImageSearch: return uiText(L"选择图片并搜索");
        case Page::Gallery: return uiText(L"筛选并刷新人脸库");
        default: return uiText(L"选择图片并检测");
    }
}
HomeLayout homeGeometry(const Ui& ui) {
    RECT client{}; GetClientRect(ui.app.window,&client);
    return {MulDiv(client.right,96,ui.theme.dpi),MulDiv(client.bottom,96,ui.theme.dpi),kFeatureCount};
}
// Measure the result and the two editable cards in DPI-independent coordinates.
RecognitionLayout recognitionGeometry(const Ui& ui) {
    const auto window = ui.app.window;
    RECT client{};GetClientRect(window,&client);
    auto actionState = [&](bool verification) {
        if (!checked(window,actionToggle(verification))) return RecognitionActions::Disabled;
        return hasRecognitionAction(window,verification) ? RecognitionActions::Selected : RecognitionActions::Empty;
    };
    const auto& frame = ui.recognition_result_frame;
    const auto& result = ui.recognition_result;
    const int fields = !result.reference_id.empty() + !result.similarity.empty() + !result.liveness.empty();
    const int summary_height = 78 + fields * 30 + (result.reason.empty() ? 0 : 64);
    return {MulDiv(client.right,96,ui.theme.dpi),MulDiv(client.bottom,96,ui.theme.dpi),
        !result.title.empty(),actionState(true),actionState(false),
        !ui.rendered_reference_ids->empty(),ui.scroll,frame ? frame->width : 0,frame ? frame->height : 0,summary_height};
}
int scrollTarget(HWND scrollbar, int code, int current, int line, int page) {
    switch (code) {
        case SB_LINEUP: return current - line;
        case SB_LINEDOWN: return current + line;
        case SB_PAGEUP: return current - page;
        case SB_PAGEDOWN: return current + page;
        case SB_TOP: return 0;
        case SB_BOTTOM: return 100000;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: {
            SCROLLINFO info{};
            info.cbSize = sizeof(info);
            info.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(scrollbar,SB_CTL,&info)) return info.nTrackPos;
            break;
        }
    }
    return current;
}
// Lay out in logical pixels, then scale once for the current monitor DPI.
// Capture confirmation actions stay outside the scrolling parameter pane.
//
// 先用逻辑像素布局，再统一按 DPI 缩放；采集确认操作不随参数区滚动。
void positionControl(HWND handle, int x, int y, int width, int height) {
    SetWindowPos(handle, nullptr, x, y, width, height,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS);
}
void arrangeRecognition(Ui& ui, const RecognitionLayout& view, std::unordered_set<HWND>& visible_controls) {
    const auto window = ui.app.window;
    const auto& viewport = view.viewport;
    auto px = [&](int value) { return ui.theme.px(value); };
    // The viewport clips each native child at the same edges as the card background.
    auto show = [&](int id, UiRect area) {
        if (!area.width() || !area.height()) return;
        const auto handle = child(window,id);
        positionControl(handle, px(area.left) - px(viewport.left), px(area.top) - px(viewport.top),
            px(area.right) - px(area.left), px(area.bottom) - px(area.top));
        visible_controls.insert(handle);
    };
    const auto& v = view.verification;
    const auto& l = view.liveness;
    show(RecognitionSilent,v.passive);
    show(RecognitionVerifyActions,v.action_toggle);
    show(RecognitionLiveActions,l.action_toggle);
    show(RecognitionVerifyVideo,v.record_video);
    show(RecognitionLiveVideo,l.record_video);
    for (int i = 0; i < 4; ++i) {
        show(RecognitionVerifyBlink+i,v.choices[i]);
        show(RecognitionLiveBlink+i,l.choices[i]);
    }
    show(RecognitionAlbum,v.album_reference);
    show(RecognitionAdd,v.add_reference);
    ui.recognition_strip = view.visible(v.strip);
    ui.recognition_visible = std::clamp((v.strip.width() + RecognitionCardLayout::tile_step -
        RecognitionCardLayout::tile_width) / RecognitionCardLayout::tile_step,1,24);
    const auto& ids=*ui.rendered_reference_ids;
    ui.recognition_offset=std::clamp(ui.recognition_offset,0,std::max(0,int(ids.size())-ui.recognition_visible));
    std::vector<std::string> visible_ids;
    for (int i = 0; i < 24; ++i) {
        const int control_id = RecognitionReferenceBase + i;
        if (i >= ui.recognition_visible || ui.recognition_offset+i >= int(ids.size())) {
            show(control_id,{});
            continue;
        }
        const int x = v.strip.left + i * RecognitionCardLayout::tile_step;
        const UiRect tile{x,v.strip.top,x+RecognitionCardLayout::tile_width,v.strip.bottom};
        const auto& id = ids[ui.recognition_offset+i];
        if (view.visible(tile).height()) visible_ids.push_back(id);
        setText(window,control_id,widen(id));
        show(control_id,tile);
    }
    const auto generation=ui.app.generation.load();
    if (ui.reference_photo_view!=generation || ui.visible_reference_ids!=visible_ids) {
        ui.app.requestReferencePhotos(visible_ids,generation);
        ui.visible_reference_ids=std::move(visible_ids);
        ui.reference_photo_view=generation;
    }
    show(RecognitionScroll,int(ids.size())>ui.recognition_visible ? v.strip_scroll : UiRect{});
    if(int(ids.size())>ui.recognition_visible){
        SCROLLINFO info{};info.cbSize=sizeof(info);info.fMask=SIF_RANGE|SIF_PAGE|SIF_POS;info.nMax=int(ids.size())-1;
        info.nPage=ui.recognition_visible;info.nPos=ui.recognition_offset;SetScrollInfo(child(window,RecognitionScroll),SB_CTL,&info,FALSE);
    }
    show(RecognitionStart,l.start);
    const auto bar = view.scrollbar;
    const auto scrollbar = child(window,RecognitionPageScroll);
    if (bar.width()) {
        visible_controls.insert(scrollbar);
        positionControl(scrollbar,px(bar.left),px(bar.top),px(bar.right)-px(bar.left),px(bar.bottom)-px(bar.top));
        SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,view.content_height-1,
            static_cast<UINT>(bar.height()),ui.scroll,0};
        SetScrollInfo(scrollbar,SB_CTL,&info,FALSE);
    }

}

void setVisible(HWND window, bool show) {
    if (show != bool(GetWindowLongPtrW(window,GWL_STYLE) & WS_VISIBLE))
        ShowWindow(window,show ? SW_SHOWNA : SW_HIDE);
}
void applyVisibility(HWND window, const std::unordered_set<HWND>& visible) {
    setVisible(window, visible.count(window) != 0);
}
constexpr UINT kRedrawLayout = RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN;

void scrollRecognition(Ui& ui, int vertical, int horizontal) {
    vertical = recognitionGeometry(ui).clampScroll(vertical);
    horizontal = std::clamp(horizontal,0,std::max(0,int(ui.rendered_reference_ids->size())-ui.recognition_visible));
    if (ui.scroll == vertical && ui.recognition_offset == horizontal) return;
    ui.scroll = vertical;
    ui.recognition_offset = horizontal;
    std::unordered_set<HWND> visible;
    arrangeRecognition(ui,recognitionGeometry(ui),visible);
    for (auto item=GetWindow(ui.recognition_viewport,GW_CHILD); item; item=GetWindow(item,GW_HWNDNEXT))
        applyVisibility(item,visible);
    RedrawWindow(ui.recognition_viewport,nullptr,nullptr,kRedrawLayout);
    RedrawWindow(child(ui.app.window,RecognitionPageScroll),nullptr,nullptr,RDW_INVALIDATE | RDW_FRAME);
}
void galleryRowMetrics(Ui& ui,int height){
    const int pixels=ui.theme.px(height);
    if(pixels==ui.gallery_icon_height)return;
    const auto icons=ImageList_Create(ui.theme.px(48),pixels,ILC_COLOR32,1,0);
    if(!icons)return;
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=ui.theme.px(48);
    info.bmiHeader.biHeight=-pixels;info.bmiHeader.biPlanes=1;info.bmiHeader.biCompression=BI_RGB;info.bmiHeader.biBitCount=32;
    void* pixels_data=nullptr;const auto image=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels_data,nullptr,0);
    if(!image){ImageList_Destroy(icons);return;}
    std::fill_n(static_cast<uint32_t*>(pixels_data),size_t(ui.theme.px(48))*pixels,0u);
    ImageList_Add(icons,image,nullptr);DeleteObject(image);
    ListView_SetImageList(child(ui.app.window,People),icons,LVSIL_SMALL);
    if(ui.face_icons)ImageList_Destroy(ui.face_icons);
    ui.face_icons=icons;ui.gallery_icon_height=pixels;
}
// Measure the localized labels once per layout pass in the same font and DPI used to draw them.
class LayoutText {
public:
    LayoutText(HWND window, const Theme& theme) : window_(window), theme_(theme), dc_(GetDC(window)) {
        if (dc_) previous_ = SelectObject(dc_,theme.body);
    }
    ~LayoutText() { if (dc_) { SelectObject(dc_,previous_); ReleaseDC(window_,dc_); } }
    SIZE measure(const std::wstring& value, int wrap_width = 0, HFONT font = nullptr) const {
        if (!dc_ || value.empty()) return {};
        const auto previous_font=font?SelectObject(dc_,font):nullptr;
        RECT r{0,0,theme_.px(wrap_width),0};
        DrawTextW(dc_,value.c_str(),static_cast<int>(value.size()),&r,
            DT_CALCRECT | DT_NOPREFIX | (wrap_width ? DT_WORDBREAK : DT_SINGLELINE));
        if (font) SelectObject(dc_,previous_font);
        const int dpi = static_cast<int>(theme_.dpi);
        return {(r.right*96+dpi-1)/dpi,(r.bottom*96+dpi-1)/dpi};
    }
private:
    HWND window_;
    const Theme& theme_;
    HDC dc_;
    HGDIOBJ previous_ = nullptr;
};
bool showsMetrics(Page page) {
    return !menuPage(page) && !isFaceFlowPage(page) && page!=Page::Gallery && page!=Page::Search && page!=Page::Comparison;
}
bool showsLivePreview(const Ui& ui) {
    return usesCamera(ui.page) && !ui.album_reference && !ui.capture_preview;
}
const wchar_t* pageTitle(Page page) {
    if (page==Page::Search) return uiText(L"人脸搜索");
    if (isFaceFlowPage(page)) return uiText(page==Page::Verification?L"人脸验证":L"活体检测");
    return uiText(page_info[static_cast<int>(page)].title);
}
void arrange(Ui& ui, std::unordered_set<HWND>& visible_controls) {
    const auto window=ui.app.window;RECT client{};GetClientRect(window,&client);
    const int window_width=MulDiv(client.right,96,ui.theme.dpi),height=MulDiv(client.bottom,96,ui.theme.dpi);
    const ContentFrame frame(window_width,!menuPage(ui.page)&&ui.page!=Page::Gallery);
    const int width=frame.width;ui.content_offset=frame.offset;
    ui.header_left=ui.page==Page::Recognition?std::max(24,(width-1120)/2):ui.page==Page::Gallery?std::max(24,(width-1560)/2):24;
    ui.header_right=width-ui.header_left;
    auto px=[&](int v){return ui.theme.px(v);};
    auto rect=[&](int x,int y,int w,int h){return RECT{px(x+frame.offset),px(y),px(x+w+frame.offset),px(y+h)};};
    auto move=[&](int id,int x,int y,int w,int h=ToolbarLayout::control_height){const auto control=child(window,id);const int offset=GetParent(control)==window?frame.offset:0;
        positionControl(control,px(x+offset),px(y),px(std::max(1,w)),px(std::max(1,h)));};
    const bool menu=menuPage(ui.page),home=ui.page==Page::Home,gallery=ui.page==Page::Gallery,comparison=ui.page==Page::Comparison,settings=ui.page==Page::CameraSettings;
    const bool recognition = ui.page == Page::Recognition, guided = isFaceFlowPage(ui.page);
    const bool capture=isCapturePage(ui.page), detection=ui.page==Page::Detection;
    const bool metrics_footer=showsMetrics(ui.page), stacked_footer=metrics_footer && width<1000;
    const int body_height=height-(stacked_footer?56:metrics_footer?20:0);
    ui.flow_layout.reset();ui.gallery_layout.reset();
    ui.parameters_only=(ui.page==Page::Search||guided)&&searchSettingsOnly(width,height,ui.parameters_open);
    const bool live_camera=showsLivePreview(ui);
    const bool preview_first=live_camera && !ui.parameters_only;
    const LayoutText metrics(window,ui.theme);
    ui.guide_subtitle_left=0;
    if (preview_first && (capture||guided)) {
        const int subtitle_left=ui.header_left+60+metrics.measure(pageTitle(ui.page),0,ui.theme.title).cx+16;
        const auto subtitle=uiText(page_info[static_cast<int>(ui.page)].description);
        if (subtitle_left+metrics.measure(subtitle,0,ui.theme.small).cx<=ui.header_right)
            ui.guide_subtitle_left=subtitle_left;
    }
    const bool pane=!menu&&!gallery&&!comparison&&!settings&&ui.page!=Page::ImageSearch&&(!capture||ui.capture_preview)&&(!hasFeatureParameters(ui.page)||ui.parameters_open);
    ui.main_left=24;ui.parameter_width=width<1100?304:336;
    if(ui.parameters_only){ui.parameter_width=std::min(620,width-48);ui.main_left=(width-ui.parameter_width)/2;}
    for(int id:{PickA,PickB,ImageEnroll,ImageReference,ImportReference,StartFlow}){
        const bool footer=id==StartFlow&&capture&&ui.capture_preview;
        const bool direct=footer||(((capture&&!ui.capture_preview)||comparison)&&id!=StartFlow);
        const auto parent=direct?window:ui.pane;const auto control=child(window,id);
        if(GetParent(control)!=parent)SetParent(control,parent);
    }
    auto showControl = [&](int id) { visible_controls.insert(child(window,id)); };
    auto font = [&](int id, HFONT value) {
        if (reinterpret_cast<HFONT>(send(window,id,WM_GETFONT,0,0)) != value)
            send(window,id,WM_SETFONT,reinterpret_cast<WPARAM>(value),FALSE);
    };
    font(Status,home||ui.parameters_only?ui.theme.small:recognition||guided?ui.theme.recognition:ui.theme.body);
    font(HomeVersion,ui.theme.small);
    font(Metrics,ui.theme.small);
    for (const int id : {Primary, Cancel, Parameters, ReferenceChoice, GoGallery, Actions, CustomActions})
        font(id, ui.theme.body);
    if (!home) {
        if (detection) move(Back,ui.header_left,14,32,32);
        else move(Back,ui.header_left,ui.guide_subtitle_left?4:live_camera?10:18,40,40);
        showControl(Back);
    }
    if(pane)visible_controls.insert(ui.pane);
    if(!menu&&!gallery&&!settings&&!ui.parameters_only)showControl(Primary);
    if(!menu&&!gallery&&!settings&&!comparison&&ui.page!=Page::Search&&!ui.parameters_only)showControl(Cancel);
    if(metrics_footer){
        const int top=body_height-34;
        move(Status,32,top,stacked_footer?width-56:width/2-48,stacked_footer?40:48);
        move(Metrics,stacked_footer?32:width/2,stacked_footer?height-48:top,
             stacked_footer?width-56:width/2-24,stacked_footer?42:48);
    }else if(!home)move(Status,32,height-34,std::max(1,width/2-48),28);
    if(home){
        const auto view=homeGeometry(ui);ui.home_scroll=view.clampScroll(ui.home_scroll);
        move(Help,view.about.left,view.about.top,view.about.width(),view.about.height());
        move(Logs,view.logs.left,view.logs.top,view.logs.width(),view.logs.height());
        move(HomeVersion,view.footer.right-224,view.footer.top+(view.columns==1?28:0),224,36);
        move(WebsiteToast,width/2-180,height-116,360);
        for (const int id : {Help, Logs, HomeVersion}) showControl(id);
        move(Status,view.footer.left,view.footer.top+4,view.columns==1?view.footer.width():view.footer.width()-244,24);
        for(int i=0;i<kFeatureCount;++i){
            setText(window,HomeBase+i,uiText(home_info[i].title));
            const auto area=view.card(i,ui.home_scroll),visible=view.visible(i,ui.home_scroll);
            move(HomeBase+i,area.left,area.top,area.width(),area.height());const auto handle=child(window,HomeBase+i);
            if(visible.height()){const auto region=CreateRectRgn(0,px(visible.top-area.top),px(area.width()),px(visible.bottom-area.top));if(!SetWindowRgn(handle,region,FALSE))DeleteObject(region);visible_controls.insert(handle);}
        }
        if(view.clampScroll(100000)>0){
            const int y=view.footer.top+(view.columns==1?64:36);
            move(HomePrevious,view.footer.left,y,120,36);move(HomeNext,view.footer.left+132,y,120,36);
            showControl(HomePrevious);showControl(HomeNext);
        }
        EnableWindow(child(window,HomePrevious),ui.home_scroll>0);
        EnableWindow(child(window,HomeNext),ui.home_scroll<view.clampScroll(100000));
        ui.image_search.layout({},false);return;
    }
    if (recognition) {
        const auto view = recognitionGeometry(ui);
        ui.scroll = view.clampScroll(ui.scroll);
        const auto& viewport = view.viewport;
        positionControl(ui.recognition_viewport, px(viewport.left), px(viewport.top),
            px(viewport.right) - px(viewport.left), px(viewport.bottom) - px(viewport.top));
        visible_controls.insert(ui.recognition_viewport);
        for (int id = RecognitionVerifyVideo; id <= RecognitionStart; ++id) font(id,ui.theme.recognition);
        for(int first:{RecognitionVerifyBlink,RecognitionLiveBlink})
            for(int i=0;i<4;++i)font(first+i,ui.theme.body);
        font(RecognitionAlbum,ui.theme.enrollment);
        font(RecognitionAdd,ui.theme.enrollment);
        arrangeRecognition(ui,view,visible_controls);
        move(Status,ui.header_left+8,height-34,ui.header_right-ui.header_left-16,26);
        ui.image_search.layout({},false);
        return;
    }
    setText(window,PersonId+kLabelOffset,capture?uiText(L"Face ID（必填）"):uiText(L"人员 ID"));
    setText(window,MaxFaces+kLabelOffset,ui.page==Page::Search?uiText(L"最多人脸（1–5）"):uiText(L"最多人脸（1–10）"));
    setText(window,Group+kLabelOffset,ui.page==Page::Search?uiText(L"搜索范围分组（留空为全部）"):uiText(L"人员分组"));
    setText(window,Tag+kLabelOffset,ui.page==Page::Search?uiText(L"搜索范围标签（留空为全部）"):uiText(L"人员标签"));
    setText(window,Threshold+kLabelOffset,ui.page==Page::Search?uiText(L"相似度阈值（0.75–0.85）"):uiText(L"相似度阈值（0–1）"));
    setText(window,GoGallery,ui.page==Page::Verification?uiText(L"先采集基准"):uiText(L"人脸库"));
    if (!comparison) setText(window,PickA,detection?uiText(L"选择图片并检测"):ui.page==Page::Enrollment?uiText(L"选择待录入图片"):uiText(L"选择基准图片"));
    ToolbarLayout toolbar(live_camera?24:32,width-24,0);
    const int parameter_width=hasFeatureParameters(ui.page)
        ? 24+std::max({metrics.measure(uiText(L"收起参数")).cx,metrics.measure(uiText(L"参数设置")).cx,
                      metrics.measure(uiText(L"参数设置 *")).cx}) : 0;
    const SearchToolbarLayout search_toolbar(width,chineseUi(),ui.parameters_only,parameter_width);
    std::vector<std::pair<int,UiRect>> toolbar_controls;
    auto placeTool=[&](int id,UiRect area){
        toolbar_controls.emplace_back(id,area);
        showControl(id);
    };
    auto cameraToggle=[&](UiRect area){
        toolbar_controls.emplace_back(Open,area);
        toolbar_controls.emplace_back(Close,area);
        const auto state=ui.app.current();
        showControl(state->settings.page==ui.page&&state->camera_open?Close:Open);
    };
    auto isCombo=[](int id){return id==Device||id==DefaultDevice||id==ReferenceChoice||id==Resolution||id==Rotation;};
    auto tool=[&](int id,int w,int following=0){
        if (!isCombo(id) && id!=CameraZoom) w=std::max(w,int(metrics.measure(text(window,id)).cx)+(id==Mirror?44:24));
        placeTool(id,toolbar.place(w,following));
    };
    if(live_camera&&!guided&&ui.page!=Page::Search){
        tool(Device,width<1100?180:224);tool(RefreshDevices,chineseUi()?56:76);
        const int camera_width=std::max(metrics.measure(text(window,Open)).cx,metrics.measure(text(window,Close)).cx)+24;
        cameraToggle(toolbar.place(std::max(120,camera_width)));
    }
    if(settings){tool(Resolution,160);tool(Rotation,120);tool(Mirror,chineseUi()?112:144);}
    if (settings) {
        tool(DefaultDeviceLabel, 116, ToolbarLayout::gap + 236); tool(DefaultDevice, 236);
        send(window, DefaultDevice, CB_SETDROPPEDWIDTH, px(360), 0);
        const int reset_width=std::max(116,int(metrics.measure(text(window,CameraZoomReset)).cx)+24);
        tool(CameraZoomLabel, 196, 156+reset_width+2*ToolbarLayout::gap);
        tool(CameraZoom, 156); tool(CameraZoomReset, reset_width);
    }
    if(ui.page==Page::Search){
        placeTool(Parameters,search_toolbar.parameters);
        if(!ui.parameters_only){
            placeTool(Device,search_toolbar.device);placeTool(RefreshDevices,search_toolbar.refresh);
            cameraToggle(search_toolbar.camera);
            placeTool(Enroll,search_toolbar.enroll);placeTool(GoGallery,search_toolbar.gallery);
        }
    }
    if(ui.page==Page::ImageSearch)tool(GoGallery,104);
    const FaceFlowToolbarLayout flow_toolbar(width,chineseUi(),ui.page==Page::Verification,ui.parameters_only,parameter_width);
    if(guided){
        placeTool(Parameters,flow_toolbar.parameters);
        if(!ui.parameters_only){
            placeTool(Device,flow_toolbar.device);placeTool(RefreshDevices,flow_toolbar.refresh);
            cameraToggle(flow_toolbar.camera);
            if(ui.page==Page::Verification)placeTool(ui.rendered_reference_ids->empty()?GoGallery:ReferenceChoice,flow_toolbar.actions);
        }
    }
    if(hasFeatureParameters(ui.page)&&ui.page!=Page::Search&&!guided)tool(Parameters,parameter_width);
    if (!ui.capture_preview && ui.page == Page::Enrollment) { tool(PickA,136); tool(ImageEnroll,136); }
    if (!ui.capture_preview && ui.page == Page::Reference) { tool(ImageReference,136); tool(ImportReference,116); }

    if (preview_first && !guided && ui.page!=Page::Search && !settings) {
        const int primary_width=std::max(160,24+int(metrics.measure(primaryTitle(ui.page)).cx));
        const int cancel_width=std::max(112,int(metrics.measure(uiText(ui.page==Page::Enrollment?L"取消采集":L"取消流程")).cx)+24);
        const auto pair=toolbar.place(primary_width+ToolbarLayout::gap+cancel_width);
        const int cancel_left=toolbar.right-cancel_width;
        placeTool(Primary,{toolbar.right-pair.width(),pair.top,cancel_left-ToolbarLayout::gap,pair.bottom});
        placeTool(Cancel,{cancel_left,pair.top,toolbar.right,pair.bottom});
    }
    const int toolbar_height=ui.page==Page::Search?search_toolbar.height:guided?flow_toolbar.height:toolbar.y+ToolbarLayout::control_height;
    const int header = ui.guide_subtitle_left ? CameraPageLayout::single_line_header_height : CameraPageLayout::header_height;
    const CameraPageLayout live_layout(metrics_footer ? body_height - 42 : height - 16, toolbar_height, detection, header);
    const int toolbar_top = preview_first ? live_layout.toolbar_top : live_camera ? header : 86;
    for (const auto& [id,area] : toolbar_controls) {
        // The combo height includes its drop-down. Center the closed control in the row.
        RECT box{};
        if (isCombo(id)) GetWindowRect(child(window,id), &box);
        const int inset = isCombo(id) ? (area.height()-MulDiv(box.bottom-box.top,96,ui.theme.dpi))/2 : id==CameraZoom ? 9 : 0;
        move(id,area.left,toolbar_top+area.top+inset,area.width(),isCombo(id)?280:area.height());
    }
    ui.card_top = preview_first ? live_layout.preview_top : toolbar_top + toolbar_height + 16;
    const int left=pane?ui.main_left+ui.parameter_width+16:ui.main_left;
    const int bottom = preview_first ? live_layout.preview_bottom : body_height - 94;
    const bool wide_footer = capture && ui.capture_preview && width<1050;
    const int pane_bottom=preview_first?bottom:body_height-(wide_footer?94:ui.parameters_only?24:48);
    ui.parameters=rect(ui.main_left,ui.card_top,ui.parameter_width,std::max(1,pane_bottom-ui.card_top));
    ui.canvas=rect(left,ui.card_top,std::max(1,width-left-24),std::max(1,bottom-ui.card_top));
    if (detection) {
        move(DetectionShutter, (left+width-24)/2-34, bottom-80, 68, 68);
        showControl(DetectionShutter);
    }
    const int form_top=ui.card_top+(ui.page==Page::Search&&pane?94:44);
    const bool reserve_actions=wide_footer || (hasFeatureParameters(ui.page)&&pane);
    const int form_bottom=preview_first?pane_bottom-64:body_height-(ui.parameters_only?124:reserve_actions?104:56);
    ui.view_height=std::max(1,form_bottom-form_top);
    positionControl(ui.pane,px(ui.main_left+10+frame.offset),px(form_top),px(ui.parameter_width-20),px(ui.view_height));
    if (guided && pane) {
        send(window,Actions,CB_SETDROPPEDWIDTH,px(400),0);
    }
    struct FormControl { int id, top, height, left=8, width=0; };
    std::vector<FormControl> form;
    int y=4;
    const int form_width=ui.parameter_width-54;
    auto labelHeight=[&](int id,int width){return std::max(24,int(metrics.measure(text(window,id+kLabelOffset),width).cy)+2);};
    auto hintRow=[&](int id) {
        const int height=metrics.measure(text(window,id),form_width).cy+4;
        form.push_back({id,y,height});
        y+=height+8;
    };
    auto row=[&](int id,bool labelled=true){
        if(labelled&&child(window,id+kLabelOffset)){
            const int label_height=labelHeight(id,form_width);
            form.push_back({id+kLabelOffset,y,label_height});
            y+=label_height+2;
        }
        int height=ToolbarLayout::control_height;
        const auto style=GetWindowLongPtrW(child(window,id),GWL_STYLE);
        if ((style & (BS_TYPEMASK|BS_MULTILINE))==(BS_AUTOCHECKBOX|BS_MULTILINE))
            height=std::max(height,int(metrics.measure(text(window,id),form_width-38).cy)+8);
        form.push_back({id,y,id==SearchMode||id==Actions?280:height});
        y+=height+10;
        if (ui.invalid_field==id) hintRow(ParameterErrorHint);
    };
    if (capture && ui.capture_preview) {
        const int guide_height=std::max(92,int(metrics.measure(text(window,SearchGuide),form_width).cy)+4);
        form.push_back({SearchGuide,y,guide_height});
        y += guide_height+8;
        row(PersonId);
        if (ui.page == Page::Enrollment) { row(Group); row(Tag); }
    }
    switch(ui.page){
        case Page::Detection:row(MaxFaces);row(Details,false);row(DetectionBoxes,false);break;
        case Page::Reference:if(ui.capture_preview){row(ImageReference,false);row(ImportReference,false);row(ExportPreview,false);}break;
        case Page::Enrollment:if(ui.capture_preview){row(PickA,false);row(ImageEnroll,false);}break;
        case Page::Verification:row(Threshold);row(Actions,false);if(selection(window,Actions)==7)row(CustomActions);row(Silent,false);row(Multiple,false);row(ExportFeature,false);break;
        case Page::Liveness:row(Actions,false);if(selection(window,Actions)==7)row(CustomActions);row(ExportPreview,false);break;
        case Page::Search:
            row(SearchMode,false);
            if(ui.parameters_only&&ui.parameter_width>=540){
                const int column=(ui.parameter_width-70)/2;
                const auto pair=[&](int first,int second,bool second_label=true){
                    const int label_height=std::max(labelHeight(first,column),second_label?labelHeight(second,column):0);
                    const int second_x=8+column+16;
                    form.push_back({first+kLabelOffset,y,label_height,8,column});
                    if(second_label)form.push_back({second+kLabelOffset,y,label_height,second_x,column});
                    y+=label_height+2;
                    form.push_back({first,y,ToolbarLayout::control_height,8,column});
                    form.push_back({second,y,ToolbarLayout::control_height,second_x,column});
                    y+=ToolbarLayout::control_height+10;
                    if (ui.invalid_field==first || ui.invalid_field==second) hintRow(ParameterErrorHint);
                };
                const bool multi=selection(window,SearchMode)==1;
                pair(Threshold,multi?MaxFaces:Silent,multi);
                if (!multi && checked(window, Silent)) row(RgbThreshold);
                pair(Group,Tag);pair(Interval,Timeout);
            }else{
                if(selection(window,SearchMode)==1)row(MaxFaces);else row(Silent,false);
                row(Threshold);
                if (selection(window, SearchMode) == 0 && checked(window, Silent)) row(RgbThreshold);
                row(Group);row(Tag);row(Interval);row(Timeout);
            }
            hintRow(IntervalHint);
            break;
        default:break;
    }
    ui.content_height=y;
    ui.scroll=std::clamp(ui.scroll,0,std::max(0,y-ui.view_height));
    for(const auto& entry : form){
        move(entry.id,entry.left,entry.top-ui.scroll,entry.width?entry.width:form_width,entry.height);
        showControl(entry.id);
    }
    if(ui.page==Page::Search){
        HWND after=HWND_TOP;
        for(const auto& entry:form){
            const auto control=child(window,entry.id);
            if(GetWindowLongPtrW(control,GWL_STYLE)&WS_TABSTOP){
                SetWindowPos(control,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);after=control;
            }
        }
    }
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,y-1),static_cast<UINT>(ui.view_height),ui.scroll,0};SetScrollInfo(ui.pane,SB_VERT,&info,FALSE);
    if(hasFeatureParameters(ui.page)&&pane){move(Apply,ui.main_left+16,preview_first?pane_bottom-50:body_height-(ui.parameters_only?72:94),ui.parameter_width-32);showControl(Apply);}
    if(ui.parameters_only)move(Status,ui.main_left+16,height-116,ui.parameter_width-32,32);
    if(ui.page==Page::Search&&pane){const int half=(ui.parameter_width-40)/2;move(ResetSearch,ui.main_left+16,ui.card_top+42,half);move(CancelSettings,ui.main_left+24+half,ui.card_top+42,half);showControl(ResetSearch);showControl(CancelSettings);}
    if (!preview_first && !guided && ui.page!=Page::Search && !comparison) {
        const int again=capture&&ui.capture_preview?StartFlow:ui.page==Page::ImageSearch?SearchImageAgain:0;
        const int columns=again?3:2, gap=12, first=(wide_footer?ui.main_left:left)+8;
        const int slot=std::min(240,(width-24-first-(columns-1)*gap)/columns);
        move(Primary,first,body_height-82,slot);
        if(again){move(again,first+slot+gap,body_height-82,slot);showControl(again);}
        move(Cancel,first+(columns-1)*(slot+gap),body_height-82,slot);
    }
    if (comparison) {
        ui.canvas = rect(24,86,width-48,height-110);
        const ComparisonLayout view({ui.canvas.left,ui.canvas.top,ui.canvas.right,ui.canvas.bottom},ui.theme.dpi);
        const auto place = [&](int id,UiRect area) {
            positionControl(child(window,id),area.left,area.top,area.width(),area.height()); showControl(id);
        };
        place(PickA,view.choose[0]); place(PickB,view.choose[1]);
        place(ComparisonClearA,view.clear[0]); place(ComparisonClearB,view.clear[1]);
        place(ComparisonSummary,view.summary); place(ComparisonNote,view.note); place(Primary,view.primary);
        font(ComparisonSummary,ui.theme.result); font(ComparisonNote,ui.theme.small);
        place(ComparisonThresholdHint,view.threshold_hint); font(ComparisonThresholdHint,ui.theme.small_bold);
    }
    if(guided&&!ui.parameters_only){
        ui.flow_layout.emplace(UiRect{left,ui.card_top,width-24,bottom});
        const auto& view=*ui.flow_layout;
        ui.canvas=rect(view.preview.left,view.preview.top,view.preview.width(),view.preview.height());
        move(Primary,view.primary.left,view.primary.top,view.primary.width(),view.primary.height());
        move(Cancel,view.cancel.left,view.cancel.top,view.cancel.width(),view.cancel.height());
        move(Status,view.message.left,view.message.top,view.message.width(),view.message.height());
        font(Status,ui.theme.body);
    }
    ui.search_layout.reset();
    if(ui.page==Page::Search&&!ui.parameters_only){
        ui.search_layout.emplace(UiRect{left,ui.card_top,width-24,bottom});
        const auto& view=*ui.search_layout;
        ui.canvas=rect(view.preview.left,view.preview.top,view.preview.width(),view.preview.height());
        const auto place=[&](int id,const UiRect& r){move(id,r.left,r.top,r.width(),r.height());};
        place(SearchCaption,view.summary);place(SearchResults,view.details);place(CopySearch,view.copy);place(Primary,view.primary);
        if(view.summary.height())showControl(SearchCaption);
        for(int id:{SearchResults,CopySearch})showControl(id);
        font(SearchCaption,ui.theme.small);font(SearchResults,ui.theme.body);
    }
    if(ui.parameters_only)ui.canvas={};
    if(gallery){
        ui.gallery_layout.emplace(width,height);const auto& view=*ui.gallery_layout;
        const auto place=[&](int id,UiRect r){move(id,r.left,r.top,r.width(),r.height());showControl(id);};
        place(QueryId,view.query);place(LookupPerson,view.find);place(ClearQuery,view.clear);place(GalleryMenu,view.menu);
        if (ui.import_panel) {
            const ImportPanelLayout panel(view.list);
            place(ImportHeading,panel.heading); place(ImportDetails,panel.details); place(ImportBar,panel.progress); place(ImportAction,panel.action);
            font(ImportHeading,ui.theme.result); font(ImportDetails,ui.theme.small);
        } else place(People,view.list);
        place(GalleryAdd,view.add);place(UpdatePerson,view.edit);place(DeletePerson,view.remove);place(GalleryCopy,view.copy);
        place(Status,view.status);font(Status,ui.theme.small);
        setText(window,UpdatePerson,uiText(L"编辑"));setText(window,DeletePerson,uiText(L"删除"));
        ui.canvas=rect(view.card.left,view.card.top,view.card.width(),view.card.height());
        galleryRowMetrics(ui,view.row_height);
        const auto columns=GalleryLayout::columns(view.list.width()-20);
        for(int i=0;i<4;++i)if(ListView_GetColumnWidth(child(window,People),i)!=px(columns[i]))
            ListView_SetColumnWidth(child(window,People),i,px(columns[i]));
    }
    ui.image_search.layout(ui.canvas,ui.page==Page::ImageSearch);
}
void layout(Ui& ui) {
    if (!ui.pane || !ui.recognition_viewport) return;
    std::unordered_set<HWND> visible;
    arrange(ui, visible);
    // Keep focused controls visible across layouts. Repaint old and new bounds once every
    // child, scrollbar and thumbnail has reached its final state.
    for (const auto handle : ui.layout_controls) applyVisibility(handle,visible);
    RedrawWindow(ui.app.window,nullptr,nullptr,kRedrawLayout | RDW_UPDATENOW);
}
void revealFeatureFocus(Ui& ui){
    const auto focus=GetFocus();
    if(IsWindowVisible(ui.pane)&&focus&&IsChild(ui.pane,focus))
        SendMessageW(ui.pane,kRevealFocusedControl,0,reinterpret_cast<LPARAM>(focus));
    else if(ui.page==Page::Home&&focus){
        const int index=GetDlgCtrlID(focus)-HomeBase;
        if(index>=0&&index<kFeatureCount){
            const int next=homeGeometry(ui).reveal(index,ui.home_scroll);
            if(next!=ui.home_scroll){ui.home_scroll=next;layout(ui);}
        }
    }
    else if(ui.page==Page::Gallery&&focus==child(ui.app.window,People)){
        const int selected=ListView_GetNextItem(focus,-1,LVNI_SELECTED);
        if(selected>=0)ListView_EnsureVisible(focus,selected,FALSE);
    }
    else if(ui.page==Page::Recognition&&focus&&IsChild(ui.recognition_viewport,focus))
        SendMessageW(ui.app.window,kRevealFocusedControl,0,reinterpret_cast<LPARAM>(focus));
}
void scrollHome(Ui& ui, int position) {
    const int next = homeGeometry(ui).clampScroll(position);
    if (next == ui.home_scroll) return;
    ui.home_scroll = next;
    layout(ui);
}
std::wstring updatedTime(int64_t milliseconds) {
    if (milliseconds <= 0 || milliseconds > INT64_C(253402300799999)) return L"—";
    ULARGE_INTEGER ticks{}; ticks.QuadPart = (static_cast<ULONGLONG>(milliseconds) + 11644473600000ULL) * 10000ULL;
    FILETIME file{ticks.LowPart, ticks.HighPart}; SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&file, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return L"—";
    std::wostringstream value; value << std::setfill(L'0') << local.wYear << L"-" << std::setw(2) << local.wMonth << L"-" << std::setw(2) << local.wDay
        << L" " << std::setw(2) << local.wHour << L":" << std::setw(2) << local.wMinute << L":" << std::setw(2) << local.wSecond;
    return value.str();
}
// Keep the existing ListView rows when loading the next page. Rebuild only if visible metadata changes.
void syncGalleryRows(Ui& ui, const Snapshot& state) {
    if (ui.rendered_gallery==state.gallery_rows) return;
    const auto& existing=ui.rendered_gallery->people;
    const auto& people=state.gallery_rows->people;
    const auto same_row = [](const Person& a, const Person& b) {
        return a.id == b.id && a.group == b.group && a.tag == b.tag && a.updated == b.updated;
    };
    const bool append = existing.size() <= people.size()
        && std::equal(existing.begin(), existing.end(), people.begin(), same_row);

    const auto window = ui.app.window;
    const auto list = child(window, People);
    if (append && existing.size()==people.size()) {
        ui.rendered_gallery=state.gallery_rows;
        InvalidateRect(list,nullptr,FALSE);
        return;
    }
    const auto selected_index = ListView_GetNextItem(list,-1,LVNI_SELECTED);
    const auto selected_id = selected_index >= 0 && static_cast<size_t>(selected_index) < existing.size() ? existing[static_cast<size_t>(selected_index)].id : std::string();
    const int top = ListView_GetTopIndex(list);
    ui.rendering_list = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0); if (!append) ListView_DeleteAllItems(list);
    for (size_t index = append ? existing.size() : 0; index < people.size(); ++index) {
        const auto& person = people[index]; const auto id = widen(person.id);
        LVITEMW item{}; item.mask = LVIF_TEXT | LVIF_IMAGE; item.iImage = 0; item.iItem = static_cast<int>(index); item.pszText = const_cast<wchar_t*>(id.c_str());
        ListView_InsertItem(list, &item);
        auto group = widen(person.group), tag = widen(person.tag), updated = updatedTime(person.updated);
        ListView_SetItemText(list, item.iItem, 1, group.data()); ListView_SetItemText(list, item.iItem, 2, tag.data()); ListView_SetItemText(list, item.iItem, 3, updated.data());
        if (person.id == selected_id) ListView_SetItemState(list, item.iItem, LVIS_SELECTED, LVIS_SELECTED);
    }
    if (!append && !people.empty()) {
        RECT row{};
        if(ListView_GetItemRect(list,0,&row,LVIR_BOUNDS))ListView_Scroll(list,0,std::min(top,static_cast<int>(people.size()-1))*(row.bottom-row.top));
    }
    ui.rendered_gallery=state.gallery_rows;
    SendMessageW(list, WM_SETREDRAW, TRUE, 0); InvalidateRect(list, nullptr, TRUE);
    ui.rendering_list = false;
}
// Keep WM_PAINT on the same immutable frame as the labels and the copyable result.
// Return true only when the preview is the sole region that needs attention.
bool updateSearchPreview(Ui& ui, const std::shared_ptr<const Snapshot>& snapshot, bool frame_only) {
    const auto& state=*snapshot;
    const auto previous=std::exchange(ui.search_snapshot,ui.page==Page::Search ? snapshot : nullptr);
    const bool current_view=ui.search_snapshot && state.settings.page==Page::Search && state.view_generation==ui.app.generation;
    const auto now=flowClockMs();
    const bool was_fresh=ui.search_overlay_fresh;
    ui.search_overlay_fresh=current_view && state.camera_open && state.preview &&
        !state.paused && !state.error && !state.fatal && !ui.app.cameraSuspended() &&
        searchOverlayFresh(now,state.preview_at_ms,state.analysis_at_ms);
    const bool same_view=previous && previous->view_generation==state.view_generation;
    if(!ui.search_overlay_fresh)ui.search_overlay.clear(current_view ? state.analysis_at_ms : -1);
    else {
        if(!same_view)ui.search_overlay.clear();
        ui.search_overlay.observe(state.update,state.analysis_at_ms,now,state.preview->width,state.preview->height);
    }
    if(ui.search_overlay.takeChanges()) {
        for(size_t i=0;i<ui.search_labels.size();++i) {
            auto& label=ui.search_labels[i];
            const auto* score=ui.search_overlay.sample(i);
            label.text=score ? widen(searchFaceText(*score,score->faces[0],state.settings.search.multi_face)) : L"";
            label.extent={};
        }
    } else if(frame_only && same_view && was_fresh && ui.search_overlay_fresh && ui.display_timer &&
              !ui.parameters_only && !state.busy && !ui.pending_command && !ui.dirty && ui.parameter_notice.empty() &&
              (ui.search_has_caption || state.update.message==previous->update.message)) {
        if(state.preview!=previous->preview || state.analysis_at_ms!=previous->analysis_at_ms)
            InvalidateRect(ui.app.window,&ui.canvas,FALSE);
        return true;
    }
    ui.search_has_caption=false;
    return false;
}
// Render a worker snapshot. Only matching page/request generations may expose
// identities or schedule a confirmation/result dialog. No SDK calls occur here.
//
// 仅根据快照更新 UI；页面/请求代次匹配后才显示身份或弹窗，此处不调用 SDK。
void updatePresentation(Ui& ui, const Snapshot& state, bool current_view) {
    const auto window = ui.app.window;
    // Only live overlays, action countdowns and paged lists need periodic updates.
    const bool timed = current_view && !ui.app.cameraSuspended() &&
        ((ui.page == Page::Search && state.camera_open && !state.paused) ||
         (ui.flow_layout && state.flow_active && state.update.action_deadline_ms) ||
         (ui.page == Page::Gallery && state.gallery_more && !ui.import_panel && !state.error));
    if (timed != ui.display_timer) {
        if (timed) ui.display_timer = SetTimer(window,kDisplayTimer,100,nullptr) != 0;
        else { KillTimer(window,kDisplayTimer); ui.display_timer = false; }
    }
    const bool result_on_screen = ui.page == Page::Recognition && !ui.recognition_result.title.empty() &&
        !ui.app.cameraSuspended() && (ui.recognition_outcome == DemoFlowOutcome::Passed || ui.recognition_outcome == DemoFlowOutcome::Rejected);
    if (ui.speech_generation != ui.app.generation) {
        if (!result_on_screen) ui.speech.stop();
        ui.speech_generation = ui.app.generation;
    }
    if (!result_on_screen) {
        const bool capture = isCapturePage(ui.page) && (state.camera_open || state.pending_reference || state.pending_enrollment);
        const bool flow = isFaceFlowPage(ui.page) && state.flow_active;
        if (!current_view || ui.app.cameraSuspended() || state.error || (!capture && !flow)) ui.speech.stop();
        else if (!state.update.speech.empty()) ui.speech.speak(widen(state.update.speech), state.update.speech_step);
        else if (!state.flow_active) ui.speech.stop();
    }
    const bool show_metrics=showsMetrics(ui.page);
    const bool camera_footer=show_metrics && usesCamera(ui.page);
    std::wstring status;
    if ((ui.parameters_only || camera_footer) && (state.error || state.fatal)) {
        status=widen(state.update.message);
    } else if (ui.page==Page::Home && !state.error && !state.fatal) {
        status=uiText(L"人脸数据在本机处理与保存");
    } else if (!ui.parameter_notice.empty()) {
        status=ui.parameter_notice;
    } else if (ui.parameters_only) {
        if (ui.dirty) status=uiText(L"参数有未应用修改，请先应用参数。");
    } else if (camera_footer && (state.busy || ui.pending_command)) {
        status=uiText(L"处理中，请稍候…");
    } else {
        status=widen(state.update.message);
    }
    if (isFaceFlowPage(ui.page) && !ui.parameters_only && ui.dirty) {
        const auto hint=uiText(L"参数有未应用修改，请先应用参数。");
        if (status.empty()) status=hint;
        else if (status!=hint) status+=std::wstring(L"\r\n")+hint;
    }
    setText(window,Status,status);
    setVisible(child(window,Metrics), show_metrics);
    setVisible(child(window,Status), (ui.page!=Page::Search || ui.parameters_only) && ui.page!=Page::Comparison);
    if (show_metrics) {
        std::wostringstream metrics;
        if (ui.page == Page::Detection) metrics << uiText(L"当前人脸 ") << state.update.faces.size();
        else if (ui.page == Page::Reference) metrics << uiText(L"采集基准 ") << state.reference_ids->size() << uiText(L" 份");
        else if (ui.page != Page::CameraSettings) metrics << uiText(L"人脸库 ") << state.total << uiText(L" 条");
        if (current_view && state.camera_open) {
            if (ui.page != Page::CameraSettings) metrics << L" | ";
            metrics << std::fixed << std::setprecision(1) << uiText(L"采集 ") << state.capture_fps << L" FPS";
            if (ui.page != Page::CameraSettings) metrics << uiText(L" | 分析 ") << state.analysis_fps
                << uiText(L" FPS | 推理 ") << state.inference_ms << L" ms";
        }
        setText(window,Metrics,metrics.str());
    }
    if (ui.page == Page::Search && !current_view) {
        ui.last_search_results.clear();setText(window,SearchCaption,uiText(L"RGB 人脸搜索"));setText(window,SearchResults,uiText(L"正在切换流程，等待新结果…"));
    }
    if (ui.page == Page::Search && current_view && !ui.parameters_only) {
        const auto next = !state.total ? Enroll : !state.search_population ? Parameters : state.camera_open ? Primary : Open;
        if (const auto previous = std::exchange(ui.search_action,next); previous != next)
            for (int id : {previous,next}) InvalidateRect(child(window,id),nullptr,FALSE);
        const auto& options = state.settings.search;
        std::wostringstream mode, detail;
        mode << (options.multi_face ? uiText(L"M:N · 不检测活体") : options.liveness ? uiText(L"1:N · 活体已开启") : uiText(L"1:N · 活体未开启"));
        mode << uiText(L" | 阈值 ") << searchThresholdText(options.threshold) << uiText(L" | 范围 ") << state.search_population << uiText(L" 人");
        if(!options.group.empty())mode << uiText(L" | 分组 ") << widen(options.group);
        if(!options.tag.empty())mode << uiText(L" | 标签 ") << widen(options.tag);
        if (state.error || state.fatal) detail << widen(state.update.message);
        else if (!ui.parameter_notice.empty()) detail << ui.parameter_notice;
        else if (ui.dirty) detail << uiText(L"参数有未应用修改，请先应用参数。");
        else if (state.paused) detail << uiText(L"已暂停；恢复后重新识别。");
        else if (!state.total) detail << uiText(L"点击“人脸录入”添加人员，或进入“人脸库”批量导入。");
        else if (!state.search_population) detail << uiText(L"当前范围没有人员，请在参数设置中检查分组和标签。");
        else if (!state.camera_open) detail << uiText(L"打开摄像头开始搜索。");
        else if (!ui.search_overlay_fresh) detail << uiText(L"等待新的识别结果…");
        else if (state.update.faces.empty()) detail << widen(state.update.message);
        else {
            const auto best = ui.search_overlay.captions(options.multi_face,!options.multi_face&&options.liveness,chineseUi());
            ui.search_has_caption=!best.empty();
            const auto& status=ui.search_has_caption?best:state.update.message;
            detail << (status.empty()?uiText(L"搜索中"):widen(status));
        }
        const auto full=mode.str()+L"\r\n"+detail.str();
        if(full!=ui.last_search_results){
            ui.last_search_results=full;
            setText(window,SearchCaption,mode.str());setText(window,SearchResults,detail.str());
        }
    }
    EnableWindow(child(window,CopySearch),ui.page==Page::Search&&!ui.parameters_only&&current_view&&!state.busy&&!ui.pending_command&&!ui.last_search_results.empty());
}

void invalidateCameraPreview(Ui& ui) {
    const auto window = ui.app.window;
    if (ui.parameters_only) return;
    InvalidateRect(window, &ui.canvas, FALSE);
    const auto invalidate = [&](UiRect r) {
        RECT area{ui.theme.px(r.left+ui.content_offset),ui.theme.px(r.top),
            ui.theme.px(r.right+ui.content_offset),ui.theme.px(r.bottom)};
        InvalidateRect(window,&area,FALSE);
    };
    if (ui.search_layout) {
        invalidate(ui.search_layout->badge);
        invalidate(ui.search_layout->notice);
    }
    if (ui.flow_layout) invalidate(ui.flow_layout->badge);
}

void update(Ui& ui, bool worker_notification = false) {
    const auto state = ui.app.current(); const auto window = ui.app.window;
    const bool current_camera = usesCamera(ui.page) && ui.isCurrent(*state);
    if (ui.page == Page::Detection) {
        // The primary face comes first. Pitch, yaw and roll must each be strictly between -20° and 20°.
        //
        // 多人时只看第一张脸（主脸）。俯仰、偏航、翻滚角的绝对值都小于 20° 才启用快门。
        const bool enabled = current_camera && state->camera_open && !ui.app.cameraSuspended() && !state->busy &&
            !state->update.details.empty() && isFrontal(state->update.details.front().face);
        EnableWindow(child(window, DetectionShutter), enabled);
    }
    const bool frame_only = worker_notification && current_camera && ui.rendered_controls_revision == state->controls_revision;
    if ((ui.page==Page::Search || ui.search_snapshot) && updateSearchPreview(ui,state,frame_only)) return;
    if (frame_only) {
        updatePresentation(ui,*state,true);
        invalidateCameraPreview(ui);
        return;
    }
    ui.rendered_controls_revision = state->controls_revision;
    if (state->camera_list && state->camera_list != ui.camera_list) {
        const auto selected = selectedCameraLink(ui);
        if (!ui.camera_list->error.empty() && ui.parameter_notice == widen(ui.camera_list->error))
            ui.parameter_notice.clear();
        ui.camera_list = state->camera_list;
        showDeviceChoices(ui, selected, selected.empty());
        if (usesCamera(ui.page) && !ui.camera_list->error.empty()) ui.parameter_notice = widen(ui.camera_list->error);
    }
    // Keep recognition visible while the worker validates a photo. Open the shared preview only for its result.
    if (ui.page == Page::Recognition && ui.pending_command && state->completed_command == ui.pending_command &&
        state->view_generation == ui.app.generation && !state->busy) {
        if (state->settings.page == Page::Reference && state->pending_reference) {
            ui.history.moved(Page::Recognition, Page::Reference);
            ui.page = Page::Reference;
            ui.album_reference = true;
            ui.scroll = 0; ui.page_wheel = {}; ui.strip_wheel = {};
            ui.creating = true;
            setText(window, PersonId, L"");
            ui.creating = false;
        } else if (state->error) {
            ui.parameter_notice = widen(state->update.message);
        }
    }
    const bool current_view = ui.isCurrent(*state);
    if (current_view && ui.page==Page::Recognition) {
        if (ui.reference_photo_view!=state->view_generation) layout(ui);
        if (ui.recognition_photos!=state->reference_photos) {
            ui.recognition_photos=state->reference_photos;
            for (int i=0;i<ui.recognition_visible;++i) InvalidateRect(child(window,RecognitionReferenceBase+i),nullptr,FALSE);
        }
    }
    const bool import_panel = current_view && ui.page == Page::Gallery && state->import_progress
        && state->import_command != ui.dismissed_import;
    if (ui.import_panel != import_panel) {
        ui.import_panel = import_panel; layout(ui);
        if (import_panel && GetActiveWindow() == window) SetFocus(child(window,ImportAction));
    }
    if (import_panel) {
        const auto& progress = *state->import_progress;
        const bool stopping = state->importing && ui.stopping_import == state->import_command;
        setText(window,ImportHeading,widen(importTitle(progress,state->importing,state->error)) + L" · " + widen(state->import_source));
        setText(window,ImportDetails,widen(state->error ? state->update.message + "\r\n" + importCounts(progress) : importDetails(progress)));
        setText(window,ImportAction,uiText(state->importing ? stopping ? L"正在停止…" : L"停止导入" : L"查看人脸库"));
        EnableWindow(child(window,ImportAction),!state->importing || !stopping);
        const bool marquee = state->importing && (progress.phase == ImportPhase::Reading || progress.phase == ImportPhase::Validating);
        const auto bar = child(window,ImportBar);
        if (ui.import_marquee != marquee) {
            auto style = GetWindowLongPtrW(bar,GWL_STYLE);
            SetWindowLongPtrW(bar,GWL_STYLE,marquee ? style | PBS_MARQUEE : style & ~PBS_MARQUEE);
            SendMessageW(bar,PBM_SETMARQUEE,marquee,40); ui.import_marquee = marquee;
        }
        if (!marquee) { SendMessageW(bar,PBM_SETRANGE32,0,1000); SendMessageW(bar,PBM_SETPOS,importPosition(progress),0); }
        SendMessageW(bar,PBM_SETSTATE,state->error?PBST_ERROR:progress.stopped||progress.failed?PBST_PAUSED:PBST_NORMAL,0);
    }
    if (ui.page == Page::Gallery) setVisible(child(window,People),current_view && !import_panel && !state->gallery_rows->people.empty());
    const bool preview = current_view && ((ui.page == Page::Enrollment && state->pending_enrollment) || (ui.page == Page::Reference && state->pending_reference));
    if(ui.rendered_reference_ids!=state->reference_ids){
        if (state->reference_ids->size() > ui.rendered_reference_ids->size()) ui.recognition_offset = 0;
        const bool creating=ui.creating;ui.creating=true;
        const int previous=selection(window,ReferenceChoice);
        const auto id=previous>=0&&static_cast<size_t>(previous)<ui.rendered_reference_ids->size()?(*ui.rendered_reference_ids)[static_cast<size_t>(previous)]:std::string();
        ui.rendered_reference_ids=state->reference_ids;send(window,ReferenceChoice,CB_RESETCONTENT,0,0);
        int selected=-1;
        for(size_t i=0;i<ui.rendered_reference_ids->size();++i){const auto value=widen((*ui.rendered_reference_ids)[i]);send(window,ReferenceChoice,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(value.c_str()));if((*ui.rendered_reference_ids)[i]==id)selected=static_cast<int>(i);}
        send(window,ReferenceChoice,CB_SETCURSEL,selected,0);ui.creating=creating;layout(ui);
    }
    if (ui.capture_preview != preview) {
        ui.capture_preview = preview;
        ui.focus_capture_id = preview;
        layout(ui);
    }
    if (state->completed_command >= ui.pending_command) ui.pending_command = 0;
    if (state->fatal) { ui.pending_command=ui.return_after_save=ui.return_after_reference=ui.close_settings_after=0; }
    const bool can_select_input = !state->busy && !ui.pending_command && !state->fatal;
    const bool ready = can_select_input && !state->flow_active;
    // Set each control's final state directly; enabling everything first makes disabled controls flicker.
    for (int id : {Details, SearchMode, Threshold, RgbThreshold, Interval, Timeout, Actions, Multiple,
                  RefreshGallery})
        EnableWindow(child(window, id), ready);
    for (int id : {PersonId, Group, Tag}) EnableWindow(child(window, id), can_select_input);
    if (ui.focus_capture_id && can_select_input && GetActiveWindow() == window && IsWindowVisible(child(window,PersonId))) {
        ui.focus_capture_id = false;
        SetFocus(child(window,PersonId));
    }
    const bool have_camera = !ui.camera_list->devices.empty();
    const bool can_verify = ui.page != Page::Verification || state->has_reference;
    EnableWindow(child(window, Open), current_view && ready && !state->camera_open && have_camera && can_verify && usesCamera(ui.page));
    const bool camera_tools=usesCamera(ui.page)&&!ui.parameters_only&&!ui.album_reference&&!(isCapturePage(ui.page)&&ui.capture_preview);
    setVisible(child(window,Open),camera_tools && (!current_view || !state->camera_open));
    setVisible(child(window,Close),camera_tools && current_view && state->camera_open);
    EnableWindow(child(window, Close), state->camera_open || state->busy);
    EnableWindow(child(window, StartFlow), current_view && ready && (state->camera_open||(preview&&have_camera)) && can_verify);
    EnableWindow(child(window, Enroll), ready);
    EnableWindow(child(window, Pause), ready && state->camera_open);
    EnableWindow(child(window, Device),have_camera&&can_select_input&&!state->pending_enrollment&&!state->pending_reference&&can_verify);
    EnableWindow(child(window, RefreshDevices), !state->fatal);
    EnableWindow(child(window, DefaultDevice), ready && (have_camera || !ui.default_camera_link.empty()));
    EnableWindow(child(window, Resolution), ready);
    const bool can_navigate = canNavigate(ui.page, state->busy || ui.pending_command, state->importing);
    for (int i = 0; i < kFeatureCount; ++i) EnableWindow(child(window, HomeBase + i), can_navigate && !state->fatal);
    if (ui.page == Page::Home && ui.home_focus && can_navigate && !state->fatal) {
        const auto focus = GetFocus();
        if (GetActiveWindow() == window && (!focus || focus == window || !IsWindowVisible(focus))) {
            const int index = ui.home_focus - HomeBase;
            scrollHome(ui,homeGeometry(ui).reveal(index,ui.home_scroll));
            SetFocus(child(window,ui.home_focus));
        }
        ui.home_focus = 0;
    }
    const bool recognition_ready = can_navigate && !state->fatal;
    const bool live_actions_valid = !checked(window,RecognitionLiveActions) || hasRecognitionAction(window,false);
    for (int id = RecognitionVerifyVideo; id <= RecognitionScroll; ++id)
        EnableWindow(child(window,id),recognition_ready && (id != RecognitionStart || live_actions_valid));
    for(int i=0;i<24;++i)EnableWindow(child(window,RecognitionReferenceBase+i),can_navigate&&!state->fatal);
    EnableWindow(child(window, Back), !((ui.return_after_save || ui.return_after_reference) && ui.pending_command));
    EnableWindow(child(window, Parameters), can_navigate && !state->fatal);
    EnableWindow(child(window, HomePrevious), ui.home_scroll > 0);
    EnableWindow(child(window, HomeNext), ui.home_scroll < homeGeometry(ui).clampScroll(100000));
    EnableWindow(child(window, Apply), ready);
    EnableWindow(child(window, Silent), ready && (ui.page != Page::Search || selection(window, SearchMode) == 0));
    EnableWindow(child(window, MaxFaces), ready && (ui.page != Page::Search || selection(window, SearchMode) == 1));
    EnableWindow(child(window, CustomActions), ready && selection(window, Actions) == kCustomActionPreset);
    const bool can_save = preview && ready && text(window, PersonId).find_first_not_of(L" \t\r\n\f\v") != std::wstring::npos;
    EnableWindow(child(window,SaveReference),can_save && state->pending_reference);
    EnableWindow(child(window,ReferenceChoice),can_select_input);
    EnableWindow(child(window, PickA), ui.page == Page::Comparison ? !state->fatal
        : isCapturePage(ui.page) ? can_select_input : ready);
    EnableWindow(child(window, PickB), ui.page == Page::Comparison ? !state->fatal : ready);
    EnableWindow(child(window, ImportReference), isCapturePage(ui.page) ? can_select_input : ready);
    EnableWindow(child(window, ImageReference), can_select_input);
    EnableWindow(child(window, ImageEnroll), ready && state->enrollment_photo);
    EnableWindow(child(window, SaveEnrollment), can_save && state->pending_enrollment);
    EnableWindow(child(window, ExportFeature), ready && state->has_reference);
    EnableWindow(child(window, ExportPreview), ready && state->captured);
    EnableWindow(child(window, NextPage), ready && state->gallery_more);
    EnableWindow(child(window, QueryId), !state->importing && !state->fatal);
    for (int id : {LookupPerson, GalleryMenu, GalleryAdd}) EnableWindow(child(window,id),ready);
    EnableWindow(child(window,ClearQuery),ready&&!text(window,QueryId).empty());
    const auto galleryActions=[&]{
        const bool selected=ui.page==Page::Gallery&&!import_panel&&ready&&selectedPerson(ui).has_value();
        for(int id:{UpdatePerson,DeletePerson,GalleryCopy})EnableWindow(child(window,id),selected);
        if(!selected){KillTimer(window,kGalleryCopyTimer);setText(window,GalleryCopy,uiText(L"复制 ID"));}
    };
    EnableWindow(child(window, SearchImageAgain), ready && state->search_photo);
    EnableWindow(child(window, PickSearchImage), !state->fatal && ui.page == Page::ImageSearch);
    EnableWindow(child(window, GoGallery), !state->fatal);
    EnableWindow(child(window, Rotation), ready && ui.page != Page::ImageSearch);
    EnableWindow(child(window, Mirror), ready && ui.page != Page::ImageSearch);
    const bool current_photo = state->settings.page == ui.page && (!ui.search_request_generation || state->search_generation == ui.search_request_generation);
    if (ui.page == Page::ImageSearch) {
        ui.image_search.setState(state->busy || ui.pending_command, state->error || state->fatal,
            current_photo ? widen(state->update.message) : uiText(L"正在读取图片并检测人脸…"), current_photo ? state->search_file.filename().wstring() : L"");
        if (current_photo) ui.image_search.setContent(state->search_photo, state->image_search);
        else if (ui.search_request_generation || !ui.pending_command) ui.image_search.setContent(nullptr, nullptr);
    }
    EnableWindow(child(window, Cancel), state->flow_active || state->busy || ui.pending_command || state->pending_enrollment || state->pending_reference
        || (ui.page == Page::Search && state->camera_open && !state->paused));
    setText(window, Apply, ui.dirty ? uiText(L"应用修改 *") : uiText(L"应用参数"));
    for (auto* returning : {&ui.return_after_save, &ui.return_after_reference}) {
        if (*returning && state->completed_command >= *returning) {
            const bool leave = !state->error && !state->fatal &&
                (returning == &ui.return_after_save ? ui.page == Page::Enrollment && !state->pending_enrollment : ui.page == Page::Reference && !state->pending_reference);
            *returning = 0;
            if (leave && current_view) PostMessageW(window, kReturnAfterSave,
                static_cast<WPARAM>(ui.page), static_cast<LPARAM>(state->view_generation));
        }
    }
    if (ui.close_settings_after && state->completed_command >= ui.close_settings_after) {
        ui.close_settings_after = 0;
        if (!state->error && ui.page == Page::Search && ui.parameters_open) {
            ui.parameters_open = false;
            layout(ui);
            if (GetActiveWindow() == window) SetFocus(child(window, Parameters));
        }
    }
    setText(window, Parameters, ui.parameters_open ? uiText(L"收起参数") : ui.dirty ? uiText(L"参数设置 *") : uiText(L"参数设置"));
    if (current_view && !ui.recognition_return_pending && isFaceFlowPage(ui.page) && !state->busy && !state->flow_active &&
        state->recognition_result && state->flow_completion > ui.handled_flow_completion) {
        // Return after this control update. The handler must recheck the worker snapshot.
        ui.recognition_return_pending = PostMessageW(window, WM_COMMAND, MAKEWPARAM(ShowFlowResult, BN_CLICKED), 0) != 0;
    }
    setText(window,StartFlow,isCapturePage(ui.page)&&ui.capture_preview?uiText(L"重新采集"):primaryTitle(ui.page));
    if (ui.page != Page::Comparison && !isCapturePage(ui.page)) {
        setText(window,Primary,ui.page==Page::Search && state->paused ? uiText(L"恢复搜索") : primaryTitle(ui.page));
        EnableWindow(child(window,Primary),IsWindowEnabled(child(window,primaryAction(ui.page))));
    }
    if (ui.page == Page::Comparison) {
        const bool pending = ui.comparison_requests[0] > state->completed_command || ui.comparison_requests[1] > state->completed_command;
        const bool comparing = ui.comparison_run > state->completed_command;
        const bool score = current_view && !pending && !comparing && state->comparison_similarity.has_value();
        const bool error = current_view && state->error && !pending && !comparing;
        const auto& [a, b] = state->comparison_photos;
        const bool invalid_photo = current_view && (!a.error.empty() || !b.error.empty());
        const bool slot_a = current_view && a.ready;
        const bool slot_b = current_view && b.ready;
        std::wstring summary = uiText(comparing ? L"正在比对…" : pending ? L"正在准备照片…" : error ? L"比对未完成"
            : invalid_photo ? L"请更换无法处理的照片" : slot_a && slot_b ? L"两张照片已就绪" : slot_a ? L"请再选择图片 B"
            : slot_b ? L"请再选择图片 A" : L"选择两张照片");
        if (score) { std::wostringstream value; value<<uiText(L"相似度 ")<<std::fixed<<std::setprecision(2)<<*state->comparison_similarity*100<<L"%"; summary=value.str(); }
        setText(window,ComparisonSummary,summary);
        setText(window,ComparisonNote,error ? widen(state->update.message)
            : uiText(L"比较每张照片中最大的人脸。此模式不检测活体。"));
        setText(window,Primary,uiText(comparing?L"正在比对…":score?L"重新比对":L"开始比对"));
        EnableWindow(child(window,Primary),ready && slot_a && slot_b);
        const bool chosen_a = current_view && !a.filename.empty();
        const bool chosen_b = current_view && !b.filename.empty();
        setText(window,PickA,uiText(chosen_a?L"更换图片 A":L"选择图片 A"));
        setText(window,PickB,uiText(chosen_b?L"更换图片 B":L"选择图片 B"));
        EnableWindow(child(window,ComparisonClearA),!state->fatal&&(chosen_a || ui.comparison_requests[0]>state->completed_command));
        EnableWindow(child(window,ComparisonClearB),!state->fatal&&(chosen_b || ui.comparison_requests[1]>state->completed_command));
    }
    if (isCapturePage(ui.page)) {
        const bool saving = ui.return_after_reference || ui.return_after_save;
        setText(window,Primary,saving ? uiText(L"正在保存…") : preview ? uiText(L"确认保存") :
                ui.album_reference ? uiText(L"重新选图") : primaryTitle(ui.page));
        EnableWindow(child(window,Primary),preview ? can_save : current_view && ready && (ui.album_reference || state->camera_open));
    }
    if(ui.page==Page::Reference){
        setText(window,SearchGuide,preview && state->error ? widen(state->update.message) :
            uiText(L"核对预览与 Face ID。\r\n确认后保存到独立采集参考库。\r\n已有同名参考将更新。"));
    } else if (ui.page == Page::Enrollment) {
        setText(window, SearchGuide, preview && state->error ? widen(state->update.message) : state->pending_enrollment
            ? uiText(L"第 2 步 / 共 2 步\r\n核对预览与人员信息，再确认保存。\r\n保存时将覆盖相同 ID 的记录。")
            : uiText(L"第 1 步 / 共 2 步\r\n请正对摄像头，正在引导采集。\r\n采集后确认保存才会入库。"));
    }
    setText(window, Cancel, uiText(preview ? L"丢弃本次预览" : ui.page==Page::Enrollment ? L"取消采集" :
        ui.page==Page::ImageSearch ? L"取消搜索" : isFaceFlowPage(ui.page) ? L"取消检测" : L"取消流程"));

    updatePresentation(ui,*state,current_view);
    if (ui.page != Page::Gallery || !current_view) {
        galleryActions();
        if (usesCamera(ui.page)) invalidateCameraPreview(ui);
        else if (ui.page == Page::Recognition) InvalidateRect(ui.recognition_viewport, nullptr, FALSE);
        else InvalidateRect(window, nullptr, FALSE);
        return;
    }
    syncGalleryRows(ui, *state);
    // Selection-dependent actions use the final native list and matching worker snapshot.
    galleryActions();
    InvalidateRect(window, nullptr, FALSE);
}
ComparisonLayout comparisonGeometry(const Ui& ui) {
    const auto& area = ui.canvas;
    return ComparisonLayout({area.left,area.top,area.right,area.bottom},ui.theme.dpi);
}
int activeComparisonSlot(const Ui& ui, POINT point) {
    const int slot=comparisonGeometry(ui).slotAt(point.x,point.y);
    return slot>=0 && IsWindowEnabled(child(ui.app.window,slot==0?PickA:PickB)) ? slot : -1;
}
void paintComparison(const Ui& ui, HDC dc, const Snapshot& state, bool current) {
    const auto view = comparisonGeometry(ui);
    const auto native = [](UiRect r) { return RECT{r.left,r.top,r.right,r.bottom}; };
    const auto px = [&](int n) { return ui.theme.px(n); };
    constexpr UINT single = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    for (int slot=0;slot<2;++slot) {
        const auto& photo = state.comparison_photos[slot];
        // Pending UI commands can outpace the worker snapshot. Only render the image for the latest request.
        const bool pending = ui.comparison_requests[slot] > state.completed_command;
        const bool accepted = current && (!pending || photo.request == ui.comparison_requests[slot]);
        const bool preparing = accepted && photo.preparing;
        const bool show_photo = accepted && photo.preview;
        const bool failed = accepted && !photo.error.empty();
        const bool ready = accepted && photo.ready;
        const auto border = failed ? RGB(238,199,202) : ready ? home_colors::hover_line : colors::line;
        card(dc,native(view.cards[slot]),colors::surface,border,px(16));
        label(dc,uiText(slot?L"图片 B":L"图片 A"),native(view.titles[slot]),ui.theme.result,colors::ink,single);
        if (accepted && !photo.filename.empty()) {
            label(dc,photo.filename.c_str(),native(view.files[slot]),ui.theme.small,colors::muted,single);
        }
        const bool hover = ui.comparison_hover == slot && !state.fatal;
        const auto stage = native(view.slots[slot]);
        if (view.slots[slot].height() > 0) {
            card(dc,stage,show_photo ? colors::canvas : hover ? colors::selected : colors::background,
                hover ? home_colors::hover_line : colors::line,px(10));
            if (show_photo) {
                RECT image = stage;
                InflateRect(&image,-px(7),-px(7));
                drawBgra(dc,*photo.preview,image);
            } else {
                const int center = stage.left+(stage.right-stage.left)/2;
                const int middle = stage.top+(stage.bottom-stage.top)/2;
                auto prompt = stage;
                if (stage.bottom-stage.top >= px(105)) {
                    ui.theme.featureIcon(dc,{center-px(14),middle-px(34),center+px(14),middle-px(6)},3,colors::primary);
                    prompt.top = middle;
                    prompt.bottom = middle+px(28);
                }
                label(dc,uiText(pending || preparing ? L"正在准备照片…" : L"点击选择照片"),prompt,ui.theme.body,
                    hover ? colors::primary : colors::muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            }
        }
        const std::wstring status = failed ? widen(photo.error) : uiText(preparing && show_photo ? L"正在提取特征…"
            : pending || preparing ? L"正在准备照片…" : ready ? L"已就绪 · 对齐人脸" : L"");
        label(dc,status.c_str(),native(view.errors[slot]),ui.theme.small,failed?colors::error:ready?colors::primary:colors::muted,
            DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL|DT_END_ELLIPSIS);
    }
    const bool has_score = current && state.comparison_similarity && ui.comparison_run <= state.completed_command
        && ui.comparison_requests[0] <= state.completed_command && ui.comparison_requests[1] <= state.completed_command;
    card(dc,native(view.footer),colors::surface,has_score ? home_colors::hover_line : colors::line,px(16));
}
void paintRecognition(Ui& ui, HWND window, HDC supplied = nullptr) {
    BufferedPaint paint(window,supplied,ui.theme.paint_buffer);
    const auto dc = paint.dc;
    if (!dc) return;
    const auto client = paint.client;
    fill(dc,client,colors::background);
    const auto view = recognitionGeometry(ui);
    auto px = [&](int value) { return ui.theme.px(value); };
    POINT original_origin{};
    OffsetViewportOrgEx(dc,-px(view.viewport.left),-px(view.viewport.top),&original_origin);
    auto nativeRect = [&](UiRect area) { return RECT{px(area.left),px(area.top),px(area.right),px(area.bottom)}; };
    constexpr UINT wrapped = DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS;
    if (!ui.recognition_result.title.empty()) {
        const auto& result = view.result;
        card(dc,nativeRect(result),colors::surface,colors::line,px(16));
        const auto status = ui.recognition_outcome;
        const auto color = status == DemoFlowOutcome::Passed ? RGB(7,122,99) :
            status == DemoFlowOutcome::Canceled ? colors::muted : colors::error;
        const auto wash = status == DemoFlowOutcome::Passed ? RGB(230,244,239) :
            status == DemoFlowOutcome::Canceled ? colors::background : RGB(255,239,237);
        const auto& text = view.result_summary;
        const auto& display = ui.recognition_result;
        const auto title = widen(display.title);
        SIZE title_size{};
        const auto previous_font = SelectObject(dc,ui.theme.title);
        GetTextExtentPoint32W(dc,title.c_str(),static_cast<int>(title.size()),&title_size);
        SelectObject(dc,previous_font);
        const int title_right = std::min(text.right,text.left+MulDiv(title_size.cx,96,ui.theme.dpi)+18);
        card(dc, nativeRect({text.left-4,text.top,title_right,text.top+36}), wash, wash, px(8));
        label(dc,title.c_str(),nativeRect({text.left+6,text.top,title_right-6,text.top+36}),
            ui.theme.title,color,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        int row = text.top + 40;
        const int label_width = std::min(chineseUi()?116:198,(text.right-text.left)*3/5);
        auto field = [&](const wchar_t* name, const std::string& value) {
            if (value.empty()) return;
            label(dc,name,nativeRect({text.left,row,text.left+label_width-8,row+24}),ui.theme.body,colors::muted,
                DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            label(dc,widen(value).c_str(),nativeRect({text.left+label_width,row,text.right,row+24}),
                ui.theme.recognition,colors::ink,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            row += 30;
        };
        field(L"Face ID",display.reference_id);
        if (!display.reason.empty()) {
            label(dc,widen(display.reason).c_str(),nativeRect({text.left,row+4,text.right,row+62}),
                ui.theme.recognition,color,wrapped);
            row += 64;
        }
        field(uiText(L"相似度"),display.similarity);
        field(uiText(L"静默活体分数"),display.liveness);
        if (ui.recognition_result_frame && view.result_frame.width() > 0)
            drawBgra(dc, *ui.recognition_result_frame, nativeRect(view.result_frame));
    }
    for (const bool verification : {true,false}) {
        const auto& a = verification ? view.verification : view.liveness;
        card(dc,nativeRect(a.bounds),colors::surface,colors::line,px(16));
        auto heading=a.title;
        ui.theme.featureIcon(dc,nativeRect({heading.left,heading.top+3,heading.left+26,heading.top+29}),
            verification?0:1,colors::primary);
        heading.left+=36;
        label(dc,verification ? uiText(L"人脸验证") : uiText(L"活体检测"),nativeRect(heading),ui.theme.result,colors::ink);
        if (!verification) {
            auto passive = a.passive;
            const int description_top = passive.top + 28;
            label(dc,uiText(L"静默活体"),nativeRect({passive.left,passive.top,passive.right,description_top}),
                ui.theme.recognition,colors::ink);
            passive.top = description_top;
            label(dc,uiText(L"始终开启，无需指定动作即可检测是否为真人。"),nativeRect(passive),ui.theme.body,colors::muted,wrapped);
        }
        label(dc,uiText(L"将识别检测过程录制无声音视频"),nativeRect(a.video_hint),ui.theme.body,colors::muted,wrapped);
        if (a.hint.height()) {
            const bool missing = checked(ui.app.window,actionToggle(verification));
            const wchar_t* hint = missing ? uiText(L"请至少选择一个动作。")
                : verification && !checked(ui.app.window,RecognitionSilent) ? uiText(L"仅比对身份，未开启活体。") : uiText(L"正对镜头，无需做动作。");
            auto hint_area = nativeRect(a.hint);
            const auto hint_fill = missing ? RGB(255,238,237) : colors::selected;
            card(dc,hint_area,hint_fill,hint_fill,px(10));
            InflateRect(&hint_area,-px(12),-px(3));
            label(dc,hint,hint_area,ui.theme.recognition,missing ? colors::error : colors::muted,
                DT_LEFT | DT_VCENTER | DT_WORDBREAK | DT_END_ELLIPSIS);
        }
        if (verification) {
            const wchar_t* help = ui.rendered_reference_ids->empty() ? uiText(L"暂无已录入的人脸。") : uiText(L"点击头像开始验证 · 右键或 Delete 删除（左右拖动列表）");
            label(dc,ui.parameter_notice.empty() ? help : ui.parameter_notice.c_str(),nativeRect(a.reference_help),
                ui.theme.recognition,ui.parameter_notice.empty() ? colors::muted : colors::error,wrapped);
        }
    }
    SetViewportOrgEx(dc,original_origin.x,original_origin.y,nullptr);
}
void paintPreviewLabel(HDC dc, const Theme& theme, const RECT& frame, int left, int top,
                       const std::wstring& text, SIZE* cached=nullptr) {
    if (text.empty() || IsRectEmpty(&frame)) return;
    SIZE extent=cached ? *cached : SIZE{};
    if(!extent.cy) {
        const auto old_font=SelectObject(dc,theme.small_bold);
        GetTextExtentPoint32W(dc,text.data(),static_cast<int>(text.size()),&extent);
        SelectObject(dc,old_font);
        if(cached)*cached=extent;
    }
    const int width=std::min<LONG>(frame.right-frame.left,extent.cx+theme.px(12));
    const int height=std::min<LONG>(frame.bottom-frame.top,extent.cy+theme.px(4));
    const int x=std::clamp<LONG>(left,frame.left,frame.right-width);
    const int y=std::clamp<LONG>(top-height-theme.px(2),frame.top,frame.bottom-height);
    RECT tag{x,y,x+width,y+height};
    fill(dc,tag,colors::canvas);
    tag.left+=theme.px(6);tag.right-=theme.px(6);
    label(dc,text.c_str(),tag,theme.small_bold,colors::text_on_dark,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
}
void paint(Ui& ui, HDC supplied = nullptr) {
    BufferedPaint paint(ui.app.window,supplied,ui.theme.paint_buffer);
    const auto dc = paint.dc;
    if (!dc) return;
    const auto client = paint.client;
    auto px = [&](int value) { return ui.theme.px(value); };
    auto rect = [&](int x, int y, int w, int h) { return RECT{px(x+ui.content_offset), px(y), px(x+w+ui.content_offset), px(y+h)}; };
    const bool is_home = ui.page == Page::Home;
    const bool guided = isFaceFlowPage(ui.page);
    fill(dc, client, is_home ? home_colors::background : colors::background);
    if (is_home) {
        const auto home=homeGeometry(ui);
        const auto icon=reinterpret_cast<HICON>(GetClassLongPtrW(ui.app.window,GCLP_HICON));
        DrawIconEx(dc,px(home.header.left),px(home.header.top+3),icon,px(32),px(32),0,nullptr,DI_NORMAL);
        const int title_left=home.header.left+48;
        label(dc,L"HelloFace SDK",rect(title_left,home.header.top,std::max(1,home.about.left-20-title_left),38),
            ui.theme.title,home_colors::text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        label(dc,uiText(L"选择一个功能，开始体验"),rect(home.header.left+48,home.header.top+42,home.header.width()-48,26),
            ui.theme.body,home_colors::secondary,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        return;
    }
    const int title_left=ui.header_left+60;
    const bool live_view=showsLivePreview(ui);
    const int title_right=ui.guide_subtitle_left?ui.guide_subtitle_left-12:ui.header_right;
    label(dc,pageTitle(ui.page),rect(title_left,ui.guide_subtitle_left?5:live_view?2:18,std::max(1,title_right-title_left),38),
        ui.theme.title,colors::ink,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    {
        const wchar_t* subtitle = uiText(page_info[static_cast<int>(ui.page)].description);
        if(ui.page==Page::Search)subtitle=uiText(L"实时搜索本机人脸库");
        if (ui.page == Page::CameraSettings)
            subtitle = uiText(L"根据你的业务场景，配置合适的摄像头支持的分辨率。");
        const int subtitle_left=ui.guide_subtitle_left?ui.guide_subtitle_left:live_view?title_left:ui.header_left+8;
        label(dc, subtitle, rect(subtitle_left, ui.guide_subtitle_left?12:live_view?38:56, std::max(1,ui.header_right-subtitle_left), 26),
            ui.theme.small, colors::muted,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    if(ui.page==Page::Gallery&&ui.gallery_layout){
        const auto& view=*ui.gallery_layout;const auto state=ui.app.current();
        const bool current=state->settings.page==Page::Gallery&&state->view_generation==ui.app.generation&&!ui.pending_command;
        const auto native=[&](UiRect r){return rect(r.left,r.top,r.width(),r.height());};
        card(dc,native(view.card),colors::surface,colors::line,px(14));
        label(dc,uiText(ui.import_panel?L"批量导入":L"人员列表"),native(view.title),ui.theme.parameter_title,colors::ink);
        std::wstring count=current?std::to_wstring(state->gallery_rows->people.size())+L" / "+std::to_wstring(state->filtered):uiText(L"正在更新");
        if (ui.import_panel && state->import_progress) {
            const auto& progress = *state->import_progress;
            count = progress.phase == ImportPhase::Reading || progress.phase == ImportPhase::Validating
                ? uiText(L"准备中") : std::to_wstring(importPosition(progress) / 10) + L"%";
        }
        card(dc,native(view.count),colors::selected,colors::selected,px(12));
        label(dc,count.c_str(),native(view.count),ui.theme.small,colors::primary,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        if(view.hint.height())label(dc,uiText(ui.import_panel?L"可在当前页停止，已保存的记录会保留":L"选择人员后可编辑、删除或复制 ID"),native(view.hint),ui.theme.small,colors::muted);
        if(!ui.import_panel&&(!current||state->gallery_rows->people.empty())){
            const auto& space=view.list;const bool large=space.height()>=180;
            const int center=(space.left+space.right)/2,top=space.top+std::max(0,(space.height()-(large?150:48))/2);
            if(large)ui.theme.featureIcon(dc,native({center-24,top,center+24,top+48}),2,colors::primary);
            const int text_top=top+(large?62:0);
            const wchar_t* heading=!current||state->busy?uiText(L"正在加载人员…"):state->error?uiText(L"加载失败，可从菜单重试"):
                !text(ui.app.window,QueryId).empty()?uiText(L"没有匹配人员"):uiText(L"当前没有人员");
            label(dc,heading,native({space.left+12,text_top,space.right-12,text_top+30}),large?ui.theme.result:ui.theme.body,
                state->error?colors::error:colors::ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
            if(large&&!state->busy&&current&&!state->error){
                const auto help=uiText(text(ui.app.window,QueryId).empty()?L"可相机录入或导入人脸，所有数据保存在本机。":L"清空查询查看全部人员，或检查完整 Face ID。");
                label(dc,help,native({space.left+20,text_top+38,space.right-20,text_top+88}),ui.theme.body,colors::muted,DT_CENTER|DT_WORDBREAK|DT_END_ELLIPSIS);
            }
        }
        return;
    }
    if (IsWindowVisible(ui.pane)) {
        card(dc, ui.parameters, colors::surface, colors::line, px(14));
        label(dc, ui.page==Page::Reference?uiText(L"确认采集基准"):ui.page==Page::Enrollment?uiText(L"核对并确认录入"):ui.page==Page::Search?uiText(L"搜索设置"):uiText(L"参数与操作"), rect(ui.main_left + 18, ui.card_top + 8, ui.parameter_width - 36, 30), ui.theme.parameter_title, colors::ink);
    }
    if (menuPage(ui.page)||ui.parameters_only) {
        return;
    }
    const auto state = ui.page==Page::Search && ui.search_snapshot ? ui.search_snapshot : ui.app.current();
    const bool current_view = ui.isCurrent(*state);
    if (ui.page == Page::Comparison) {
        paintComparison(ui,dc,*state,current_view);
        return;
    }
    const auto drawBadge = [&](RECT bounds, const wchar_t* text, bool issue) {
        const bool active = current_view && state->camera_open && !state->paused && !state->busy && !ui.pending_command;
        const auto tint = issue ? RGB(255,239,237) : active ? colors::selected : colors::background;
        card(dc,bounds,tint,tint,px(12));
        label(dc,text,bounds,ui.theme.small,issue ? colors::error : active ? colors::primary : colors::muted,
              DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    };
    if(ui.page==Page::Search&&ui.search_layout){
        const auto& view=*ui.search_layout;
        const auto native=[&](UiRect r){return rect(r.left,r.top,r.width(),r.height());};
        const auto results=native(view.results);
        const bool show_results=RectVisible(dc,&results);
        if(show_results) {
            card(dc,results,colors::surface,colors::line,px(14));
            label(dc,uiText(L"搜索结果"),native(view.title),ui.theme.parameter_title,colors::ink);
        }
        const bool issue=current_view&&!state->busy&&!ui.pending_command&&(state->error||state->fatal);
        const wchar_t* status=!current_view||state->busy||ui.pending_command?uiText(L"正在更新"):
            issue?uiText(L"需要处理"):
            !state->camera_open?uiText(L"相机未连接"):state->paused?uiText(L"已暂停"):
            !state->search_population?uiText(L"搜索范围为空"):
            !ui.search_overlay_fresh?uiText(L"等待新画面"):uiText(L"搜索中");
        if (show_results && view.badge.width()) drawBadge(native(view.badge),status,issue);
        const auto notice=ui.dirty?uiText(L"修改尚未应用，请打开参数设置并应用。"):
            state->paused?uiText(L"预览继续，恢复搜索后重新识别。"):L"";
        if (*notice) label(dc,notice,native(view.notice),ui.theme.small,ui.dirty?colors::error:colors::muted,DT_LEFT|DT_VCENTER|DT_WORDBREAK|DT_END_ELLIPSIS);
    }
    if(ui.page==Page::Search&&ui.search_layout&&!ui.search_layout->preview.height()){
        return;
    }
    if(ui.flow_layout){
        const auto& view=*ui.flow_layout;
        const auto native=[&](UiRect r){return rect(r.left,r.top,r.width(),r.height());};
        const bool issue=current_view&&(state->error||state->fatal);
        std::wstring status;
        if (issue) status=uiText(L"需要处理");
        else if (!current_view || state->busy || ui.pending_command) status=uiText(L"正在更新");
        else if (!state->camera_open) status=uiText(L"相机未连接");
        else if (state->flow_active && state->update.action_deadline_ms) {
            const auto seconds=(std::max<int64_t>(0,state->update.action_deadline_ms-flowClockMs())+999)/1000;
            status=uiText(L"动作剩余 ")+std::to_wstring(seconds)+uiText(L" 秒");
        } else if (state->flow_active) status=uiText(L"流程进行中");
        if (!status.empty()) drawBadge(native(view.badge),status.c_str(),issue);
    }
    if(ui.flow_layout&&!ui.flow_layout->preview.height()){
        return;
    }
    RECT area = ui.canvas;
    if (!RectVisible(dc, &area)) return;
    const bool review_photo = current_view && ui.capture_preview && state->captured;
    const bool live_frame = live_view && current_view && state->preview;
    const bool light_stage = ui.page==Page::Gallery || review_photo || (live_frame && ui.page!=Page::Detection);
    card(dc, area, light_stage?colors::surface:colors::canvas, colors::line, px(14));
    if (ui.page == Page::Detection) {
        // Draw the latest in-memory photo beside the shutter while the live preview continues.
        if (current_view && state->detection_photo) {
            const int x=area.left+px(20), y=area.bottom-px(74);
            drawBgra(dc, *state->detection_photo, {x,y,x+px(56),y+px(56)});
        }
        area.bottom -= px(92);
    }
    if (review_photo) {
        const auto square = cameraViewfinder({area.left,area.top,area.right,area.bottom}, px(10), 1, 1);
        drawBgra(dc, state->captured->display, {square.left,square.top,square.right,square.bottom});
        return;
    }
    if (live_frame) {
        const auto viewfinder = liveCameraViewfinder({area.left,area.top,area.right,area.bottom},px(4),
            state->preview->width, state->preview->height);
        area = {viewfinder.left,viewfinder.top,viewfinder.right,viewfinder.bottom};
        card(dc,area,colors::canvas,colors::line,px(12));
    }
    if (ui.page == Page::Gallery) {
        RECT title = area; title.left += px(18); title.top += px(10); title.bottom = title.top + px(32);
        const bool current=state->settings.page==Page::Gallery&&state->view_generation==ui.app.generation;
        const auto caption = !current || state->busy ? uiText(L"正在加载人员…") : state->gallery_rows->people.empty()
            ? state->error ? uiText(L"加载失败，可从菜单重试") : state->total==0 ? uiText(L"人脸库为空，请先录入或导入人员") : uiText(L"未找到该 Face ID，清空查询可查看全库")
            : uiText(L"双击编辑资料 · 右键操作 · 滚动自动加载更多");
        label(dc, caption, title, ui.theme.body, colors::ink);
    }

    if (current_view && ui.page != Page::Gallery && ui.page != Page::ImageSearch) {
        InflateRect(&area, -px(2), -px(2));
        const auto saved = SaveDC(dc); IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
        SelectObject(dc, ui.theme.body); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, colors::text_on_dark);
        if (!state->preview) {
            const wchar_t* heading = uiText(L"准备开始");
            const wchar_t* hint;
            if (state->pending_reference) {
                hint = uiText(L"已导入 HF1 基准；此文件不包含预览图片。请填写 Face ID 并确认保存。");
            } else if (ui.album_reference) {
                hint = state->busy || ui.pending_command ? uiText(L"正在准备照片预览…") : uiText(L"请选择一张仅含一张人脸的照片");
            } else if (state->busy || ui.pending_command || state->camera_open) {
                hint = state->camera_open ? uiText(L"等待新画面") : uiText(L"处理中，请稍候…");
            } else if (ui.page == Page::Verification && !state->has_reference) {
                heading = uiText(L"人脸验证");
                hint = state->reference_ids->empty() ? uiText(L"请先采集一张人脸作为验证基准。") : uiText(L"选择已采集的人脸，开始验证。");
            } else if (current_view && live_view && state->camera_list && state->camera_list->devices.empty()) {
                heading = uiText(state->camera_list->error.empty() ? L"未检测到摄像头" : L"设备列表不可用");
                switch (ui.page) {
                    case Page::Detection: hint=uiText(L"可以选择图片检测，或连接摄像头后点击“刷新”。"); break;
                    case Page::Reference: case Page::Enrollment: hint=uiText(L"可以从相册添加人脸，或连接摄像头后点击“刷新”。"); break;
                    case Page::Search: hint=uiText(L"可以先管理人脸库，或连接摄像头后点击“刷新”。"); break;
                    default: hint=uiText(L"请检查摄像头连接，然后点击“刷新”重试。"); break;
                }
            } else if (state->error || state->fatal) {
                heading = uiText(L"需要处理");
                hint = uiText(L"请查看下方提示，处理后重试。");
            } else if (ui.page == Page::Search) {
                heading = uiText(state->search_population ? L"相机未连接" : L"人脸搜索");
                hint = !state->total ? uiText(L"人脸库为空，请先录入或导入人员") :
                    !state->search_population ? uiText(L"当前范围没有人员，请在参数设置中检查分组和标签。") : uiText(L"打开摄像头开始搜索。");
            } else if (ui.page == Page::Detection) hint = uiText(L"打开摄像头查看实时结果，或选择图片检测");
            else if (ui.page == Page::CameraSettings) hint = uiText(L"选择设备并打开以检查画面；分辨率、旋转和镜像修改后自动保存");
            else if (ui.page == Page::Enrollment) hint = uiText(L"相机采集或选择图片，核对预览后确认保存人员");
            else if (ui.page == Page::Reference) hint = uiText(L"打开摄像头自动采集，也可以从相册添加或导入 HF1。");
            else hint = uiText(L"打开摄像头后自动开始检测。");

            if (area.bottom-area.top<px(180)) {
                RECT line=area; InflateRect(&line,-px(16),-px(8));
                centeredCaption(dc,hint,line,ui.theme.body,colors::secondary_on_dark,DT_CENTER);
            } else {
                RECT title = area; title.left += px(24); title.right -= px(24);
                const int cx=(area.left+area.right)/2, cy=(area.top+area.bottom)/2;
                ui.theme.featureIcon(dc,{cx-px(22),cy-px(70),cx+px(22),cy-px(26)},homeIndex(ui.page),RGB(117,219,201));
                title.top = cy - px(12); title.bottom = title.top + px(34);
                label(dc,heading,title,ui.theme.title,colors::text_on_dark,DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                title.top += px(42); title.bottom = title.top + px(70);
                label(dc,hint,title,guided?ui.theme.recognition:ui.theme.body,colors::secondary_on_dark,DT_CENTER | DT_WORDBREAK);
            }
        } else {
            const bool show_guide = current_view && live_view && state->camera_open && (isCapturePage(ui.page) || guided);
            const auto fit = drawBgra(dc, *state->preview, area);
            const auto old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            const bool detection = ui.page == Page::Detection;
            const bool show_boxes = detection && checked(ui.app.window,DetectionBoxes);
            const bool show_search = ui.page != Page::Search || (current_view && ui.search_overlay_fresh &&
                !ui.app.cameraSuspended() && searchOverlayFresh(flowClockMs(),state->preview_at_ms,state->analysis_at_ms));
            for (size_t i = 0; show_search && (ui.page==Page::Search||ui.page==Page::Detection) && i < state->update.faces.size(); ++i) {
                const auto& face = state->update.faces[i];
                if (!std::isfinite(face.x) || !std::isfinite(face.y) || !std::isfinite(face.width) ||
                    !std::isfinite(face.height) || face.width <= 0 || face.height <= 0) continue;
                auto x = [&](float value) { return fit.x + static_cast<int>((state->settings.mirror ? state->preview->width - value : value) * fit.scale); };
                auto y = [&](float value) { return fit.y + static_cast<int>(value * fit.scale); };
                int left, right;
                if (detection) {
                    left = x(face.x - face.width * .1f);
                    right = x(face.x + face.width * 1.1f);
                    if (left > right) std::swap(left, right);
                } else {
                    const auto [start, end] = cameraSearchHorizontalBounds(face.x, face.width, state->preview->width,
                                                                           fit.width, fit.scale, state->settings.mirror);
                    if (start >= end) continue;
                    left = fit.x + start;
                    right = fit.x + end;
                }
                const auto* score = ui.page==Page::Search && ui.search_overlay.matches(state->analysis_at_ms) ? ui.search_overlay.sample(i) : nullptr;
                const bool passed = score && searchFaceAccepted(*score, score->faces[0]);
                const bool rejected = score && (score->end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED
                    || (score->faces[0].has_similarity && !score->faces[0].threshold_passed)
                    || score->end_reason == HIFACE_SEARCH_END_TIMEOUT || score->end_reason == HIFACE_SEARCH_END_MATCH_FOUND);
                const auto pen = detection ? ui.theme.detection_box : passed ? ui.theme.search_passed :
                    rejected ? ui.theme.search_rejected : ui.theme.search_pending;
                const auto previous_pen = SelectObject(dc, pen);
                const int top = y(face.y + (detection ? face.height * .05f / 9 : 0));
                if (!detection || show_boxes) Rectangle(dc,left,top,right,y(face.y + face.height * (detection ? 1.05f : 1.f)));
                if (show_boxes) {
                    HiFaceFaceV1 label_face{};
                    label_face.confidence = face.confidence;
                    if (i < state->update.details.size()) label_face = state->update.details[i].face;
                    paintPreviewLabel(dc,ui.theme,area,left,top,widen(detectionLabel(label_face)));
                }
                if (detection && state->settings.detailed && i < state->update.details.size()) {
                    const auto& detail = state->update.details[i];
                    const auto contours=detectionContours(detail.mesh);
                    for(int pass=0;pass<2;++pass){
                        const auto contour_pen=CreatePen(PS_SOLID,px(pass?1:3),pass?RGB(0,188,205):RGB(0,45,52));
                        const auto saved_pen=SelectObject(dc,contour_pen);
                        for(const auto& line:contours){MoveToEx(dc,x(line.start.x),y(line.start.y),nullptr);LineTo(dc,x(line.end.x),y(line.end.y));}
                        SelectObject(dc,saved_pen);DeleteObject(contour_pen);
                    }
                }
                if(ui.page==Page::Detection){
                    const auto dot_brush=SelectObject(dc,GetStockObject(DC_BRUSH));SetDCBrushColor(dc,RGB(156,39,176));
                    const auto dot_pen=CreatePen(PS_SOLID,1,RGB(156,39,176));const auto prior_pen=SelectObject(dc,dot_pen);
                    for(size_t point=0;point<HIFACE_MAX_LANDMARKS;++point){
                        if(!std::isfinite(face.landmarks[point*2])||!std::isfinite(face.landmarks[point*2+1]))continue;
                        const int cx=x(face.landmarks[point*2]),cy=y(face.landmarks[point*2+1]),r=px(2);
                        Ellipse(dc,cx-r,cy-r,cx+r+1,cy+r+1);
                    }
                    SelectObject(dc,prior_pen);SelectObject(dc,dot_brush);DeleteObject(dot_pen);
                }
                if (score && i<ui.search_labels.size()) {
                    auto& label=ui.search_labels[i];
                    paintPreviewLabel(dc,ui.theme,area,left,top,label.text,&label.extent);
                }
                SelectObject(dc, previous_pen);
            }
            SelectObject(dc, old_brush);
            if (show_guide) {
                auto message = state->flow_active && !state->update.message.empty() ? widen(state->update.message) :
                    std::wstring(uiText(L"请将人脸置于圆框内"));
                if (state->flow_active && state->update.capture_deadline_ms) {
                    const auto remaining = std::max<int64_t>(0, state->update.capture_deadline_ms - flowClockMs());
                    message = remaining ? uiText(L"请保持正脸稳定 · 剩余 ") + std::to_wstring((remaining + 999) / 1000) + uiText(L" 秒")
                                        : uiText(L"正在完成采集，请保持稳定…");
                }
                const UiRect frame{fit.x,fit.y,fit.x+fit.width,fit.y+fit.height};
                constexpr UINT caption_format=DT_CENTER|DT_EDITCONTROL;
                const auto measured=wrappedCaptionSize(dc,message.c_str(),CaptureGuideLayout::captionWidth(frame,ui.theme.dpi),
                    ui.theme.guide_prompt,caption_format);
                const CaptureGuideLayout guide(frame,ui.theme.dpi,measured.cy);
                const auto& opening = guide.opening;
                if (opening.width() > 0) {
                    shadeOutsideGuide(dc, area, opening);
                    const RECT hint{guide.prompt.left, guide.prompt.top, guide.prompt.right, guide.prompt.bottom};
                    centeredCaption(dc,message.c_str(),hint,ui.theme.guide_prompt,colors::text_on_dark,caption_format,measured);
                    const auto pen=CreatePen(PS_SOLID,px(3),guided ? RGB(67,219,176) : RGB(103,173,91));
                    const auto previous_pen=SelectObject(dc,pen);
                    const auto previous_brush=SelectObject(dc,GetStockObject(NULL_BRUSH));
                    Ellipse(dc, opening.left, opening.top, opening.right, opening.bottom);
                    SelectObject(dc,previous_pen);SelectObject(dc,previous_brush);DeleteObject(pen);
                    if (isCapturePage(ui.page) && state->flow_active && state->update.capture_deadline_ms) {
                        const double remaining = std::clamp(double(state->update.capture_deadline_ms - flowClockMs()) / kCaptureHoldMs, 0.0, 1.0);
                        const double angle = (1.0 - remaining) * 2.0 * 3.14159265358979323846 - 3.14159265358979323846 / 2.0;
                        const int cx = (opening.left + opening.right) / 2, cy = (opening.top + opening.bottom) / 2;
                        const auto progress_pen = CreatePen(PS_SOLID, px(4), RGB(67,219,176));
                        const auto saved_pen = SelectObject(dc, progress_pen);
                        const auto saved_direction = SetArcDirection(dc, AD_CLOCKWISE);
                        if (remaining <= 0.0) {
                            const auto saved_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
                            Ellipse(dc, opening.left, opening.top, opening.right, opening.bottom);
                            SelectObject(dc, saved_brush);
                        } else if (remaining < 1.0) Arc(dc, opening.left, opening.top, opening.right, opening.bottom,
                            cx, opening.top, cx + static_cast<int>(opening.width() / 2.0 * std::cos(angle)),
                            cy + static_cast<int>(opening.height() / 2.0 * std::sin(angle)));
                        SetArcDirection(dc, saved_direction);
                        SelectObject(dc, saved_pen); DeleteObject(progress_pen);
                    }
                }
            }
        }
        if (state->captured && ui.page != Page::Comparison && ui.page != Page::Detection && !isCapturePage(ui.page)) {
            RECT thumb{area.right - px(170), area.bottom - px(196), area.right - px(6), area.bottom - px(6)};
            FillRect(dc, &thumb, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))); drawBgra(dc, state->captured->display, thumb);
            paintPreviewLabel(dc,ui.theme,area,thumb.left,thumb.top,uiText(L"最近对齐抓拍"));
        }
        RestoreDC(dc, saved);
    }
}
LRESULT CALLBACK referenceTileProcedure(HWND tile, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR subclass, DWORD_PTR context) {
    auto& ui = *reinterpret_cast<Ui*>(context);
    const auto window = ui.app.window;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(tile,referenceTileProcedure,subclass);
    auto pointOnScreen = [&] {
        POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
        ClientToScreen(tile,&point);
        return point;
    };
    auto targetId = [&]() -> std::string {
        const int index = ui.recognition_offset + GetDlgCtrlID(tile) - RecognitionReferenceBase;
        return index >= 0 && index < int(ui.rendered_reference_ids->size()) ? (*ui.rendered_reference_ids)[index] : "";
    };
    if (message == WM_LBUTTONDOWN && ui.page == Page::Recognition && IsWindowEnabled(tile)) {
        const auto point = pointOnScreen();
        const auto id = targetId();
        if (id.empty()) return 0;
        SetFocus(tile);
        SetCapture(tile);
        ui.reference_press = Ui::ReferencePress{tile,id,ui.app.generation,{point.x,point.y,ui.recognition_offset}};
        SendMessageW(tile,BM_SETSTATE,TRUE,0);
        return 0;
    }
    if (!ui.reference_press || ui.reference_press->tile != tile)
        return DefSubclassProc(tile,message,wparam,lparam);
    if (message == WM_MOUSEMOVE || message == WM_LBUTTONUP) {
        auto& press = *ui.reference_press;
        const auto point = pointOnScreen();
        const auto offset = press.swipe.update(point.x,point.y,ui.theme.px(8),
            ui.theme.px(RecognitionCardLayout::tile_step));
        const bool moved = press.swipe.moved;
        const bool scroll = press.swipe.horizontal && ui.page == Page::Recognition && press.generation == ui.app.generation;
        if (moved) SendMessageW(tile,BM_SETSTATE,FALSE,0);
        if (scroll) {
            scrollRecognition(ui,ui.scroll,offset);
        }
        if (message == WM_LBUTTONUP) {
            const bool click = !moved && ui.reference_press && ui.reference_press->generation == ui.app.generation &&
                ui.page == Page::Recognition && WindowFromPoint(point) == tile &&
                IsWindowEnabled(tile) && targetId() == ui.reference_press->id;
            ui.reference_press.reset();
            SendMessageW(tile,BM_SETSTATE,FALSE,0);
            if (GetCapture() == tile) ReleaseCapture();
            if (click) SendMessageW(window,WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(tile),BN_CLICKED),reinterpret_cast<LPARAM>(tile));
        }
        return 0;
    }
    if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE || message == WM_NCDESTROY || (message == WM_ENABLE && !wparam)) {
        ui.reference_press.reset();
        if (message != WM_NCDESTROY) SendMessageW(tile,BM_SETSTATE,FALSE,0);
        if (message != WM_CAPTURECHANGED && GetCapture() == tile) ReleaseCapture();
    }
    return DefSubclassProc(tile,message,wparam,lparam);
}

LRESULT CALLBACK recognitionProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const auto parent = GetParent(window);
    auto* ui = reinterpret_cast<Ui*>(GetWindowLongPtrW(parent,GWLP_USERDATA));
    if (ui) {
        switch (message) {
            case WM_PAINT: paintRecognition(*ui,window); return 0;
            case WM_PRINTCLIENT: paintRecognition(*ui,window,reinterpret_cast<HDC>(wparam)); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_COMMAND: case WM_DRAWITEM: case WM_CTLCOLORBTN: case WM_CTLCOLORSTATIC:
            case WM_HSCROLL: case WM_CONTEXTMENU: case kRevealFocusedControl:
                return SendMessageW(parent,message,wparam,lparam);
        }
    }
    return DefWindowProcW(window,message,wparam,lparam);
}
LRESULT CALLBACK paneProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    const auto parent = GetParent(window); auto* ui = reinterpret_cast<Ui*>(GetWindowLongPtrW(parent, GWLP_USERDATA));
    if (!ui) return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_COMMAND || message == WM_DRAWITEM || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT || message == WM_CTLCOLORBTN)
        return SendMessageW(parent, message, wparam, lparam);
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) { PAINTSTRUCT paint{}; auto dc = BeginPaint(window, &paint); FillRect(dc, &paint.rcPaint, ui->theme.surface); EndPaint(window, &paint); return 0; }
    if (message == WM_PRINTCLIENT) { RECT client{};GetClientRect(window,&client);FillRect(reinterpret_cast<HDC>(wparam),&client,ui->theme.surface);return 0; }
    if (message == kRevealFocusedControl) {
        const auto control=reinterpret_cast<HWND>(lparam);
        RECT focused{}; GetWindowRect(control, &focused);
        if (ui->invalid_field && GetDlgCtrlID(control)==ui->invalid_field) {
            RECT hint{}; GetWindowRect(child(parent,ParameterErrorHint),&hint);
            if (hint.bottom-focused.top <= ui->theme.px(ui->view_height)) focused.bottom=hint.bottom;
        }
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&focused), 2);
        const int top = MulDiv(focused.top, 96, ui->theme.dpi), bottom = MulDiv(focused.bottom, 96, ui->theme.dpi);
        int next = ui->scroll;
        if (top < 0) next += top - 8;
        else if (bottom > ui->view_height) next += bottom - ui->view_height + 8;
        next = std::clamp(next, 0, std::max(0, ui->content_height - ui->view_height));
        if (next != ui->scroll) {
            ui->scroll = next;
            layout(*ui);
        }
        return 0;
    }
    if (message == WM_VSCROLL || message == WM_MOUSEWHEEL) {
        int next = ui->scroll;
        if (message == WM_MOUSEWHEEL)
            next -= ui->page_wheel.travel(GET_WHEEL_DELTA_WPARAM(wparam),wheelDistance(28,ui->view_height));
        else {
            SCROLLINFO info{}; info.cbSize = sizeof(info); info.fMask = SIF_TRACKPOS; GetScrollInfo(window, SB_VERT, &info);
            switch (LOWORD(wparam)) {
                case SB_LINEUP: next -= 28; break; case SB_LINEDOWN: next += 28; break;
                case SB_PAGEUP: next -= ui->view_height; break; case SB_PAGEDOWN: next += ui->view_height; break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: next = info.nTrackPos; break;
                case SB_TOP: next = 0; break; case SB_BOTTOM: next = ui->content_height; break;
            }
        }
        next = std::clamp(next, 0, std::max(0, ui->content_height - ui->view_height));
        if (next != ui->scroll) { ui->scroll = next; layout(*ui); }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
void create(Ui& ui) {
    const auto window = ui.app.window;
    ui.theme.setDpi(GetDpiForWindow(window));
    WNDCLASSW panel{}; panel.lpfnWndProc = paneProcedure; panel.hInstance = GetModuleHandleW(nullptr);
    panel.lpszClassName = L"HiFaceParameterPane"; panel.hCursor = LoadCursorW(nullptr, IDC_ARROW); RegisterClassW(&panel);
    ui.pane = CreateWindowExW(WS_EX_CONTROLPARENT, panel.lpszClassName, uiText(L"参数与操作"), WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
        0, 0, 10, 10, window, reinterpret_cast<HMENU>(ParameterPane), panel.hInstance, nullptr);
    if (!ui.pane) throw std::runtime_error("Cannot create parameter panel");
    WNDCLASSW viewport = panel;
    viewport.lpfnWndProc = recognitionProcedure;
    viewport.lpszClassName = L"HiFaceRecognitionViewport";
    RegisterClassW(&viewport);
    ui.recognition_viewport = CreateWindowExW(WS_EX_CONTROLPARENT, viewport.lpszClassName, uiText(L"人脸识别"),
        WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, window,
        reinterpret_cast<HMENU>(RecognitionViewport), viewport.hInstance, nullptr);
    if (!ui.recognition_viewport) throw std::runtime_error("Cannot create recognition viewport");
    ui.layout_controls.push_back(ui.pane);
    ui.layout_controls.push_back(ui.recognition_viewport);
    for (int i = 0; i < kFeatureCount; ++i) button(ui, HomeBase + i, uiText(home_info[i].title));
    for(const auto entry:{std::pair<int,const wchar_t*>{RecognitionSilent,uiText(L"启用静默活体")},
        {RecognitionVerifyActions,uiText(L"要求动作挑战")},{RecognitionLiveActions,uiText(L"要求动作挑战")},
        {RecognitionVerifyVideo,uiText(L"录制视频")},{RecognitionLiveVideo,uiText(L"录制视频")}}) {
        const auto toggle=control(ui,L"BUTTON",entry.second,entry.first,BS_AUTOCHECKBOX|WS_TABSTOP);
        ui.theme.toggle(toggle);
        checkBox(window,entry.first,entry.first != RecognitionVerifyVideo && entry.first != RecognitionLiveVideo);
    }
    const wchar_t* action_labels[]={uiText(L"眨眼"),uiText(L"张嘴"),uiText(L"摇头"),uiText(L"点头")};
    for(int mode=0;mode<2;++mode)for(int i=0;i<4;++i){
        const int id=firstRecognitionAction(mode==0)+i;
        control(ui,L"BUTTON",action_labels[i],id,BS_AUTOCHECKBOX|BS_PUSHLIKE|WS_TABSTOP);
        checkBox(window,id,i==0||i==3);
    }
    button(ui,RecognitionStart,uiText(L"开始活体检测"));
    button(ui,RecognitionAlbum,uiText(L"相册添加"));button(ui,RecognitionAdd,uiText(L"相机录入"));
    control(ui,L"SCROLLBAR",L"",RecognitionScroll,SBS_HORZ|WS_TABSTOP);
    control(ui,L"SCROLLBAR",L"",RecognitionPageScroll,SBS_VERT);
    for (int i = 0; i < 24; ++i) {
        const int id = RecognitionReferenceBase+i;
        button(ui,id,L"");
        SetWindowSubclass(child(window,id),referenceTileProcedure,1,reinterpret_cast<DWORD_PTR>(&ui));
    }
    button(ui, DetectionShutter, uiText(L"拍照"));
    button(ui, Back, uiText(L"返回")); button(ui, Parameters, uiText(L"参数设置"));
    const auto tooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
        CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,window,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(tooltip){
        TOOLINFOW info{};info.cbSize=sizeof(info);info.uFlags=TTF_IDISHWND|TTF_SUBCLASS;info.hwnd=window;
        info.uId=reinterpret_cast<UINT_PTR>(child(window,Back));info.lpszText=const_cast<wchar_t*>(L"Esc / Alt+←");
        SendMessageW(tooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&info));
    }
    button(ui, HomePrevious, uiText(L"上一屏")); button(ui, HomeNext, uiText(L"下一屏"));
    control(ui,L"EDIT",L"",QueryId,ES_AUTOHSCROLL|WS_TABSTOP);
    SendMessageW(child(window,QueryId),EM_SETLIMITTEXT,256,0);
    SendMessageW(child(window,QueryId),EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(uiText(L"输入完整 Face ID；留空显示全库")));
    button(ui,GalleryAdd,uiText(L"相机录入"));button(ui,GalleryCopy,uiText(L"复制 ID"));
    button(ui,LookupPerson,uiText(L"查询"));button(ui,ClearQuery,uiText(L"清空"));button(ui,GalleryMenu,uiText(L"导入 ▾"));
    button(ui,ResetSearch,uiText(L"恢复默认"));button(ui,CancelSettings,uiText(L"取消修改"));
    button(ui,SaveReference,uiText(L"确认保存采集基准"));SetParent(child(window,SaveReference),ui.pane);
    combo(ui,ReferenceChoice,{});send(window,ReferenceChoice,CB_SETCURSEL,-1,0);
    send(window,ReferenceChoice,CB_SETCUEBANNER,0,reinterpret_cast<LPARAM>(uiText(L"选择已采集的 Face ID")));
    button(ui, Primary, uiText(L"开始"));
    combo(ui, Device, {uiText(L"正在查找摄像头…")}); button(ui, RefreshDevices, uiText(L"刷新")); button(ui, Open, uiText(L"打开摄像头")); button(ui, Close, uiText(L"关闭摄像头")); button(ui, Logs, uiText(L"日志")); button(ui, Help, uiText(L"关于 SDK"));
    button(ui, HomeVersion, aboutTitle().c_str());
    const auto toast = control(ui, L"STATIC", L"", WebsiteToast, SS_CENTER | SS_CENTERIMAGE);
    ShowWindow(toast, SW_HIDE);
    combo(ui, Resolution, {});
    const std::array<const wchar_t*, camera_presets.size()> tier_names{uiText(L"低"), uiText(L"中"), uiText(L"高")};
    for (size_t i = 0; i < camera_presets.size(); ++i) {
        const auto [width, height] = camera_presets[i];
        const auto label = std::wstring(tier_names[i]) + L" · " + std::to_wstring(width) + L" × " + std::to_wstring(height);
        send(window, Resolution, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    send(window, Resolution, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(uiText(L"按功能默认")));
    combo(ui, Rotation, {uiText(L"旋转 0°"), uiText(L"旋转 90°"), uiText(L"旋转 180°"), uiText(L"旋转 270°")});
    control(ui, L"STATIC", L"", CameraZoomLabel, SS_CENTERIMAGE);
    control(ui, L"STATIC", chineseUi() ? uiText(L"默认摄像头") : L"Default camera", DefaultDeviceLabel, SS_CENTERIMAGE);
    combo(ui, DefaultDevice, {});
    control(ui, TRACKBAR_CLASSW, chineseUi() ? uiText(L"变焦倍率") : L"Zoom ratio", CameraZoom, TBS_NOTICKS | WS_TABSTOP);
    button(ui, CameraZoomReset, chineseUi() ? uiText(L"恢复默认倍率") : L"Reset zoom");
    send(window, CameraZoom, TBM_SETRANGEMIN, FALSE, demo_zoom::minimum);
    send(window, CameraZoom, TBM_SETRANGEMAX, FALSE, demo_zoom::maximum);
    send(window, CameraZoom, TBM_SETLINESIZE, 0, 1);
    send(window, CameraZoom, TBM_SETPAGESIZE, 0, 25);
    control(ui, L"BUTTON", uiText(L"镜像预览"), Mirror, BS_AUTOCHECKBOX | WS_TABSTOP); button(ui, Apply, uiText(L"应用参数"));
    field(ui, PersonId, uiText(L"人员 ID"), L"person-001"); field(ui, Group, uiText(L"分组"), L""); field(ui, Tag, uiText(L"标签"), L"");
    send(window,PersonId,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(uiText(L"请输入 Face ID（必填）")));
    send(window,Group,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(uiText(L"输入分组（可选）")));
    send(window,Tag,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(uiText(L"输入标签（可选）")));
    field(ui, RgbThreshold, uiText(L"RGB 活体检测阈值（0.80–0.99）"), defaultRgbThresholdText.c_str());
    field(ui, MaxFaces, uiText(L"最多人脸"), L"3"); field(ui, Threshold, uiText(L"相似度阈值"), L"0.80");
    field(ui, Interval, uiText(L"匹配后间隔（毫秒）"), defaultSearchIntervalText.c_str()); field(ui, Timeout, uiText(L"搜索超时 ms"), L"3000");
    SetParent(control(ui,L"STATIC",uiText(L"范围100-6000毫秒，默认100毫秒。"),IntervalHint,SS_LEFT),ui.pane);
    field(ui, CustomActions, uiText(L"动作序列"), L"2,1,0");
    send(window,CustomActions,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(uiText(L"示例：2,1（眨眼、点头）")));
    SetParent(control(ui,L"STATIC",L"",ParameterErrorHint,SS_LEFT),ui.pane);
    constexpr DWORD form_checkbox=BS_AUTOCHECKBOX|BS_MULTILINE|WS_TABSTOP;
    control(ui, L"BUTTON", uiText(L"显示关键轮廓"), Details, form_checkbox); checkBox(window, Details, true);
    const auto detection_boxes = control(ui,L"BUTTON",uiText(L"显示检测框、置信度与姿态"),DetectionBoxes,form_checkbox);
    SetParent(detection_boxes,ui.pane);
    checkBox(window, DetectionBoxes, true);
    control(ui, L"BUTTON", uiText(L"启用静默活体"), Silent, form_checkbox); checkBox(window, Silent, true);
    control(ui, L"BUTTON", uiText(L"允许多人（处理主目标）"), Multiple, form_checkbox); checkBox(window, Multiple, false);
    combo(ui, SearchMode, {uiText(L"1:N 单人搜索"), uiText(L"M:N 多人搜索（无活体）")});
    combo(ui, Actions, {uiText(L"不要求动作"), uiText(L"随机动作（验证2步／活体3步）"), uiText(L"眨眼"), uiText(L"点头"), uiText(L"摇头"), uiText(L"张嘴"), uiText(L"眨眼 → 点头"), uiText(L"自定义：0摇头 1点头 2眨眼 3张嘴")}); send(window, Actions, CB_SETCURSEL, 1, 0);
    button(ui, StartFlow, uiText(L"开始本轮")); button(ui, Enroll, uiText(L"人脸录入"));
    button(ui, SaveEnrollment, uiText(L"确认预览并保存人员")); button(ui, Cancel, uiText(L"取消流程 / 停止导入")); button(ui, Pause, uiText(L"暂停搜索 / 释放缓存"));
    control(ui,L"STATIC",L"",ImportHeading,SS_LEFT|SS_ENDELLIPSIS|SS_NOPREFIX);
    control(ui,L"STATIC",L"",ImportDetails,SS_LEFT|SS_NOPREFIX);
    control(ui,PROGRESS_CLASSW,uiText(L"导入进度"),ImportBar,PBS_SMOOTH);
    button(ui,ImportAction,uiText(L"停止导入"));
    button(ui, PickA, uiText(L"选择图片 A")); button(ui, PickB, uiText(L"选择图片 B"));
    button(ui,ComparisonClearA,uiText(L"清除 A")); button(ui,ComparisonClearB,uiText(L"清除 B"));
    control(ui,L"STATIC",L"",ComparisonSummary,SS_LEFT|SS_ENDELLIPSIS|SS_NOPREFIX);
    control(ui,L"STATIC",L"",ComparisonNote,SS_LEFT|SS_NOPREFIX);
    control(ui,L"STATIC",uiText(L"建议默认阈值为 0.8"),ComparisonThresholdHint,SS_LEFT);
    button(ui, ImageReference, uiText(L"相册添加")); button(ui, ImportReference, uiText(L"导入 HF1"));
    button(ui, ExportFeature, uiText(L"导出 1:1 基准 HF1")); button(ui, ExportPreview, uiText(L"导出最近对齐抓拍 PNG")); button(ui, ImageEnroll, uiText(L"从图片采集"));
    button(ui, RefreshGallery, uiText(L"按分组 / 标签筛选并刷新")); button(ui, NextPage, uiText(L"下一页（100 条）")); button(ui, DeletePerson, uiText(L"删除该人员 ID")); button(ui, UpdatePerson, uiText(L"保存人员分组 / 标签"));
    button(ui, PickSearchImage, uiText(L"选择图片并搜索")); button(ui, SearchImageAgain, uiText(L"重新搜索当前图片")); button(ui, GoGallery, uiText(L"打开人脸库"));
    control(ui, L"STATIC", uiText(L"最多 10 张脸 · 阈值 0.80"), SearchGuide);
    // Separate applied settings from scrollable results; copying keeps both in full.
    //
    // 参数摘要与可滚动的多行结果分开；复制保留完整状态及结果。
    control(ui,L"EDIT",L"",SearchCaption,ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|ES_NOHIDESEL|WS_VSCROLL|WS_TABSTOP);
    control(ui,L"EDIT",L"",SearchResults,ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|ES_NOHIDESEL|WS_VSCROLL|WS_TABSTOP);
    button(ui,CopySearch,uiText(L"复制"));
    const auto list = control(ui, WC_LISTVIEWW, L"", People,
        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_TABSTOP);
    galleryRowMetrics(ui,52);
    ListView_SetBkColor(list,colors::surface);ListView_SetTextBkColor(list,CLR_NONE);ListView_SetTextColor(list,colors::ink);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    const wchar_t* columns[] = {uiText(L"人员 ID"), uiText(L"分组"), uiText(L"标签"), uiText(L"更新时间")};
    for (int i = 0; i < 4; ++i) { LVCOLUMNW column{}; column.mask = LVCF_TEXT | LVCF_WIDTH; column.cx = ui.theme.px(160); column.pszText = const_cast<wchar_t*>(columns[i]); ListView_InsertColumn(list, i, &column); }
    control(ui, L"STATIC", uiText(L"正在打开人脸库..."), Status, SS_ENDELLIPSIS); control(ui, L"STATIC", L"", Metrics, SS_ENDELLIPSIS);
    for (int id = PersonId; id <= SaveEnrollment; ++id) {
        if (id == Cancel || id == Enroll || id == GoGallery || id == SearchImageAgain || id==UpdatePerson || id==DeletePerson) continue;
        if (const auto field = child(window, id)) SetParent(field, ui.pane);
        if (const auto label = child(window, id + kLabelOffset)) SetParent(label, ui.pane);
    }
    HWND after = HWND_TOP;
    for (const int id : {Back, HomePrevious, HomeNext}) {
        const auto field = child(window, id);
        SetWindowPos(field, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); after = field;
    }
    for (int i = 0; i < kFeatureCount; ++i) {
        const auto field = child(window, HomeBase+i);
        SetWindowPos(field, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); after = field;
    }
    auto tabStop = [&](int id) {
        const auto field = child(window,id);
        SetWindowPos(field,after,0,0,0,0,SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        after = field;
    };
    tabStop(RecognitionViewport);
    after = HWND_TOP;
    for (int id = RecognitionSilent; id <= RecognitionVerifyNod; ++id) tabStop(id);
    tabStop(RecognitionVerifyVideo);
    for (int i = 0; i < 24; ++i) tabStop(RecognitionReferenceBase+i);
    tabStop(RecognitionScroll);
    tabStop(RecognitionAlbum);
    tabStop(RecognitionAdd);
    for (int id = RecognitionLiveActions; id <= RecognitionLiveNod; ++id) tabStop(id);
    tabStop(RecognitionLiveVideo);
    tabStop(RecognitionStart);
    after = ui.recognition_viewport;
    const int tab_order[] = {Enroll, GoGallery, ReferenceChoice, QueryId, LookupPerson, ClearQuery, GalleryMenu, People, GalleryAdd, UpdatePerson, DeletePerson, GalleryCopy,
        Parameters, Device, RefreshDevices, Open, Close, Resolution, Rotation, Mirror,
        DefaultDevice, CameraZoom, CameraZoomReset,
        Apply, ParameterPane, Primary, SearchImageAgain, Cancel, SearchResults, Help, Logs, HomeVersion};
    for (const int id : tab_order) tabStop(id);
    const auto preferences = loadCameraPreferences(demoDataDirectory() / HIFACE_DEMO_TEXT(L"camera-settings.txt"));
    ui.default_camera_link = preferences.default_camera_link;
    send(window, CameraZoom, TBM_SETPOS, TRUE, preferences.zoom_percent);
    showCameraZoom(window, preferences.zoom_percent);
    send(window, Resolution, CB_SETCURSEL,
        preferences.resolution_overridden ? cameraPresetIndex(preferences.width, preferences.height) : default_camera_resolution, 0);
    send(window, Rotation, CB_SETCURSEL, preferences.rotation / 90, 0); checkBox(window, Mirror, preferences.mirror);
    ui.image_search.create(window, ui.theme);
    ui.drafts[static_cast<size_t>(Page::Enrollment)].id.clear();
    ui.drafts[static_cast<size_t>(Page::Reference)].id.clear();
    ui.drafts[static_cast<size_t>(Page::Detection)].max_faces=L"10";
    ui.creating = false; layout(ui);
    ui.app.start();
}
// Validate the selected card's controls and snapshot them into the corresponding camera page draft.
//
// 校验并固定所选活体/验证控件草稿，此处不启动 SDK 请求。
bool configureFlowDraft(Ui& ui, bool verification) {
    const auto window = ui.app.window;
    std::wstring selected_actions;
    // The order matches the four contiguous checkbox IDs on each card.
    static constexpr int order[] = {
        HIFACE_ACTION_BLINK, HIFACE_ACTION_MOUTH_OPEN, HIFACE_ACTION_SHAKE_HEAD, HIFACE_ACTION_NOD_HEAD
    };
    const bool actions_enabled = checked(window, actionToggle(verification));
    if (actions_enabled) {
        const int first_action = firstRecognitionAction(verification);
        for (int index = 0; index < static_cast<int>(std::size(order)); ++index) {
            if (!checked(window, first_action + index)) continue;
            if (!selected_actions.empty()) selected_actions += L",";
            selected_actions += std::to_wstring(order[index]);
        }
    }
    if (actions_enabled && selected_actions.empty()) {
        ui.parameter_notice = uiText(L"请至少勾选一个动作。");
        update(ui);
        SetFocus(child(window, firstRecognitionAction(verification)));
        InvalidateRect(window, nullptr, TRUE);
        return false;
    }
    const auto destination = verification ? Page::Verification : Page::Liveness;
    auto& draft = ui.drafts[static_cast<size_t>(destination)];
    draft.actions = std::move(selected_actions);
    draft.action_preset = actions_enabled ? kCustomActionPreset : kNoActionPreset;
    // Standalone liveness always includes the passive stage.
    draft.silent = verification ? checked(window, RecognitionSilent) : true;
    draft.multiple = false;
    ui.speech.stop();
    ui.recognition_result = {};
    ui.recognition_result_frame.reset();
    ui.parameter_notice.clear();
    return true;
}

void action(Ui& ui, int id, int notification);
// Return the camera outcome, display text and optional terminal image to the inline result card.
//
// 将活体/验证终态返回主页，并滚动显示行内结果卡片。
void showFaceFlowResult(Ui& ui, DemoFlowOutcome outcome, RecognitionResultText result,
    std::shared_ptr<const Image> frame = {}) {
    ui.recognition_result = std::move(result);
    ui.recognition_outcome = outcome;
    ui.recognition_result_frame = std::move(frame);
    action(ui,NavBase+static_cast<int>(Page::Recognition),BN_CLICKED);
    if (ui.page == Page::Recognition && !ui.app.cameraSuspended() &&
        (outcome == DemoFlowOutcome::Passed || outcome == DemoFlowOutcome::Rejected))
        ui.speech.speak(widen(ui.recognition_result.title));
    else ui.speech.stop();
}

// Route native events to navigation or worker commands. Successful queue admission
// invalidates the old page before its in-flight capture/search can publish again.
//
// 分派导航与工作线程命令；成功入队时使旧页失效，拒绝旧采集/搜索结果。
void action(Ui& ui, int id, int notification) try {
    const auto window = ui.app.window;
    if (ui.creating) return;
    if (id == DetectionShutter && notification == BN_CLICKED) { ui.app.requestPhoto(); return; }
    // Edit repaint/focus and combo dropdown notifications do not represent user commands.
    if (notification != BN_CLICKED && notification != CBN_SELCHANGE && notification != EN_CHANGE) return;
    if (notification == EN_CHANGE && id != QueryId && !(id >= PersonId && id <= MaxFaces) &&
        id != Threshold && id != RgbThreshold && id != Interval && id != Timeout && id != CustomActions) return;
    if (notification == EN_CHANGE && isCapturePage(ui.page) && (id == PersonId || id == Group || id == Tag)) {
        if (id == PersonId) update(ui);
        return;
    }
    std::string recognition_reference;
    if(ui.page==Page::Recognition){
        if (inRecognitionViewport(id) && notification != BN_CLICKED) return;
        if(id>=RecognitionVerifyVideo&&id<=RecognitionLiveNod){ui.parameter_notice.clear();layout(ui);revealFeatureFocus(ui);update(ui);return;}
        if (id == RecognitionAlbum) {
            if (ui.pending_command || ui.app.current()->busy) return;
            auto files = choose(window, false, kImages);
            if (!files.empty()) submit(ui, Action::SetImageReference, std::move(files));
            return;
        }
        if (id == RecognitionAdd) id = NavBase + static_cast<int>(Page::Reference);
        if(id>=RecognitionReferenceBase&&id<RecognitionReferenceBase+ui.recognition_visible){
            const int index=ui.recognition_offset+id-RecognitionReferenceBase;
            if(index<0||index>=int(ui.rendered_reference_ids->size())||!configureFlowDraft(ui,true))return;
            recognition_reference=(*ui.rendered_reference_ids)[index];id=NavBase+static_cast<int>(Page::Verification);
        } else if(id==RecognitionStart){if(!configureFlowDraft(ui,false))return;id=NavBase+static_cast<int>(Page::Liveness);}
    }
    if (id == HomePrevious || id == HomeNext) {
        scrollHome(ui, ui.home_scroll + (id == HomePrevious ? -1 : 1) * std::max(96, homeGeometry(ui).viewport.height() - 20)); return;
    }
    if (id == Parameters || (id == Back && ui.parameters_open)) {
        ui.parameters_open = !ui.parameters_open;
        layout(ui);
        update(ui);
        int target = Parameters;
        if (ui.parameters_open) {
            const int first = ui.page == Page::Search ? SearchMode : ui.page == Page::Detection ? MaxFaces
                : ui.page == Page::Verification ? Threshold : Actions;
            if (IsWindowEnabled(child(window,first))) target = first;
        }
        SetFocus(child(window,target));
        return;
    }
    if (id == Cancel && ui.album_reference) id = Back;
    if (id == Back) {
        if (ui.page == Page::Home) return;
        if ((ui.return_after_save || ui.return_after_reference) && ui.pending_command) return;
        if (ui.app.current()->importing && uiMessageBox(window, uiText(L"停止导入并返回上一级？已保存的批次会保留。"), uiText(L"停止导入并返回"), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        if (isFaceFlowPage(ui.page)) {
            const auto state=ui.app.current();
            if(state->error||state->fatal)showFaceFlowResult(ui,DemoFlowOutcome::Error,{uiText(u8"检测出错"),{},state->update.message,{},{}});
            else showFaceFlowResult(ui,DemoFlowOutcome::Canceled,{uiText(u8"检测已取消"), {}, {}, {}, {}});
            return;
        }
        id = NavBase + static_cast<int>(ui.history.parent(ui.page));
    }
    if (id == Cancel && isFaceFlowPage(ui.page)) {
        showFaceFlowResult(ui,DemoFlowOutcome::Canceled,{uiText(u8"检测已取消"), {}, {}, {}, {}});
        return;
    }
    if (ui.page == Page::Home && id >= HomeBase && id < HomeBase + kFeatureCount)
        id = NavBase + static_cast<int>(feature_pages[id - HomeBase]);
    if (id >= NavBase && id < NavBase + kPageCount) {
        if (ui.page == static_cast<Page>(id - NavBase)) return;
        auto& previous = ui.drafts[static_cast<size_t>(ui.page)];
        previous.max_faces = text(window, MaxFaces); previous.threshold = text(window, Threshold);
        previous.rgb_threshold = text(window, RgbThreshold);
        previous.actions = text(window, CustomActions); previous.action_preset = selection(window, Actions);
        previous.silent = checked(window, Silent); previous.multiple = checked(window, Multiple); previous.detailed = checked(window, Details);
        previous.interval = text(window, Interval); previous.timeout = text(window, Timeout); previous.search_mode = selection(window, SearchMode);
        previous.id = text(window, PersonId); previous.group = text(window, Group); previous.tag = text(window, Tag);
        const auto next_page = static_cast<Page>(id - NavBase), old_page = ui.page;
        if (old_page == Page::Home) {
            KillTimer(window,kWebsiteToastTimer);
            setVisible(child(window,WebsiteToast),false);
        }
        if (old_page == Page::Recognition && next_page == Page::Home) {
            checkBox(window, RecognitionVerifyVideo, false);
            checkBox(window, RecognitionLiveVideo, false);
            ui.recognition_result = {};
            ui.recognition_result_frame.reset();
        }
        if(next_page==Page::Verification)send(window,ReferenceChoice,CB_SETCURSEL,-1,0);
        if ((old_page == Page::ImageSearch && next_page != Page::Gallery) || (old_page == Page::Gallery && next_page != Page::ImageSearch))
            ui.image_search.setContent(nullptr, nullptr);
        ui.history.moved(old_page, next_page);
        KillTimer(window,kGalleryQueryTimer);
        KillTimer(window,kGalleryCopyTimer);setText(window,GalleryCopy,uiText(L"复制 ID"));
        KillTimer(window,kSearchCopyTimer);setText(window,CopySearch,uiText(L"复制"));ui.last_search_results.clear();
        if (old_page==Page::Recognition || next_page==Page::Recognition) {
            ui.recognition_photos.reset(); ui.visible_reference_ids.clear();
        }
        ui.recognition_return_pending=false;
        ui.album_reference = false;
        ui.home_focus = 0;
        if (next_page == Page::Home && GetActiveWindow() == window) {
            ui.home_focus = HomeBase + std::max(0,homeIndex(old_page));
            SetFocus(window);
        }
        ui.page_wheel = {}; ui.strip_wheel = {};
        ui.page = next_page; ui.scroll = 0; ui.dirty = false; ui.invalid_field = 0; ui.search_request_generation = 0; ui.parameters_open = false;
        ui.comparison_requests = {}; ui.comparison_run = 0; ui.comparison_hover = -1;
        if (ui.comparison_pressed>=0 && GetCapture()==window) ReleaseCapture();
        ui.capture_preview=false;ui.handled_flow_completion=ui.app.current()->flow_completion;ui.gallery_append_queued=false;ui.close_settings_after=0;
        if (old_page==Page::Gallery || next_page==Page::Gallery) {
            ui.rendering_list=true;
            ui.rendered_gallery=emptyGalleryRows(); ListView_DeleteAllItems(child(window,People));
            ui.rendering_list=false;
        }
        ui.return_after_save = ui.return_after_reference = 0;
        const auto& next = ui.drafts[static_cast<size_t>(ui.page)];
        ui.creating = true;
        setText(window, MaxFaces, next.max_faces); setText(window, Threshold, next.threshold); setText(window, RgbThreshold, next.rgb_threshold); setText(window, CustomActions, next.actions);
        send(window, Actions, CB_SETCURSEL, next.action_preset, 0); checkBox(window, Silent, next.silent); checkBox(window, Multiple, next.multiple);
        setText(window, Interval, next.interval); setText(window, Timeout, next.timeout); send(window, SearchMode, CB_SETCURSEL, next.search_mode, 0);
        checkBox(window, Details, next.detailed); setText(window, PersonId, next.id); setText(window, Group, next.group); setText(window, Tag, next.tag);
        ui.creating = false; ui.parameter_notice.clear();
        ui.temporary_camera_selected = false;
        if (usesCamera(next_page) && !ui.default_camera_link.empty())
            showDeviceChoices(ui, selectedCameraLink(ui), true);
        Settings settings;
        try { settings = readSettings(ui); }
        catch (const std::exception&) {
            // A saved invalid draft must not trap navigation or silently change the text.
            //
            // 已保存的无效草稿不能阻止导航，也不能静默修改输入文字。
            settings = ui.app.current()->settings; settings.page = ui.page; settings.parameters_valid = false; ui.dirty = true;
            ui.parameter_notice = uiText(L"已保留未应用的参数，请修正后再执行操作。");
        }
        if(old_page==Page::Recognition && next_page==Page::Verification)settings.reference_id=std::move(recognition_reference);
        settings.open_preview_on_entry = !ui.snapshot_all_pages;
        if (next_page == Page::Recognition && isFaceFlowPage(old_page) && !ui.recognition_result.title.empty()) {
            ui.scroll = 0;
        }
        if(!IsZoomed(window)&&responsivePage(old_page)&&!responsivePage(next_page)){
            RECT bounds{};GetWindowRect(window,&bounds);
            const auto size=fittedWindow(window,bounds.right-bounds.left,bounds.bottom-bounds.top);
            const auto work=workingArea(window);
            const int x=std::clamp(int(bounds.left),int(work.left),std::max(int(work.left),int(work.right)-size.width));
            const int y=std::clamp(int(bounds.top),int(work.top),std::max(int(work.top),int(work.bottom)-size.height));
            SetWindowPos(window,nullptr,x,y,size.width,size.height,SWP_NOZORDER|SWP_NOACTIVATE);
        }
        layout(ui);
        ui.pending_command = ui.app.current()->fatal ? 0 : ui.app.enqueue({Action::EnterPage, std::move(settings), {}, 0});
        update(ui);
        if (ui.page==Page::Recognition && ui.recognition_result.title.empty() && IsWindowEnabled(child(window,RecognitionSilent)))
            SetFocus(child(window,RecognitionSilent));
        else if (ui.page == Page::Comparison && IsWindowEnabled(child(window,PickA))) SetFocus(child(window,PickA));
        else if (ui.page!=Page::Home && !ui.capture_preview) SetFocus(child(window, Back));
        return;
    }
    if (id == Primary) { if (!IsWindowEnabled(child(window, Primary))) return;
        if (ui.page == Page::Comparison) {
            submit(ui,Action::Compare); update(ui); return;
        }
        const auto state=ui.app.current();
        id = ui.page==Page::Reference&&state->pending_reference?SaveReference:ui.album_reference?ImageReference:ui.page==Page::Enrollment&&state->pending_enrollment?SaveEnrollment
            : primaryAction(ui.page);
    }
    if (id==QueryId && notification==EN_CHANGE && ui.page==Page::Gallery) {
        KillTimer(window,kGalleryCopyTimer);setText(window,GalleryCopy,uiText(L"复制 ID"));
        ++ui.app.generation; // Hide old rows during the debounce; the query command is queued later.
        ListView_SetItemState(child(window,People),-1,0,LVIS_SELECTED);
        SetTimer(window,kGalleryQueryTimer,text(window,QueryId).empty()?1:300,nullptr);update(ui);return;
    }
    if ((notification == EN_CHANGE && id >= PersonId && id <= CustomActions)
        || (notification == CBN_SELCHANGE && (id == Resolution || id == Rotation || id == SearchMode || id == Actions))
        || (notification == BN_CLICKED && (id == Mirror || id == Details || id == Silent || id == Multiple))) {
        ui.dirty = true; ui.parameter_notice.clear(); setText(window, Apply, uiText(L"应用修改 *"));
        if (ui.invalid_field && (ui.invalid_field==id || (id==SearchMode && (ui.invalid_field==MaxFaces || ui.invalid_field==RgbThreshold)) ||
                (id==Actions && ui.invalid_field==CustomActions))) {
            ui.invalid_field=0;
            layout(ui);
        }
    }
    if(ui.page==Page::CameraSettings && ((notification==CBN_SELCHANGE&&(id==Resolution||id==Rotation))||(notification==BN_CLICKED&&id==Mirror))){
        submit(ui,id==Resolution&&ui.app.current()->camera_open?Action::OpenCamera:Action::Apply);update(ui);return;
    }
    if (ui.page == Page::CameraSettings && id == DefaultDevice && notification == CBN_SELCHANGE) {
        const auto choice = selection(window, DefaultDevice);
        if (choice < 0 || static_cast<size_t>(choice) > ui.camera_list->devices.size()) return;
        const auto file = demoDataDirectory() / HIFACE_DEMO_TEXT(L"camera-settings.txt");
        auto preferences = loadCameraPreferences(file);
        preferences.default_camera_link = choice == 0 ? std::string() : utf8(ui.camera_list->devices[choice - 1].symbolic_link);
        const auto active_link = selectedCameraLink(ui);
        try { saveCameraPreferences(file, preferences); }
        catch (...) { showDeviceChoices(ui, active_link, false); throw; }
        ui.default_camera_link = std::move(preferences.default_camera_link);
        ui.temporary_camera_selected = false;
        showDeviceChoices(ui, active_link, !ui.app.current()->camera_open);
        update(ui);
        return;
    }
    if (ui.page == Page::CameraSettings && id == CameraZoomReset && notification == BN_CLICKED) {
        send(window, CameraZoom, TBM_SETPOS, TRUE, demo_zoom::minimum);
        showCameraZoom(window, demo_zoom::minimum);
        submit(ui, Action::Apply);
        update(ui);
        return;
    }
    switch (id) {
        case DetectionBoxes: break; // A presentation preference takes effect without restarting detection.
        case Silent:
            if (ui.page == Page::Search && notification == BN_CLICKED) {
                if (ui.invalid_field == RgbThreshold) ui.invalid_field = 0;
                layout(ui);
                update(ui);
            }
            break;
        case SearchMode:
            if (notification == CBN_SELCHANGE) { checkBox(window, Silent, selection(window, SearchMode) == 0); layout(ui); update(ui); }
            break;
        case Device:
            if (notification == CBN_SELCHANGE) ui.temporary_camera_selected = true;
            if(notification==CBN_SELCHANGE && ui.app.current()->settings.parameters_valid && usesCamera(ui.page)&&(ui.page!=Page::CameraSettings||ui.app.current()->camera_open)&&(ui.page!=Page::Verification||ui.app.current()->has_reference)) {
                auto settings = ui.app.current()->settings; settings.page = ui.page;
                readCameraSettings(ui, settings);
                ui.pending_command=ui.app.enqueue({Action::OpenCamera,std::move(settings),{},0});
            }
            break;
        case ResetSearch:
            ui.invalid_field=0;
            send(window,SearchMode,CB_SETCURSEL,0,0);checkBox(window,Silent,true);
            setText(window,MaxFaces,L"3");setText(window,Threshold,L"0.80");setText(window,RgbThreshold,defaultRgbThresholdText);
            setText(window,Interval,defaultSearchIntervalText);setText(window,Timeout,L"3000");
            setText(window,Group,L"");setText(window,Tag,L"");ui.dirty=true;layout(ui);break;
        case CancelSettings: {
            const auto applied=ui.app.current();const auto& options=applied->settings.search;
            ui.invalid_field=0;
            send(window,SearchMode,CB_SETCURSEL,options.multi_face?1:0,0);checkBox(window,Silent,options.liveness);
            setText(window,MaxFaces,std::to_wstring(options.max_faces));
            setText(window,Threshold,searchThresholdText(options.threshold));
            setText(window,RgbThreshold,searchThresholdText(options.rgb_liveness_threshold));
            setText(window,Interval,std::to_wstring(options.interval_ms));setText(window,Timeout,std::to_wstring(options.timeout_ms));
            setText(window,Group,widen(options.group));setText(window,Tag,widen(options.tag));
            ui.parameters_open=false;ui.dirty=false;ui.parameter_notice.clear();layout(ui);SetFocus(child(window,Parameters));break;
        }
        case Actions: if (notification == CBN_SELCHANGE) {layout(ui);update(ui);} break;
        case RefreshDevices: ui.app.requestCameraRefresh(); return;
        case Open:
            submit(ui, Action::OpenCamera); break;
        case Close:
            ui.temporary_camera_selected = false;
            submit(ui, Action::CloseCamera); break;
        case Apply: submit(ui, Action::Apply); break;
        case Logs:
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", logDirectory().c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) throw std::runtime_error("Cannot open log directory");
            break;
        case Help: case HomeVersion: {
            const auto toast = child(window, WebsiteToast);
            const auto website = HIFACE_DEMO_TEXT(L"https://helloface.dev/");
            SHELLEXECUTEINFOW launch{};
            launch.cbSize = sizeof(launch);
            launch.fMask = SEE_MASK_FLAG_NO_UI;
            launch.hwnd = window;
            launch.lpVerb = L"open";
            launch.lpFile = website.c_str();
            launch.nShow = SW_SHOWNORMAL;
            if (ShellExecuteExW(&launch)) {
                KillTimer(window, kWebsiteToastTimer);
                ShowWindow(toast, SW_HIDE);
            } else {
                setText(window, WebsiteToast, std::wstring(chineseUi() ? uiText(L"更多：") : L"More: ") + website);
                SetWindowPos(toast, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                SetTimer(window, kWebsiteToastTimer, 3000, nullptr);
            }
            break;
        }
        case ReferenceChoice:
            if(notification==CBN_SELCHANGE&&ui.page==Page::Verification){submit(ui,Action::SelectReference);}break;
        case ShowFlowResult: {
            if (!ui.recognition_return_pending) break;
            ui.recognition_return_pending = false;
            const auto state=ui.app.current();
            if (!isFaceFlowPage(ui.page) || state->settings.page != ui.page ||
                state->view_generation != ui.app.generation || state->flow_active || state->busy) break;
            if (!state->error && (!state->recognition_result || state->flow_completion <= ui.handled_flow_completion)) break;
            // Only consume a completion once the current page can display it.
            ui.handled_flow_completion = state->flow_completion;
            const auto outcome = state->error || state->fatal ? DemoFlowOutcome::Error
                : state->flow_passed ? DemoFlowOutcome::Passed : DemoFlowOutcome::Rejected;
            if (outcome == DemoFlowOutcome::Error)
                showFaceFlowResult(ui, outcome, {uiText(u8"检测出错"), {}, state->update.message, {}, {}});
            else
                showFaceFlowResult(ui, outcome, *state->recognition_result, state->flow_frame);
            if (outcome == DemoFlowOutcome::Passed && state->settings.flow.recordVideo &&
                ui.page == Page::Recognition && !ui.app.cameraSuspended()) {
                showVideoActions(window, state->flow_video);
            }
            break;
        }
        case SaveReference: {
            const auto id=normalizeMetadata(utf8(text(window,PersonId)));EnrollmentDraft::validateMetadata(id,"","");
            if(ui.app.current()->pending_reference&&uiMessageBox(window,(uiText(L"确认保存 Face ID: ")+widen(id)+uiText(L"？已有同名参考将更新。")).c_str(),uiText(L"保存采集基准"),MB_YESNO|MB_ICONQUESTION)==IDYES){submit(ui,Action::SaveReference);ui.return_after_reference=ui.pending_command;}break;
        }
        case StartFlow: submit(ui,ui.app.current()->camera_open?Action::StartFlow:Action::OpenCamera); break;
        case GalleryAdd: case Enroll: action(ui, NavBase + static_cast<int>(Page::Enrollment), BN_CLICKED); break;
        case SaveEnrollment:
            EnrollmentDraft::validateMetadata(normalizeMetadata(utf8(text(window, PersonId))), normalizeMetadata(utf8(text(window, Group))), normalizeMetadata(utf8(text(window, Tag))));
            if (ui.app.current()->pending_enrollment && uiMessageBox(window,
                (uiText(L"确认将当前预览保存为人员 ID: ") + widen(normalizeMetadata(utf8(text(window, PersonId)))) + uiText(L"？")).c_str(),
                uiText(L"确认人脸录入"), MB_YESNO | MB_ICONQUESTION) == IDYES) { submit(ui, Action::SaveEnrollment); ui.return_after_save = ui.pending_command; }
            break;
        case Cancel: submit(ui, Action::Cancel); break;
        case Pause:
            if (ui.app.current()->paused && ui.dirty) { ui.parameter_notice = uiText(L"请先应用修改，再恢复搜索。"); break; }
            submit(ui, Action::Pause); break;
        case PickA: case PickB: {
            auto files = choose(window, false, kImages);
            if (ui.page == Page::Comparison && GetActiveWindow() == window)
                SetFocus(child(window, id));
            if (!files.empty()) submit(ui, id == PickA ? Action::LoadA : Action::LoadB, std::move(files));
            break;
        }
        case ComparisonClearA: case ComparisonClearB:
            if (ui.page != Page::Comparison || !IsWindowEnabled(child(window,id))) return;
            submit(ui,id==ComparisonClearA?Action::ClearComparisonA:Action::ClearComparisonB);
            SetFocus(child(window,id==ComparisonClearA?PickA:PickB)); break;
        case PickSearchImage: {
            auto files = choose(window, false, kImages);
            if (!files.empty()) submit(ui, Action::SearchPhoto, std::move(files));
            break;
        }
        case SearchImageAgain: submit(ui, Action::SearchPhotoAgain); break;
        case CopySearch: {
            if(ui.page!=Page::Search)break;
            update(ui); // Recheck freshness before copying an identity from a previous frame.
            if(!IsWindowEnabled(child(window,CopySearch)))break;
            copyWithFeedback(window, CopySearch, kSearchCopyTimer, ui.last_search_results);
            break;
        }
        case GoGallery: action(ui, NavBase + static_cast<int>(ui.page==Page::Verification?Page::Reference:Page::Gallery), BN_CLICKED); break;
        case ImageReference: {
            auto files = choose(window, false, kImages);
            if (!files.empty()) submit(ui, Action::SetImageReference, std::move(files));
            break;
        }
        case ImportReference: {
            auto files = choose(window, false, kFeature); if (!files.empty()) submit(ui, Action::ImportReference, std::move(files)); break;
        }
        case ExportFeature: {
            auto files = choose(window, true, kFeature, L"hf1"); if (!files.empty()) submit(ui, Action::ExportFeature, std::move(files)); break;
        }
        case ExportPreview: {
            auto files = choose(window, true, L"PNG image\0*.png\0", L"png"); if (!files.empty()) submit(ui, Action::ExportPreview, std::move(files)); break;
        }
        case ImageEnroll: submit(ui, Action::ImageEnroll); break;
        case GalleryMenu: {RECT bounds{};GetWindowRect(child(window,id),&bounds);galleryMenu(ui,{bounds.left,bounds.bottom});break;}
        case ClearQuery: setText(window,QueryId,L"");SetFocus(child(window,QueryId));[[fallthrough]];
        case LookupPerson: case RefreshGallery:
            KillTimer(window,kGalleryQueryTimer);submit(ui,Action::RefreshGallery);break;
        case NextPage:
            ui.gallery_append_queued=false;
            if(ui.page==Page::Gallery && !ui.pending_command && !ui.app.current()->busy && ui.app.current()->gallery_more
                && ui.app.current()->view_generation==ui.app.generation) submit(ui, Action::NextPage);
            break;
        case DeletePerson: {
            const auto person=selectedPerson(ui);if(!person)break;
            if (uiMessageBox(window, (uiText(L"确认删除 ID: ") + widen(person->id) + uiText(L"？此操作不能撤销。")).c_str(), uiText(L"删除人员"), MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES){
                setText(window,PersonId,widen(person->id));submit(ui, Action::DeletePerson);
            }break;
        }
        case UpdatePerson: {const auto person=selectedPerson(ui);if(person)editMetadata(ui,*person);break;}
        case GalleryCopy: {
            const auto person=selectedPerson(ui);if(!person)break;
            copyWithFeedback(window, GalleryCopy, kGalleryCopyTimer, widen(person->id));
            break;
        }

        case ImportAction: {
            const auto state = ui.app.current();
            if (state->importing) { if (ui.app.requestImportStop()) ui.stopping_import = state->import_command; }
            else {
                ui.dismissed_import = state->import_command;
                ui.import_panel = false;
                if (state->import_progress && state->import_progress->saved) {
                    setText(window, QueryId, widen(state->settings.query_id));
                    KillTimer(window, kGalleryQueryTimer);
                }
                layout(ui);
                SetFocus(child(window, state->gallery_rows->people.empty() ? GalleryAdd : People));
            }
            break;
        }
        case ImportImages: {
            auto files = choose(window, false, kImages, nullptr, uiText(L"导入本地人脸图"), true);
            if (!files.empty()) submit(ui, Action::ImportImages, std::move(files));
            break;
        }
        case ImportSynthetic: case ImportImageUrls: {
            const bool images = id == ImportImageUrls;
            const auto name = images ? L"images_200.json" : L"features_10000.json";
            auto file = executableDirectory() / L"data" / name;
            if (!std::filesystem::is_regular_file(file)) file = executableDirectory().parent_path() / L"data" / name;
            if (!std::filesystem::is_regular_file(file))
                throw std::runtime_error(uiText(u8"未找到随包演示数据，请完整解压 Demo"));
            std::wstring message = images ? uiText(L"导入网络人脸图") : uiText(L"导入人脸特征编码");
            if (images) message += uiText(L"\n\n将联网下载 HTTPS 图片，在本机提取特征；最多 200 张，每张不超过 20 MiB。");
            else message += uiText(L"\n\n将离线导入 1 万条内置人脸特征编码。");
            message += L"\n\n";
            message += uiText(L"相同 ID 将被覆盖。停止导入时已保存的数据会保留。");
            if (uiMessageBox(window, message.c_str(), uiText(L"批量导入"), MB_OKCANCEL | MB_ICONQUESTION) == IDOK)
                submit(ui, images ? Action::ImportImageUrls : Action::ImportJson, {file});
            break;
        }

    }
    update(ui);
} catch (const ParameterError& error) {
    ui.invalid_field=error.field;
    ui.parameters_open=true;
    ui.dirty=true;
    setText(ui.app.window,ParameterErrorHint,widen(error.what()));
    layout(ui);
    update(ui);
    const auto edit=child(ui.app.window,error.field);
    SetFocus(edit);
    SendMessageW(edit,EM_SETSEL,0,-1);
    revealFeatureFocus(ui);
}
bool shortcut(Ui& ui, const MSG& message) {
    if (message.hwnd != ui.app.window && !IsChild(ui.app.window,message.hwnd)) return false;
    const bool alt_back = message.message == WM_SYSKEYDOWN && message.wParam == VK_LEFT &&
        (message.lParam & (LPARAM(1) << 29)) && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0;
    if (!alt_back && (message.message != WM_KEYDOWN || GetKeyState(VK_MENU) < 0)) return false;
    SendMessageW(ui.app.window,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    if(!alt_back && ui.page==Page::Recognition){
        if(message.wParam==VK_PRIOR||message.wParam==VK_NEXT||message.wParam==VK_HOME||message.wParam==VK_END){
            const auto view=recognitionGeometry(ui);const int delta=std::max(96,view.viewport.height()-24);
            scrollRecognition(ui,message.wParam==VK_HOME?0:message.wParam==VK_END?view.content_height:
                ui.scroll+(message.wParam==VK_PRIOR?-delta:delta),ui.recognition_offset);
            return true;
        }
        const int focused=GetDlgCtrlID(GetFocus())-RecognitionReferenceBase;
        if(focused>=0&&focused<ui.recognition_visible&&message.wParam==VK_DELETE)
            return confirmReferenceDeletion(ui,ui.recognition_offset+focused);
        if(focused>=0&&focused<ui.recognition_visible&&(message.wParam==VK_LEFT||message.wParam==VK_RIGHT)&&!ui.rendered_reference_ids->empty()){
            const int index=std::clamp(ui.recognition_offset+focused+(message.wParam==VK_LEFT?-1:1),0,int(ui.rendered_reference_ids->size())-1);
            scrollRecognition(ui,ui.scroll,std::clamp(ui.recognition_offset,index-ui.recognition_visible+1,index));
            SetFocus(child(ui.app.window,RecognitionReferenceBase+index-ui.recognition_offset));return true;
        }
    }

    if(!alt_back && ui.page==Page::Home){
        const int focused=GetDlgCtrlID(GetFocus())-HomeBase;
        HomeMove move{};bool navigation=true;
        switch(message.wParam){
            case VK_LEFT:move=HomeMove::Left;break;case VK_RIGHT:move=HomeMove::Right;break;
            case VK_UP:move=HomeMove::Up;break;case VK_DOWN:move=HomeMove::Down;break;
            case VK_HOME:move=HomeMove::First;break;case VK_END:move=HomeMove::Last;break;
            case VK_PRIOR:move=HomeMove::PreviousPage;break;case VK_NEXT:move=HomeMove::NextPage;break;
            default:navigation=false;
        }
        const bool jump=message.wParam==VK_HOME||message.wParam==VK_END;
        if(navigation&&(jump||(focused>=0&&focused<kFeatureCount))){
            const auto view=homeGeometry(ui);const int next=view.focus(focused,move);
            const auto target=child(ui.app.window,HomeBase+next);
            if (IsWindowEnabled(target)) {
                scrollHome(ui,view.reveal(next,ui.home_scroll));
                SetFocus(target);
            }
            return true;
        }
    }
    int id = 0;
    if (message.wParam == VK_ESCAPE) {
        const auto focus = GetFocus();
        wchar_t type[32]{};
        GetClassNameW(focus,type,32);
        if (lstrcmpiW(type,L"ComboBox") == 0 && SendMessageW(focus,CB_GETDROPPEDSTATE,0,0))
            return false;
        id = Back;
    } else if (alt_back) id = Back;
    else if (ui.parameters_open && message.wParam==VK_RETURN && GetKeyState(VK_CONTROL)>=0 && GetKeyState(VK_SHIFT)>=0 &&
            message.hwnd==GetFocus() && GetParent(message.hwnd)==ui.pane) {
        wchar_t type[16]{};
        GetClassNameW(message.hwnd,type,16);
        if (lstrcmpiW(type,L"Edit")==0 && !(GetWindowLongPtrW(message.hwnd,GWL_STYLE)&(ES_READONLY|ES_MULTILINE)))
            id=Apply;
    }
    else if (ui.capture_preview && message.wParam == VK_RETURN &&
            (GetFocus() == child(ui.app.window,PersonId) || GetFocus() == child(ui.app.window,Group) || GetFocus() == child(ui.app.window,Tag)))
        id = Primary;
    else if(ui.page==Page::Gallery){
        if(message.wParam=='F'&&GetKeyState(VK_CONTROL)<0){SetFocus(child(ui.app.window,QueryId));send(ui.app.window,QueryId,EM_SETSEL,0,-1);return true;}
        if(message.wParam=='C'&&GetKeyState(VK_CONTROL)<0&&GetFocus()==child(ui.app.window,People))id=GalleryCopy;
        else if(message.wParam==VK_RETURN && GetFocus()==child(ui.app.window,QueryId))id=LookupPerson;
        else if(message.wParam==VK_F5)id=RefreshGallery;
        else if(GetFocus()==child(ui.app.window,People)&&message.wParam==VK_DELETE)id=DeletePerson;
        else if(GetFocus()==child(ui.app.window,People)&&message.wParam==VK_RETURN)id=UpdatePerson;
    }
    else if (ui.page == Page::ImageSearch) {
        if (message.wParam == 'O' && GetKeyState(VK_CONTROL) < 0) id = PickSearchImage;
        else if (message.wParam == VK_F5 && GetKeyState(VK_CONTROL) >= 0) id = SearchImageAgain;
    }
    else if (ui.page == Page::Comparison && GetKeyState(VK_CONTROL) < 0) {
        if (message.wParam == '1' || message.wParam == VK_NUMPAD1) id = PickA;
        else if (message.wParam == '2' || message.wParam == VK_NUMPAD2) id = PickB;
        else if (message.wParam == VK_RETURN) id = Primary;
    }
    if (!id && message.wParam == VK_RETURN && GetKeyState(VK_CONTROL) >= 0) {
        const auto focus = GetFocus();
        wchar_t type[32]{};
        GetClassNameW(focus,type,32);
        if (IsChild(ui.app.window,focus) && IsWindowVisible(focus) && lstrcmpiW(type,L"Button") == 0 &&
            (GetWindowLongPtrW(focus,GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW)
            id = GetDlgCtrlID(focus);
    }
    if (!id) return false;
    if (!(message.lParam & (LPARAM(1) << 30)) && IsWindowEnabled(child(ui.app.window, id))) {
        try { action(ui, id, BN_CLICKED); }
        catch (const std::exception& error) {
            writeLog(error.what()); uiMessageBox(ui.app.window, widen(demoErrorMessage(std::current_exception())).c_str(), L"HiFace", MB_OK | MB_ICONERROR);
        }
    }
    return true;
}

// Render optional local samples through the SDK before capturing the page.
//
// 截图前通过 SDK 处理可选的本地测试样片。
bool captureSampleReady(Ui& ui) {
    if (ui.snapshot_samples.empty()) return true;
    const auto state = ui.app.current();
    auto& step = ui.snapshot_sample_step;
    const auto finish = [&](bool success, const char* failure) {
        if (!success) {
            ui.snapshot_sample_failed = true;
            writeLog(failure);
        }
        return true;
    };
    switch (ui.page) {
        case Page::Detection:
            if (!step) submit(ui, Action::LoadA, {ui.snapshot_samples.front()});
            else return finish(state->preview && !state->update.faces.empty(), "No face was detected in the screenshot sample");
            break;
        case Page::ImageSearch:
            if (!step) submit(ui, Action::SearchPhoto, {ui.snapshot_samples.front()});
            else return finish(state->search_photo && state->image_search, "The screenshot sample could not be searched");
            break;
        case Page::Comparison:
            if (ui.snapshot_samples.size() < 2) return true;
            if (step == 0) submit(ui, Action::LoadA, {ui.snapshot_samples[0]});
            else if (step == 1) submit(ui, Action::LoadB, {ui.snapshot_samples[1]});
            else if (step == 2 && state->comparison_photos[0].ready && state->comparison_photos[1].ready)
                submit(ui, Action::Compare);
            else return finish(state->comparison_similarity.has_value(), "Screenshot samples could not be compared");
            break;
        default: return true;
    }
    ++step;
    return false;
}

// Use isolated test data for screenshot runs that include the face library.
void captureDemoPages(Ui& ui) {
    constexpr std::pair<Page, const wchar_t*> pages[] = {
        {Page::Home, L"01-home"}, {Page::Detection, L"02-face-detection"},
        {Page::Recognition, L"03-recognition-menu"}, {Page::Verification, L"04-verification"},
        {Page::Liveness, L"05-liveness"}, {Page::Reference, L"06-reference-capture"},
        {Page::Search, L"07-camera-face-search"}, {Page::ImageSearch, L"08-photo-face-search"},
        {Page::Comparison, L"09-photo-comparison"}, {Page::Gallery, L"10-face-library"},
        {Page::Enrollment, L"11-enrollment"}, {Page::CameraSettings, L"12-camera-settings"},
    };
    static_assert(std::size(pages) == kPageCount);
    const auto window = ui.app.window;
    const auto& [page, name] = pages[ui.snapshot_step];
    if (ui.page != page) {
        action(ui, NavBase + static_cast<int>(page), BN_CLICKED);
        return;
    }
    if (!captureSampleReady(ui)) return;
    const auto suffix = chineseUi() ? L"-zh-CN.png" : L"-en.png";
    saveWindowSnapshot(window, ui.snapshot_directory / (std::wstring(name) + suffix));
    ui.snapshot_sample_step = 0;
    if (++ui.snapshot_step == std::size(pages)) {
        KillTimer(window, kSnapshotTimer);
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
}

// Native UI event dispatcher for command submission, worker notifications, paint, and shutdown. Keep SDK
// calls on App's worker, consume coalesced snapshot notifications, and respect save-completion/import-exit
// guards before closing the window.
//
// 原生 UI 事件分派入口，处理命令提交、工作线程通知、绘制和退出；SDK 调用留在 App 工作线程，消费合并快照通知，并在关闭窗口前遵守保存完成和导入退出保护。
LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* ui = reinterpret_cast<Ui*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        ui = static_cast<Ui*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams); ui->app.window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ui));
    }
    if (!ui) return DefWindowProcW(window, message, wparam, lparam);
    try {
        switch (message) {
            case WM_CREATE:
                create(*ui);
                SendMessageW(window,WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
                if (!WTSRegisterSessionNotification(window, NOTIFY_FOR_THIS_SESSION)) writeLog("Session notifications unavailable");
                return 0;
            case WM_SETFOCUS:
                if (ui->focus_capture_id && ui->capture_preview) update(*ui);
                break;
            case WM_SIZE:
                ui->minimized = wparam == SIZE_MINIMIZED;
                ui->app.setCameraSuspended(ui->minimized || ui->session_locked || ui->system_sleeping);
                if (ui->minimized) {ui->speech.stop();ui->theme.paint_buffer.reset();}
                else {layout(*ui);if(responsivePage(ui->page)&&ui->pane&&ui->recognition_viewport)update(*ui);revealFeatureFocus(*ui);}
                return 0;
            case WM_DISPLAYCHANGE: case WM_EXITSIZEMOVE:
                ui->theme.paint_buffer.reset();
                break;
            case WM_WTSSESSION_CHANGE:
                if (wparam == WTS_SESSION_LOCK || wparam == WTS_SESSION_UNLOCK) {
                    ui->session_locked = wparam == WTS_SESSION_LOCK;
                    ui->app.setCameraSuspended(ui->minimized || ui->session_locked || ui->system_sleeping);
                    if (ui->session_locked) ui->speech.stop();
                }
                return 0;
            case WM_POWERBROADCAST:
                if (wparam == PBT_APMSUSPEND || wparam == PBT_APMRESUMEAUTOMATIC) {
                    ui->system_sleeping = wparam == PBT_APMSUSPEND;
                    ui->app.setCameraSuspended(ui->minimized || ui->session_locked || ui->system_sleeping);
                    if (ui->system_sleeping) ui->speech.stop();
                }
                return TRUE;
            case WM_GETMINMAXINFO: {
                // Keep Windows' native maximized size/position, including taskbars and resize borders.
                DefWindowProcW(window,message,wparam,lparam);
                const auto minimum=fittedWindow(window,1,1,responsivePage(ui->page));
                auto* info=reinterpret_cast<MINMAXINFO*>(lparam);info->ptMinTrackSize={minimum.width,minimum.height};
                return 0;
            }
            case WM_SYSCOMMAND: {
                const auto command=wparam&0xfff0;
                if(command==SC_MAXIMIZE||command==SC_RESTORE||command==SC_MINIMIZE){
                    struct Transition {bool& active;bool previous;~Transition(){active=previous;}} transition{ui->system_window_transition,ui->system_window_transition};
                    ui->system_window_transition=true;
                    return DefWindowProcW(window,message,wparam,lparam);
                }
                break;
            }
            case WM_SIZING: {
                auto* bounds=reinterpret_cast<RECT*>(lparam);const auto size=fittedWindow(window,bounds->right-bounds->left,bounds->bottom-bounds->top,responsivePage(ui->page));
                if(wparam==WMSZ_LEFT||wparam==WMSZ_TOPLEFT||wparam==WMSZ_BOTTOMLEFT)bounds->left=bounds->right-size.width;else bounds->right=bounds->left+size.width;
                if(wparam==WMSZ_TOP||wparam==WMSZ_TOPLEFT||wparam==WMSZ_TOPRIGHT)bounds->top=bounds->bottom-size.height;else bounds->bottom=bounds->top+size.height;return TRUE;
            }
            case WM_WINDOWPOSCHANGING: {
                auto* position=reinterpret_cast<WINDOWPOS*>(lparam);
                if(!(position->flags&SWP_NOSIZE)&&position->cx>=160&&position->cy>=100&&!IsIconic(window)&&!IsZoomed(window)&&!ui->system_window_transition){const auto size=fittedWindow(window,position->cx,position->cy,responsivePage(ui->page));position->cx=size.width;position->cy=size.height;}
                break;
            }
            case WM_DPICHANGED: {
                ui->theme.setDpi(HIWORD(wparam));
                for(auto& label:ui->search_labels)label.extent={};
                EnumChildWindows(window, [](HWND child, LPARAM context) -> BOOL { reinterpret_cast<Ui*>(context)->theme.style(child); return TRUE; }, reinterpret_cast<LPARAM>(ui));
                const auto* bounds = reinterpret_cast<RECT*>(lparam); SetWindowPos(window, nullptr, bounds->left, bounds->top, bounds->right - bounds->left, bounds->bottom - bounds->top, SWP_NOZORDER | SWP_NOACTIVATE); layout(*ui);if(responsivePage(ui->page))update(*ui);revealFeatureFocus(*ui);return 0;
            }
            case WM_ERASEBKGND: return 1;
            case WM_DEVICECHANGE:
                if (wparam == DBT_DEVNODES_CHANGED || wparam == DBT_DEVICEARRIVAL || wparam == DBT_DEVICEREMOVECOMPLETE)
                    SetTimer(window,kDeviceChangeTimer,300,nullptr);
                break;
            case WM_TIMER:
                if (wparam == kDeviceChangeTimer) {
                    KillTimer(window,kDeviceChangeTimer);
                    ui->app.requestCameraRefresh();
                    return 0;
                }
                if(wparam==kGalleryCopyTimer){KillTimer(window,kGalleryCopyTimer);setText(window,GalleryCopy,uiText(L"复制 ID"));return 0;}
                if(wparam==kSearchCopyTimer){KillTimer(window,kSearchCopyTimer);setText(window,CopySearch,uiText(L"复制"));return 0;}
                if(wparam==kSnapshotTimer){
                    try {
                        if(GetTickCount64()>ui->snapshot_deadline)throw std::runtime_error("Screenshot navigation timed out");
                        const auto state=ui->app.current();
                        if(ui->pending_command||state->busy||!IsWindowEnabled(child(window,HomeBase)))return 0;
                        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
                        if (ui->snapshot_all_pages) {
                            captureDemoPages(*ui);
                            return 0;
                        }
                        switch(ui->snapshot_step){
                            case 0:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"01-home-en.png");
                                action(*ui,HomeBase+1,BN_CLICKED);break;
                            case 1:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"02-verification-liveness-en.png");
                                action(*ui,Back,BN_CLICKED);break;
                            case 2:action(*ui,HomeBase+3,BN_CLICKED);break;
                            case 3:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"03-photo-comparison-en.png");
                                action(*ui,Back,BN_CLICKED);break;
                            case 4:action(*ui,HomeBase+2,BN_CLICKED);break;
                            case 5:
                                // Close and discard camera preview before exporting search views.
                                submit(*ui,Action::CloseCamera);break;
                            case 6:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"04-face-search-en.png");
                                action(*ui,Parameters,BN_CLICKED);break;
                            case 7:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"05-face-search-settings-en.png");
                                action(*ui,Parameters,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,960,640,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 8:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"06-face-search-compact-en.png");
                                action(*ui,Parameters,BN_CLICKED);break;
                            case 9:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"07-face-search-compact-settings-en.png");
                                action(*ui,Parameters,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,720,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 10:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"08-face-search-narrow-en.png");
                                action(*ui,Parameters,BN_CLICKED);break;
                            case 11:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"09-face-search-narrow-settings-en.png");
                                action(*ui,Parameters,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1440,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 12:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"10-face-search-wide-en.png");
                                action(*ui,Back,BN_CLICKED);action(*ui,HomeBase+1,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1200,800,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 13:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"11-recognition-wide-en.png");
                                SetWindowPos(window,nullptr,0,0,960,640,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 14:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"12-recognition-compact-en.png");
                                SetWindowPos(window,nullptr,0,0,720,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 15:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"13-recognition-narrow-en.png");
                                action(*ui,RecognitionStart,BN_CLICKED);break;
                            case 16:
                                submit(*ui,Action::CloseCamera);break;
                            case 17:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"14-liveness-narrow-en.png");
                                action(*ui,Parameters,BN_CLICKED);break;
                            case 18:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"15-liveness-narrow-settings-en.png");
                                action(*ui,Parameters,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1440,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 19:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"16-liveness-wide-en.png");
                                action(*ui,Back,BN_CLICKED);break;
                            case 20:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"17-recognition-result-en.png");
                                action(*ui,NavBase+static_cast<int>(Page::Verification),BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1200,800,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 21:
                                submit(*ui,Action::CloseCamera);break;
                            case 22:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"18-verification-en.png");
                                action(*ui,Parameters,BN_CLICKED);break;
                            case 23:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"19-verification-settings-en.png");
                                SetWindowPos(window,nullptr,0,0,680,520,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 24:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"20-verification-compact-settings-en.png");
                                action(*ui,NavBase+static_cast<int>(Page::Gallery),BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1200,800,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 25:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"21-library-en.png");
                                SetWindowPos(window,nullptr,0,0,720,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 26:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"22-library-narrow-en.png");
                                SetWindowPos(window,nullptr,0,0,680,520,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 27:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"23-library-short-en.png");
                                setText(window,QueryId,L"gallery-no-such-synthetic-person");action(*ui,LookupPerson,BN_CLICKED);break;
                            case 28:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"24-library-no-results-en.png");
                                action(*ui,ClearQuery,BN_CLICKED);
                                SetWindowPos(window,nullptr,0,0,1440,900,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);break;
                            case 29:
                                if(!state->gallery_rows->people.empty()){ListView_SetItemState(child(window,People),0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);}
                                break;
                            case 30:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"25-library-selection-en.png");
                                if(selectedPerson(*ui))action(*ui,UpdatePerson,BN_CLICKED);break;
                            case 31:
                                SendMessageW(window,WM_SYSCOMMAND,SC_MAXIMIZE,0);break;
                            case 32:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"27-library-maximized-en.png");
                                SendMessageW(window,WM_SYSCOMMAND,SC_RESTORE,0);break;
                            case 33:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"28-library-restored-en.png");
                                action(*ui,NavBase+static_cast<int>(Page::Home),BN_CLICKED);
                                SendMessageW(window,WM_SYSCOMMAND,SC_MAXIMIZE,0);break;
                            case 34:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"29-home-maximized-en.png");
                                action(*ui,HomeBase+2,BN_CLICKED);break;
                            case 35:
                                submit(*ui,Action::CloseCamera);break;
                            case 36:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"30-search-maximized-en.png");
                                SendMessageW(window,WM_SYSCOMMAND,SC_RESTORE,0);break;
                            case 37:
                                saveWindowSnapshot(window,ui->snapshot_directory/L"31-search-restored-en.png");
                                KillTimer(window,kSnapshotTimer);PostMessageW(window,WM_CLOSE,0,0);break;
                        }
                        ++ui->snapshot_step;
                    }catch(const std::exception& error){
                        writeLog(error.what());KillTimer(window,kSnapshotTimer);
                        ui->app.stop();DestroyWindow(window);PostQuitMessage(2);
                    }
                    return 0;
                }
                if(wparam==kGalleryQueryTimer){KillTimer(window,kGalleryQueryTimer);if(ui->page==Page::Gallery)action(*ui,LookupPerson,BN_CLICKED);return 0;}
                if(wparam==kDisplayTimer){
                    if(ui->flow_layout){
                        const auto state=ui->app.current();
                        if(state->settings.page==ui->page&&state->view_generation==ui->app.generation&&state->flow_active&&state->update.action_deadline_ms){
                            const auto& badge=ui->flow_layout->badge;
                            RECT area{ui->theme.px(badge.left+ui->content_offset),ui->theme.px(badge.top),ui->theme.px(badge.right+ui->content_offset),ui->theme.px(badge.bottom)};
                            InvalidateRect(window,&area,FALSE);
                        }
                    }
                    if(ui->page==Page::Search){
                        const auto state=ui->app.current();
                        const auto now=flowClockMs();
                        const bool fresh=searchOverlayFresh(now,state->preview_at_ms,state->analysis_at_ms);
                        // New snapshots trigger their own paint; the timer only expires old overlays.
                        //
                        // 新快照自行触发绘制；定时器只负责清除过期叠加层，避免重复重绘。
                        if((ui->search_overlay_fresh && !fresh) || ui->search_overlay.expire(now))update(*ui,true);
                    }
                    else if(ui->page==Page::Gallery)prefetchGallery(*ui);
                    return 0;
                }
                if (wparam != kWebsiteToastTimer) break;
                KillTimer(window, kWebsiteToastTimer);
                ShowWindow(child(window, WebsiteToast), SW_HIDE);
                return 0;
            case WM_CONTEXTMENU:
                if(ui->page==Page::Recognition&&!ui->pending_command&&!ui->app.current()->busy){
                    const int control_id=GetDlgCtrlID(reinterpret_cast<HWND>(wparam));
                    if(control_id>=RecognitionReferenceBase&&control_id<RecognitionReferenceBase+ui->recognition_visible){
                        const int index=ui->recognition_offset+control_id-RecognitionReferenceBase;
                        if(confirmReferenceDeletion(*ui,index))return 0;
                    }
                }
                if(ui->page==Page::Gallery&&reinterpret_cast<HWND>(wparam)==child(window,People)&&!ui->app.current()->busy){
                    POINT position{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
                    if(position.x==-1&&position.y==-1){RECT bounds{};GetWindowRect(child(window,People),&bounds);position={bounds.left+20,bounds.top+30};}
                    else{auto local=position;ScreenToClient(child(window,People),&local);LVHITTESTINFO hit{};hit.pt=local;const int index=ListView_HitTest(child(window,People),&hit);
                        ListView_SetItemState(child(window,People),-1,0,LVIS_SELECTED);if(index>=0)ListView_SetItemState(child(window,People),index,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);}
                    galleryMenu(*ui,position);return 0;
                }break;
            case kRevealFocusedControl: {
                const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lparam));
                if(ui->page==Page::Recognition && inRecognitionViewport(id)){
                    RECT area{};GetWindowRect(reinterpret_cast<HWND>(lparam),&area);MapWindowPoints(nullptr,window,reinterpret_cast<POINT*>(&area),2);
                    const auto view=recognitionGeometry(*ui);const int top=MulDiv(area.top,96,ui->theme.dpi),bottom=MulDiv(area.bottom,96,ui->theme.dpi);
                    int next = ui->scroll;
                    if(top<view.viewport.top)next-=view.viewport.top-top;
                    else if(bottom>view.viewport.bottom)next+=bottom-view.viewport.bottom;
                    scrollRecognition(*ui,next,ui->recognition_offset);
                    return 0;
                }
                if (ui->page==Page::Home && id >= HomeBase && id < HomeBase + kFeatureCount)
                    scrollHome(*ui, homeGeometry(*ui).reveal(id - HomeBase, ui->home_scroll));
                return 0;
            }
            case WM_LBUTTONDOWN:
                if (ui->page==Page::Comparison) {
                    POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
                    const int slot=activeComparisonSlot(*ui,point);
                    if (slot<0) break;
                    const int dx=GetSystemMetricsForDpi(SM_CXDRAG,ui->theme.dpi), dy=GetSystemMetricsForDpi(SM_CYDRAG,ui->theme.dpi);
                    ui->comparison_click_area={point.x-dx,point.y-dy,point.x+dx+1,point.y+dy+1};
                    ui->comparison_pressed=slot;
                    SetCapture(window);
                    return 0;
                }
                break;
            case WM_CAPTURECHANGED: case WM_CANCELMODE:
                if (ui->comparison_pressed>=0) {
                    ui->comparison_pressed=-1;
                    if (message==WM_CANCELMODE && GetCapture()==window) ReleaseCapture();
                }
                break;
            case WM_MOUSEMOVE:
                if (ui->page == Page::Comparison) {
                    POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
                    if (ui->comparison_pressed>=0 && !PtInRect(&ui->comparison_click_area,point)) {
                        ui->comparison_pressed=-1;
                        if (GetCapture()==window) ReleaseCapture();
                    }
                    const int slot=activeComparisonSlot(*ui,point);
                    if (slot != ui->comparison_hover) {
                        ui->comparison_hover = slot;
                        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,window,0};
                        if (slot >= 0) TrackMouseEvent(&tracking);
                        InvalidateRect(window,&ui->canvas,FALSE);
                    }
                }
                break;
            case WM_MOUSELEAVE:
                if (ui->comparison_hover >= 0) {
                    ui->comparison_hover = -1;
                    InvalidateRect(window,&ui->canvas,FALSE);
                }
                break;
            case WM_SETCURSOR:
                if (ui->page == Page::Comparison && LOWORD(lparam) == HTCLIENT) {
                    POINT point{}; GetCursorPos(&point); ScreenToClient(window,&point);
                    if (activeComparisonSlot(*ui,point)>=0) {
                        SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE;
                    }
                }
                break;
            case WM_LBUTTONUP:
                if(ui->page==Page::Comparison){
                    POINT point{GET_X_LPARAM(lparam),GET_Y_LPARAM(lparam)};
                    const int slot=std::exchange(ui->comparison_pressed,-1);
                    if (GetCapture()!=window || slot<0) return 0;
                    ReleaseCapture();
                    if (PtInRect(&ui->comparison_click_area,point) && activeComparisonSlot(*ui,point)==slot)
                        action(*ui, slot==0 ? PickA : PickB, BN_CLICKED);
                    return 0;
                }break;
            case WM_HSCROLL: case WM_VSCROLL: {
                if (message == WM_HSCROLL && ui->page == Page::CameraSettings
                        && reinterpret_cast<HWND>(lparam) == child(window, CameraZoom)) {
                    const int ratio = static_cast<int>(send(window, CameraZoom, TBM_GETPOS, 0, 0));
                    showCameraZoom(window, ratio);
                    const auto event = LOWORD(wparam);
                    if (event != TB_THUMBTRACK && event != TB_THUMBPOSITION
                            && ratio != ui->app.current()->settings.zoom_percent) {
                        submit(*ui, Action::Apply);
                    }
                    return 0;
                }
                if (ui->page != Page::Recognition) break;
                const auto scrollbar = reinterpret_cast<HWND>(lparam);
                if (message == WM_HSCROLL && scrollbar == child(window,RecognitionScroll)) {
                    scrollRecognition(*ui,ui->scroll,scrollTarget(scrollbar,LOWORD(wparam),ui->recognition_offset,1,ui->recognition_visible));
                } else if (message == WM_VSCROLL && scrollbar == child(window,RecognitionPageScroll)) {
                    const auto view = recognitionGeometry(*ui);
                    scrollRecognition(*ui,scrollTarget(scrollbar,LOWORD(wparam),ui->scroll,48,std::max(48,view.viewport.height()-24)),ui->recognition_offset);
                } else break;
                return 0;
            }
            case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
                const bool horizontal = message == WM_MOUSEHWHEEL;
                const int delta = GET_WHEEL_DELTA_WPARAM(wparam);
                const POINT pointer{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                if (ui->page == Page::Recognition) {
                    auto point = pointer;
                    ScreenToClient(window,&point);
                    const bool over_strip = ui->recognition_strip.contains(MulDiv(point.x,96,ui->theme.dpi),MulDiv(point.y,96,ui->theme.dpi));
                    const int along = horizontal ? delta : -delta;
                    const int limit = int(ui->rendered_reference_ids->size()) - ui->recognition_visible;
                    if (over_strip && (along > 0 ? ui->recognition_offset < limit : ui->recognition_offset > 0)) {
                        const int tiles = ui->strip_wheel.travel(along,wheelDistance(1,1,horizontal));
                        scrollRecognition(*ui,ui->scroll,ui->recognition_offset+tiles);
                    } else if (!horizontal) {
                        ui->strip_wheel = {};
                        const int distance = wheelDistance(24,recognitionGeometry(*ui).viewport.height());
                        scrollRecognition(*ui,ui->scroll-ui->page_wheel.travel(delta,distance),ui->recognition_offset);
                    }
                    return 0;
                }
                if (ui->page == Page::Home && !horizontal) {
                    const int distance = wheelDistance(28,homeGeometry(*ui).viewport.height());
                    scrollHome(*ui,ui->home_scroll-ui->page_wheel.travel(delta,distance));
                    return 0;
                }
                const auto hover = WindowFromPoint(pointer);
                const auto photo = ui->image_search.window();
                if (ui->page == Page::ImageSearch && (hover == photo || IsChild(photo,hover)))
                    return SendMessageW(photo,message,wparam,lparam);
                if (!horizontal && IsWindowVisible(ui->pane) && (hover == ui->pane || IsChild(ui->pane,hover)))
                    return SendMessageW(ui->pane,message,wparam,lparam);
                break;
            }
            case WM_DRAWITEM: {
                const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
                if (item.CtlID == DetectionShutter) { ui->theme.button(item,ButtonStyle::Shutter); return TRUE; }
                if (item.CtlID == Back) { ui->theme.button(item,ButtonStyle::Back); return TRUE; }
                if(item.CtlID>=RecognitionReferenceBase&&item.CtlID<RecognitionReferenceBase+24){
                    const int index=ui->recognition_offset+int(item.CtlID)-RecognitionReferenceBase;
                    if(index<0||index>=int(ui->rendered_reference_ids->size()))return TRUE;
                    const auto& id=(*ui->rendered_reference_ids)[index];
                    std::shared_ptr<const Image> photo;
                    if (ui->recognition_photos) {
                        const auto found=ui->recognition_photos->find(id);
                        if(found!=ui->recognition_photos->end())photo=found->second;
                    }
                    const bool active=(item.itemState&ODS_SELECTED)||GetPropW(item.hwndItem,L"HiFaceHover");
                    fill(item.hDC,item.rcItem,colors::surface);
                    card(item.hDC,item.rcItem,active?colors::selected:colors::surface,colors::line,ui->theme.px(12));
                    RECT portrait=item.rcItem;portrait.left+=(item.rcItem.right-item.rcItem.left-ui->theme.px(64))/2;portrait.top+=ui->theme.px(6);
                    portrait.right=portrait.left+ui->theme.px(64);portrait.bottom=portrait.top+ui->theme.px(64);
                    const int saved=SaveDC(item.hDC);const auto clip=CreateEllipticRgnIndirect(&portrait);
                    ExtSelectClipRgn(item.hDC,clip,RGN_AND);DeleteObject(clip);fill(item.hDC,portrait,colors::selected);
                    if(photo)drawBgra(item.hDC,*photo,portrait);
                    else {
                        const auto brush=CreateSolidBrush(colors::primary);const auto old=SelectObject(item.hDC,brush);
                        const auto pen=SelectObject(item.hDC,GetStockObject(NULL_PEN));
                        Ellipse(item.hDC,portrait.left+ui->theme.px(23),portrait.top+ui->theme.px(12),portrait.left+ui->theme.px(41),portrait.top+ui->theme.px(30));
                        RoundRect(item.hDC,portrait.left+ui->theme.px(15),portrait.top+ui->theme.px(36),portrait.left+ui->theme.px(49),portrait.top+ui->theme.px(61),ui->theme.px(16),ui->theme.px(16));
                        SelectObject(item.hDC,pen);SelectObject(item.hDC,old);DeleteObject(brush);
                    }
                    RestoreDC(item.hDC,saved);
                    RECT caption=item.rcItem;caption.top+=ui->theme.px(76);caption.left+=ui->theme.px(4);caption.right-=ui->theme.px(4);
                    label(item.hDC,widen(id).c_str(),caption,ui->theme.body,colors::ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
                    if((item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
                        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)){
                        RECT focus=item.rcItem;InflateRect(&focus,-3,-3);DrawFocusRect(item.hDC,&focus);
                    }return TRUE;
                }
                if (ui->page == Page::Home && item.CtlID >= HomeBase && item.CtlID < HomeBase + kFeatureCount) {
                    const int index=item.CtlID-HomeBase;
                    ui->theme.homeFeature(item,index,uiText(home_info[index].title),uiText(home_info[index].description));
                    return TRUE;
                }
                if (ui->page == Page::Home) ui->theme.homeButton(item, item.CtlID == HomeVersion);
                else if (item.CtlID == RecognitionAlbum || item.CtlID == RecognitionAdd) ui->theme.button(item, ButtonStyle::Enrollment);
                else if (item.CtlID==DeletePerson)ui->theme.button(item,ButtonStyle::Destructive);
                else {
                    const auto id = item.CtlID;
                    const bool highlight = ui->page == Page::Search ? id == ui->search_action :
                        id == GalleryAdd || id == Primary || id == Open || id == RecognitionStart ||
                        (ui->page == Page::Verification && id == GoGallery);
                    ui->theme.button(item, highlight || (id == Apply && responsivePage(ui->page)) ? ButtonStyle::Primary : ButtonStyle::Standard);
                }
                return TRUE;
            }
            case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORBTN: {
                const auto dc = reinterpret_cast<HDC>(wparam); const auto control = reinterpret_cast<HWND>(lparam);
                const auto state = ui->app.current();
                const int id = GetDlgCtrlID(control);
                const bool panel = GetParent(control) == ui->pane || GetParent(control) == ui->recognition_viewport || id == WebsiteToast || id==SearchCaption || id==SearchResults || id==ComparisonSummary || id==ComparisonNote || id==ComparisonThresholdHint || (ui->parameters_only&&id==Status)
                    || (ui->page == Page::Recognition && id >= RecognitionVerifyVideo && id <= RecognitionLiveNod);
                if (ui->page == Page::Home && !panel) {
                    SetTextColor(dc, GetDlgCtrlID(control) == Status && (state->error || state->fatal) ? colors::error : home_colors::secondary);
                    SetBkColor(dc, home_colors::background);
                    return reinterpret_cast<LRESULT>(ui->theme.home_background);
                }
                const bool enabled=IsWindowEnabled(control);
                const bool surface=enabled&&(panel||message==WM_CTLCOLOREDIT);
                SetTextColor(dc, id==ParameterErrorHint || (id==Status && (state->error || state->fatal)) ? colors::error :
                    id==ComparisonThresholdHint ? RGB(0,0,0) :
                    !enabled||id==Metrics||(ui->parameters_only&&id==Status) ? colors::muted : colors::ink);
                SetBkColor(dc, surface ? colors::surface : colors::background);
                return reinterpret_cast<LRESULT>(surface ? ui->theme.surface : ui->theme.background);
            }
            case WM_NOTIFY: {
                const auto* event = reinterpret_cast<NMHDR*>(lparam);
                if (event->idFrom == People && event->code == NM_CUSTOMDRAW) {
                    auto* draw = reinterpret_cast<NMLVCUSTOMDRAW*>(lparam);
                    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){
                        draw->clrText=colors::ink;
                        draw->clrTextBk=draw->nmcd.dwItemSpec%2?RGB(248,251,250):colors::surface;
                        return CDRF_NOTIFYPOSTPAINT;
                    }
                    if (draw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT && ui->face_icons) {
                        const auto index = static_cast<size_t>(draw->nmcd.dwItemSpec);
                        if (index < ui->rendered_gallery->people.size()) {
                            const auto& photos=ui->rendered_gallery->photos;
                            const auto photo=photos.find(ui->rendered_gallery->people[index].id);
                            RECT row{};
                            if(ListView_GetItemRect(child(window,People),static_cast<int>(index),&row,LVIR_ICON)){
                                // Clear hosts that paint a transparent image-list slot as black.
                                const auto sample=GetPixel(draw->nmcd.hdc,row.right+2,row.top+1);
                                fill(draw->nmcd.hdc,row,sample==CLR_INVALID?(index%2?RGB(248,251,250):colors::surface):sample);
                                const int size=ui->theme.px(ui->gallery_layout&&ui->gallery_layout->row_height<52?28:40);
                                const int left=row.left+(row.right-row.left-size)/2,top=row.top+(row.bottom-row.top-size)/2;
                                const RECT portrait{left,top,left+size,top+size};
                                const auto saved=SaveDC(draw->nmcd.hdc);const auto clip=CreateEllipticRgnIndirect(&portrait);
                                ExtSelectClipRgn(draw->nmcd.hdc,clip,RGN_AND);DeleteObject(clip);fill(draw->nmcd.hdc,portrait,colors::selected);
                                if(photo!=photos.end())drawBgra(draw->nmcd.hdc,*photo->second,portrait);
                                else{
                                    const auto brush=CreateSolidBrush(RGB(116,160,150));const auto old=SelectObject(draw->nmcd.hdc,brush);
                                    const auto pen=SelectObject(draw->nmcd.hdc,GetStockObject(NULL_PEN));
                                    Ellipse(draw->nmcd.hdc,left+size*3/8,top+size/6,left+size*5/8,top+size*5/12);
                                    Ellipse(draw->nmcd.hdc,left+size/4,top+size/2,left+size*3/4,top+size);
                                    SelectObject(draw->nmcd.hdc,pen);SelectObject(draw->nmcd.hdc,old);DeleteObject(brush);
                                }
                                RestoreDC(draw->nmcd.hdc,saved);
                            }
                        }
                    }
                    return CDRF_DODEFAULT;
                }
                if(event->idFrom==People&&event->code==NM_DBLCLK&&!ui->rendering_list){action(*ui,UpdatePerson,BN_CLICKED);return 0;}
                if (event->idFrom == People && event->code == LVN_ITEMCHANGED && !ui->rendering_list && !ui->app.current()->busy) {
                    KillTimer(window,kGalleryCopyTimer);setText(window,GalleryCopy,uiText(L"复制 ID"));
                    const int index = ListView_GetNextItem(child(window, People), -1, LVNI_SELECTED);
                    if (index >= 0 && static_cast<size_t>(index) < ui->rendered_gallery->people.size()) {
                        const auto& person = ui->rendered_gallery->people[static_cast<size_t>(index)];
                        const bool creating=ui->creating;ui->creating=true;
                        setText(window,PersonId,widen(person.id));setText(window,Group,widen(person.group));setText(window,Tag,widen(person.tag));
                        ui->creating=creating;
                    }
                    update(*ui);
                }
                return 0;
            }
            case kReturnAfterSave:
                if (isCapturePage(ui->page) && static_cast<WPARAM>(ui->page) == wparam &&
                    ui->app.generation == static_cast<uint64_t>(lparam) && !ui->pending_command) {
                    action(*ui,Back,BN_CLICKED);
                    ui->drafts[static_cast<size_t>(wparam)].id.clear();
                }
                return 0;
            case WM_APPCOMMAND:
                if (GET_APPCOMMAND_LPARAM(lparam) == APPCOMMAND_BROWSER_BACKWARD && IsWindowEnabled(window)) {
                    action(*ui,Back,BN_CLICKED);
                    return TRUE;
                }
                break;
            case WM_COMMAND: action(*ui, LOWORD(wparam), HIWORD(wparam)); return 0;
            case kFrameReady:
                // Clear before reading: a concurrent publish may then queue the next notification.
                //
                // 先清标志再读取快照，使并发发布仍能投递下一次通知，避免漏掉最后一次更新。
                ui->app.notification_pending = false; update(*ui, true); return 0;
            case WM_PAINT: paint(*ui); return 0;
            case WM_PRINTCLIENT: paint(*ui,reinterpret_cast<HDC>(wparam)); return 0;
            case WM_CLOSE:
                if((ui->return_after_save||ui->return_after_reference)&&ui->pending_command)return 0;
                if(ui->app.current()->importing&&uiMessageBox(window,uiText(L"停止导入并退出？已保存批次会保留。"),uiText(L"停止导入"),MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return 0;
                ui->app.stop(); DestroyWindow(window); return 0;
            case WM_DESTROY: WTSUnRegisterSessionNotification(window); ui->speech.stop(); PostQuitMessage(0); return 0;
        }
    } catch (const std::exception& error) {
        writeLog(error.what()); uiMessageBox(window, widen(demoErrorMessage(std::current_exception())).c_str(), L"HiFace", MB_OK | MB_ICONERROR);
        if (message == WM_CREATE) return -1;
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
}
// Startup: UI COM/DPI -> controls -> worker -> Windows message loop. App::stop
// joins the worker before UI/COM teardown, including failure/early-exit paths.
//
// 启动顺序：UI COM/DPI、控件、工作线程、消息循环；销毁 UI/COM 前等待工作线程退出。
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    setUiLanguage(languageForWindowsDisplay(GetUserDefaultUILanguage()));
    try {
        ComApartment com(true); initializeLog("demo");
        INITCOMMONCONTROLSEX common{sizeof(common), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS}; InitCommonControlsEx(&common);
        auto database = FacePhotoStore::databasePath(FacePhotoStore::Library::Search);
        unsigned initial_camera = 0;
        std::filesystem::path snapshots;
        std::vector<std::filesystem::path> snapshot_samples;
        bool snapshot_all_pages = false;
        int argc = 0; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) throw std::runtime_error("Cannot parse command line");
        // Own the parsed command-line argument allocation and release it with LocalFree at scope exit.
        //
        // 持有解析后的命令行参数分配，在作用域退出时通过 LocalFree 释放。
        struct Arguments { wchar_t** values; ~Arguments() { LocalFree(values); } } arguments{argv};
        for (int i = 1; i < argc; ++i) {
            const std::wstring option = argv[i];
            if (i + 1 >= argc) throw std::runtime_error("Usage: hiface_demo [--database FILE] [--camera INDEX] [--language en|zh-CN]");
            if (option == L"--database") database = argv[++i];
            else if (option == L"--capture-ui" || option == L"--capture-pages") {
                if (!snapshots.empty()) throw std::runtime_error("Choose one screenshot mode");
                snapshot_all_pages = option == L"--capture-pages";
                snapshots=argv[++i];
                if(!snapshots.is_absolute()||std::filesystem::exists(snapshots))
                    throw std::runtime_error("Use a new absolute screenshot directory");
            }
            else if (option == L"--capture-sample") {
                const std::filesystem::path image = argv[++i];
                if (snapshot_samples.size() == 2 || !image.is_absolute() || !std::filesystem::is_regular_file(image))
                    throw std::runtime_error("Supply up to two local screenshot images by absolute path");
                snapshot_samples.push_back(image);
            }
            else if (option == L"--language") {
                UiLanguage language;
                if (!parseUiLanguage(argv[++i], language)) throw std::runtime_error("Supported UI languages: en, zh-CN");
                setUiLanguage(language);
            }
            else if (option == L"--camera") {
                const std::wstring value = argv[++i]; size_t end = 0;
                const auto index = std::stoul(value, &end);
                if (end != value.size() || index > 32) throw std::runtime_error("Invalid camera index");
                initial_camera = static_cast<unsigned>(index);
            }
            else throw std::runtime_error("Unknown Demo option");
        }
        if (!snapshot_samples.empty() && !snapshot_all_pages)
            throw std::runtime_error("Screenshot samples require --capture-pages");
        Ui ui; ui.app.database = std::move(database); ui.initial_camera = initial_camera;ui.snapshot_directory=std::move(snapshots);
        ui.snapshot_samples = std::move(snapshot_samples);
        ui.snapshot_all_pages = snapshot_all_pages;
        if(!ui.snapshot_directory.empty()&&!ui.snapshot_all_pages&&uiLanguage()!=UiLanguage::English)
            throw std::runtime_error("The screenshot export requires --language en");
        if (!ui.snapshot_directory.empty()) std::filesystem::create_directories(ui.snapshot_directory);
        WNDCLASSEXW type{}; type.cbSize = sizeof(type); type.lpfnWndProc = windowProcedure; type.hInstance = instance;
        type.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
        type.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        type.lpszClassName = L"HiFaceWindowsDemo"; type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        if (!RegisterClassExW(&type)) throw std::runtime_error("Cannot register Demo window");
        const auto work = workingArea(nullptr);
        const int width = std::max(1, std::min(1440, static_cast<int>(work.right - work.left) - 16));
        const int height = std::max(1, std::min(800,static_cast<int>(work.bottom-work.top)-16));
        const auto app_name = widen(HIFACE_DEMO_TEXT(HIFACE_DEMO_APP_NAME));
        HWND window = CreateWindowExW(0, type.lpszClassName, app_name.c_str(),
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr, nullptr, instance, &ui);
        if (!window) throw std::runtime_error("Cannot create Demo window");
        ShowWindow(window, show); UpdateWindow(window);
        if(!ui.snapshot_directory.empty()){
            SetWindowPos(window, HWND_TOP, 40, 40, ui.snapshot_all_pages ? 1440 : 1200,
                         ui.snapshot_all_pages ? 900 : 800, SWP_SHOWWINDOW);
            ui.snapshot_deadline=GetTickCount64()+30000;SetTimer(window,kSnapshotTimer,250,nullptr);
        }
        if (GetActiveWindow() == window && (!GetFocus() || GetFocus() == window)) {
            ui.home_focus = HomeBase;
            update(ui);
        }
        MSG message{}; BOOL result;
        while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
            if (imeOwnsKey(message) || (!shortcut(ui, message) && !IsDialogMessageW(window, &message))) {
                TranslateMessage(&message); DispatchMessageW(&message);
            }
        }
        if (result == -1) throw std::runtime_error("Windows message loop failed");
        return ui.snapshot_sample_failed ? 2 : static_cast<int>(message.wParam);
    } catch (const std::exception& error) {
        writeLog(error.what()); uiMessageBox(nullptr, widen(demoErrorMessage(std::current_exception())).c_str(), L"HiFace startup failed", MB_OK | MB_ICONERROR); return 1;
    }
}
