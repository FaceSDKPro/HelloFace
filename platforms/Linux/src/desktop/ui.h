#pragma once
#include "app.h"
#include "scene.h"
#include "navigation.h"
#include <functional>
#include <initializer_list>
#include <map>
namespace hiface_linux_demo {
// One laid-out UI action or input field with bounds, enablement, text-scroll offset, and accessible
// label.
//
// 一个布局后的 UI 操作或输入字段，含区域、启用状态、文字滚动偏移及标签。
struct Control {
    Rect bounds;
    std::string action, field;
    bool enabled = true;
    size_t text_start = 0;
    std::string label;
    Font font = Font::Body;
    std::string id() const { return field.empty() ? action : "field:" + field; }
};
// Portable UI key/action vocabulary translated from native keyboard events.
//
// 从原生键盘事件转换的可移植 UI 按键/操作词汇。
enum class Key { Text, Escape, Enter, Backspace, Delete, Left, Right, Up, Down, Home, End, PreviousPage, NextPage, Tab, SelectAll, OpenPhoto, Refresh, Copy, HomePage, Page1, Page2, Page3, Page4, Page5 };
// Portable UI state and scene-command builder, independent of SDK execution. Keep editable
// drafts/navigation here, convert actions to value Commands, and let DesktopApp serialize camera/database
// work. The window backend renders Scene with borrowed image buffers from the supplied ViewState.
// Face occlusion detection is in beta testing.
//
// 与 SDK 执行分离的可移植 UI 状态及绘图命令构建器；本层保存草稿/导航，将交互转为值命令，由 DesktopApp 串行处理相机/数据库；窗口后端借用 ViewState 图像绘制 Scene。
// 人脸遮挡检测Beta验证中。
class DemoUi {
public:
    using Measure = std::function<int(const std::string&, Font)>;
    explicit DemoUi(Measure measure = {}, AccessErrorMapper mapper = hiface_access_error_code_v1);
    // Build the scene from a published worker/camera snapshot. The returned reference is replaced by the
    // next render; keep the snapshot and its image owners alive until the backend finishes consuming
    // borrowed draw pixels.
    //
    // 根据已发布的工作流/相机快照构建场景；返回引用会在下一次 render 时替换，后端消费借用像素完成前须保留快照及图像持有者。
    const Scene& render(const ViewState& state, int width, int height);
    bool showAccessNotice(int code);
    static bool isAccessToast(int code) {
        return code == HIFACE_ACCESS_NOTICE_UPGRADE || code == HIFACE_ACCESS_NOTICE_COMMERCIAL_EXPIRED;
    }
    bool canShowAccessNotice() const { return !access_notice_code_ || isAccessToast(access_notice_code_); }
    void clearAccessNotice() { access_notice_code_ = 0; }
    void clearAccessToast() { if (isAccessToast(access_notice_code_)) clearAccessNotice(); }
    void click(int x, int y, const ViewState& state);
    bool beginNavigationPress(int x, int y);
    void finishNavigationPress(int x, int y, const ViewState& state);
    void cancelNavigationPress() { navigation_press_.clear(); }
    bool defersClick(int x, int y) const;
    void beginDeferredClick(int x);
    void longPress(int x, int y, const ViewState& state);
    void key(Key key, const std::string& text, bool shift, const ViewState& state);
    void scroll(int steps, int x, int y, const ViewState& state);
    void drag(int x, int y, const ViewState& state);
    void releasePointer(const ViewState* state = nullptr);
    // Return true when a hover highlight may have changed.
    bool pointer(int x, int y);
    void paste(const std::string& text, const std::string& field);
    std::string selectedText() const;
    const std::string& focusedField() const { return focused_; }
    // Transfer queued UI commands to the application loop and empty the local queue. The loop submits each
    // value to DesktopApp; rendering itself never executes these operations.
    //
    // 将待执行 UI 命令交给应用循环并清空本地队列；循环把各值命令提交给 DesktopApp，绘制过程本身不执行这些操作。
    std::vector<Command> takeCommands();
    bool open() const { return running_; }
    bool watchingSearch(const ViewState& state) const;
    // Apply close protection to both locally queued saves and worker-reported pending writes. Running
    // imports require graceful-stop confirmation; unsaved settings may require a discard prompt before
    // marking the UI closed.
    //
    // 同时检查本地待提交保存与工作线程待写入状态，防止提前关闭；运行中的导入须确认平滑停止，未保存设置可能须确认丢弃后才能退出。
    void requestClose(const ViewState& state);
    void pageForSmoke(unsigned index);
    void reportError(const std::string& message) { notice_ = message; }
    void reportVideoOpenError(bool sharing);
    void showWebsiteToast(bool visible) { website_toast_visible_ = visible; }
    void setSoftKeyboardEnabled(bool enabled) { soft_keyboard_enabled_ = enabled; if (!enabled) soft_keyboard_open_ = false; }
    void rejectSettings(const std::string& message) { settings_pending_ = false; reportError(message); }
    const std::vector<Control>& controls() const { return controls_; }
private:
    static constexpr uint32_t text_on_dark = 0xffffff, secondary_on_dark = 0xc5c8cc;
    static constexpr uint32_t error_on_dark = 0xff7777;
    static const char* matchIntervalHint();
    void text(int x, int y, std::string value, uint32_t color, int max_width, Font font = Font::Body,
              bool centered = false, int measured = -1);
    std::vector<std::string> wrappedLines(const std::string& value, int width, int max_lines, Font font) const;
    int wrap(int x, int y, const std::string& value, uint32_t color, int width, int max_lines = 2, Font font = Font::Body, bool bottom_center = false);
    void card(Rect rect);
    void button(Rect rect, const std::string& label, const std::string& action, int style = 0, bool enabled = true, Font font = Font::Body);
    void field(Rect rect, const std::string& key, const std::string& label, const std::string& initial = "", bool enabled = true, Font font = Font::Body);
    void toggle(int x, int y, int width, const std::string& key, const std::string& label, bool enabled = true, Font font = Font::Body);
    void rotationButtons(Rect rect, const std::string& selected, bool enabled, const std::string& action = "ui-rotation:");
    struct ImageFit {
        Rect bounds;
        double scale;
    };
    static ImageFit fitImage(Rect frame, int width, int height, bool fill = false, Rect guide = {});
    void picture(Rect rect, const Image* image, const CameraFrame* camera, bool mirror,
                 const std::vector<Box>& boxes, bool fill = false, Rect guide = {}, double box_scale = 1.0);
    void empty(Rect rect, const std::string& title, const std::string& hint);
    void home(const ViewState& state, Rect body);
    void recognition(const ViewState& state, Rect bounds);
    // Shared liveness/verification presentation status, including technical errors and user cancellation.
    //
    // 活体/验证共用的展示状态，包含技术错误及用户取消。
    enum class DemoFlowOutcome { Passed, Rejected, Error, Canceled };
    // Inline face-flow text and fields plus a shared terminal-frame display image.
    //
    // 独立持有的行内人脸流程文案/状态及共享结束帧展示图。
    struct FaceFlowInlineResult {
        std::string message;
        DemoFlowOutcome outcome;
        std::shared_ptr<const Image> frame;
        std::string reference_id, reason, similarity, liveness;
        bool verification = false, can_retry = false;
    };
    bool showFaceFlowResult(const ViewState& state, FaceFlowInlineResult result);
    FaceFlowInlineResult faceFlowResult(const ViewState& state) const;
    bool canRetryRecognition(const ViewState& state) const;
    void uvcCameraFaceSearch(const ViewState& state, Rect bounds);
    void uvcSettingsDialog(const ViewState& state);
    void handleUvcSettings(const std::string& action, const ViewState& state);
    void startupFailure(const ViewState& state);
    void supportFooter(const ViewState& state, bool version_link);
    ErrorPresentation errorPresentation(const ViewState& state) const;
    void camera(const ViewState& state, Rect body);
    void detectionCamera(const ViewState& state, Rect body);
    void desktopCamera(const ViewState& state, Rect body);
    void cameraSearch(const ViewState& state, Rect bounds);
    int cameraFeatureHeader(const ViewState& state);
    void cameraOptions(const ViewState& state, int header, bool show_photo);
    void cameraGuide(const ViewState& state, Rect preview, Rect guide, uint32_t color);
    void faceFlowCameraPage(const ViewState& state, Rect bounds);
    void faceFlowRetry(const ViewState& state, Rect bounds);
    static constexpr int search_result_height = 78, search_control_gap = 12,
        search_button_height = 46, search_bottom_padding = 14;
    void searchPlaceholder(Rect bounds, const char* title);
    void searchResults(const ViewState& state, Rect panel);
    void drawSearchResults(Rect panel, const char* mode, std::string summary, bool red,
                           Font mode_font = Font::Caption);
    void drawSearchScores(Rect panel, const char* mode, const CameraSearchScores& scores,
                          float similarity_threshold, std::optional<float> liveness_threshold,
                          Font mode_font = Font::Caption);
    void photos(const ViewState& state, Rect body);
    void imageSearch(const ViewState& state, Rect body);
    void library(const ViewState& state, Rect body);
    void references(const ViewState& state, Rect body);
    void sdkSettings(const ViewState& state, Rect bounds);
    void detectionSettings(const ViewState& state, Rect bounds);
    void searchSettings(const ViewState& state, Rect body);
    void settingsScrollbar(int content_height);
    void settingsFooter(Rect bounds, const ViewState& state, const std::string& validation, bool can_restore_defaults = true);
    void modal(const ViewState& state);
    void drawAccessNotice();
    int access_notice_code_ = 0;
    Rect access_notice_ok_{};
    void browser();
    void handle(const std::string& action, const ViewState& state);
    void emit(std::string type, std::vector<std::string> values = {});
    void page(const std::string& next, const ViewState& state, bool force = false, const std::string& face_id = "");
    void back(const ViewState& state);
    bool canNavigate(const ViewState& state) const;
    struct HeaderAction { const char* label; const char* id; int width; bool enabled; };
    const Control* navigationControlAt(int x, int y) const;
    void navigationButton(Rect bounds, const char* label, const char* action, bool enabled, bool back_arrow = false);
    int navigationHeader(const std::string& title, bool enabled, bool show_home,
                         std::initializer_list<HeaderAction> actions = {}, const char* back_action = "back");
    int pageHeader(const ViewState& state, const std::string& title);
    void selectImageFace(int index, const ViewState& state);
    bool selectImageFaceAt(Rect preview, int x, int y, const ViewState& state);
    std::string resultText(const ViewState& state) const;
    void clearLibrarySelection();
    void loadMoreGallery(const ViewState& state);
    void softKeyboard();
    void softKeyboardKey(const std::string& action, const ViewState& state);
    void submitField(const ViewState& state);
    void beginOverlay();
    void dismissOverlay();
    void confirm(Command pending, const std::string& title, const std::string& message);
    void browse(const std::string& target);
    void readDirectory();
    bool settingsDirty(const ViewState& state) const;
    bool settingVisible(const std::string& key) const;
    void resetDraft(const DemoSettings& settings);
    void edit(const std::string& text, const std::string& field);
    Scene scene_;
    std::string friendly(const std::string& text) const;
    Measure measure_;
    AccessErrorMapper access_error_mapper_;
    std::vector<Control> controls_;
    std::vector<Command> commands_;
    std::map<std::string, std::string> values_;
    // selected_task_ is the camera action code to send when the user starts the current task.
    std::string page_ = "home", settings_tab_ = "detection", selected_task_ = "S";
    std::vector<std::string> page_history_;
    std::string focused_, keyboard_focus_, notice_, invalid_field_;
    std::string navigation_press_;
    int home_scroll_ = 0, home_max_scroll_ = 0;
    // The result and option cards scroll vertically. Only the confirmed-reference strip scrolls horizontally.
    int recognition_scroll_ = 0, recognition_max_scroll_ = 0;
    size_t reference_count_ = 0;
    int reference_scroll_ = 0, reference_max_scroll_ = 0;
    Rect recognition_viewport_, recognition_reference_area_;
    // Keep the inline result and the launched Face ID separate from the worker's live preview.
    std::optional<FaceFlowInlineResult> recognition_result_;
    std::string verification_face_id_;
    // The preview can repaint many times before a score or its display mode changes.
    CameraSearchScores caption_scores_;
    std::string score_caption_;
    bool caption_liveness_ = false, caption_chinese_ = false;
    std::string home_focus_;
    std::string observed_device_;
    int gallery_rows_ = 10;
    int library_scroll_ = 0;
    Rect library_area_;
    bool library_more_pending_ = false, library_clear_pending_ = false;
    bool library_drag_active_ = false;
    int library_drag_y_ = 0;
    bool reference_drag_active_ = false;
    int reference_drag_origin_x_ = 0, reference_drag_origin_scroll_ = 0;
    uint64_t library_attempt_ = 0, library_revision_ = 0;
    bool metadata_dialog_ = false, metadata_pending_ = false, metadata_error_ = false;
    uint64_t metadata_attempt_ = 0;
    // Last enrollment draft shown by this UI, to avoid reopening the same confirmation on redraw.
    uint64_t enrollment_generation_ = 0;
    // Last save and flow-completion events consumed by the UI.
    uint64_t saved_capture_generation_ = 0, flow_result_generation_ = 0;
    int reference_offset_ = 0;
    bool result_dialog_ = false;
    bool sdk_advanced_ = false;
    bool camera_device_list_open_ = false;
    Rect settings_viewport_;
    int settings_scroll_ = 0, settings_max_scroll_ = 0;
    int sdk_settings_drag_y_ = -1;
    [[maybe_unused]] Rect camera_zoom_track_{};
    [[maybe_unused]] bool camera_zoom_drag_ = false;
    void moveCameraZoom(int x);
    std::string search_reveal_field_;
    std::optional<bool> search_single_liveness_;
    bool library_menu_ = false;
    bool soft_keyboard_enabled_ = false, soft_keyboard_open_ = false;
    bool soft_keyboard_upper_ = false, soft_keyboard_symbols_ = false;
    std::string soft_keyboard_target_, soft_keyboard_label_;
    bool enrollment_saving_ = false;
    // Worker attempt counter at submission time. A later counter acknowledges the save attempt.
    uint64_t enrollment_attempt_ = 0;
    int selected_image_face_ = 0, image_face_page_size_ = 3;
    Rect image_result_area_;
    uint64_t image_search_generation_ = 0;
    int pointer_x_ = -1, pointer_y_ = -1;
    size_t cursor_ = 0;
    bool running_ = true, initialized_ = false, select_all_ = false, content_enabled_ = true;
    bool error_details_ = false, startup_home_ = false;
    bool website_toast_visible_ = false;
    bool copied_ = false;
    bool confirming_ = false, browsing_ = false, enrolling_ = false;
    bool settings_pending_ = false, camera_menu_ = false;
    // Remember manual search pause across settings, gallery, and enrollment round trips.
    bool search_was_paused_ = false;
    // Selected dual-camera settings section for camera, search, or display controls.
    //
    // 双目设置中当前选择的相机、搜索或显示控制分区。
    enum class UvcSettingsTab { camera, search, display };
    UvcSettingsTab uvc_settings_tab_ = UvcSettingsTab::camera;
    bool uvc_settings_open_ = false, uvc_settings_pending_ = false;
    uint64_t uvc_settings_attempt_ = 0;
    uint64_t settings_attempt_ = 0;
    Command pending_;
    std::string overlay_return_focus_, browser_error_;
    std::string confirm_title_, confirm_message_, browser_target_, browser_directory_;
    int browser_offset_ = 0, browser_rows_ = 8;
    std::vector<std::filesystem::directory_entry> browser_entries_;
    std::vector<std::string> selected_photos_;
};
}
