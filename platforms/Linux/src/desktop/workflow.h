#pragma once
#include "camera.h"
#include "gallery.h"
#include "image_search.h"
#include "settings.h"
#include "enrollment_draft.h"
#include "search_frame_image.h"
#include <filesystem>
#include <memory>
#include <optional>
namespace hiface_linux_demo {
// Search-box presentation state for no result, pending work, rejection, or a match.
//
// 表示无结果、待处理、拒绝或匹配的搜索框展示状态。
enum class SearchMark { None, Pending, Rejected, Matched };
// Owned display geometry, contours, identity text, and optional scores copied from current
// detection/search output.
//
// 从当前检测/搜索输出复制的独立展示几何、轮廓、身份文字及可选分数。
struct Box {
    float x, y, width, height;
    std::string label;
    bool matched = false;
    std::vector<HiFacePointV1> points;
    bool selected = false;
    std::vector<std::array<HiFacePointV1, 2>> contours;
    SearchMark search_mark = SearchMark::None;
    std::string face_id;
    std::optional<float> similarity, liveness;
    bool frontal = false;
};
std::vector<Box> detectionBoxes(const HiFaceFaceV1* faces, uint32_t count, bool contours = true,
                                bool show_labels = true);
std::vector<Box> searchBoxes(const HiFaceSearchCameraResultV1& result, bool completed = true, bool multi_search = false);
namespace rgbir {
struct SearchFeedback;
std::vector<Box> pairedBoxes(const HiFaceSearchCameraResultV1& result, const SearchFeedback& feedback);
}

// One completed RGB batch supplies all displayed scores. Detection-only frames can move their boxes.
struct SearchOverlay {
    int64_t score_until_ms = 0, last_frame_ms = -1;
    uint32_t width = 0, height = 0;
    const char* update(std::vector<Box>& boxes, const HiFaceSearchCameraResultV1& result, bool multi, int64_t now);
};

struct RecognitionResult {
    HiFaceFlowOutcomeV1 outcome;
    bool verification;
    std::string reference_id;
    std::optional<float> similarity, liveness;
    // Missing when recording was off, empty when the requested video could not be saved.
    std::optional<std::string> video = std::nullopt;
};
// Worker-thread coordinator owning the SDK session and search/reference database connections. UI code
// reads published state and submits commands through DesktopApp; all methods here are serialized on its
// workflow thread.
//
// SDK/Core decides flow acceptance and search outcomes. This layer copies borrowed results for display,
// stages capture drafts, and performs explicit user-confirmed persistence.
//
// 工作流线程协调器，持有 SDK 会话及搜索/参考数据库连接；UI 经 DesktopApp 提交命令并读取快照，此类方法均在工作流线程串行调用。
//
// 通过判定与搜索终态由 SDK/Core 决定；本层复制借用结果供展示、暂存采集草稿，并执行用户明确确认后的保存。
class FaceWorkflow {
public:
    FaceWorkflow(const std::string& models, const std::string& database);
    ~FaceWorkflow();
    void action(char key, bool record_video = false);
    // Borrow one camera frame synchronously and complete SDK search/flow work before exposing boxes or
    // status. Return false when paused, awaiting confirmation/result acknowledgment, importing, or skipped
    // by the SDK; no new analysis result is implied in those cases.
    //
    // 同步借用一帧，待 SDK 搜索/流程处理完成后再更新框和状态；暂停、等待确认/结果处理、导入或 SDK 跳帧时返回 false，不表示产生了新分析结果。
    bool process(const CameraFrame& frame);
    // Stop SDK search and one-shot flows, reset overlays/media, and discard the staged capture. This
    // clears transient workflow state without closing the persistent database connections.
    //
    // 停止 SDK 搜索与单次流程，重置叠加层、媒体及待确认采集；仅清理临时工作流状态，不关闭持久数据库连接。
    void stop();
    // Validate and persist camera/search settings, then stop the old run before applying them. Per-run
    // liveness/verification drafts instead use applyFaceFlowOptions().
    //
    // 校验并持久化相机/搜索设置，再停止旧流程并应用；仅本轮活体/验证的草稿选项使用 applyFaceFlowOptions()。
    void applySettings(const DemoSettings& settings);
    // Apply this liveness/verification run's options without persisting camera settings.
    //
    // 应用本轮活体或验证选项，不持久化相机设置。
    void applyFaceFlowOptions(const DemoSettings& settings);
    const DemoSettings& settings() const { return settings_; }
    // Save only the sample confirmed by the user. Matching IDs are replaced.
    void confirmEnrollment(const std::string& id, const std::string& group, const std::string& tag);
    bool pendingEnrollment() const { return enrollment_.pending(); }
    uint64_t enrollmentGeneration() const { return enrollment_generation_; }
    char pendingCaptureKind() const { return pending_capture_kind_; }
    void loadCapturedFaces();
    void selectCapturedReference(const std::string& id);
    void deleteCapturedReference(const std::string& id);
    // Extract one comparison slot from a selected photo. The caller supplies a page/slot freshness check
    // so a replaced photo cannot publish an obsolete feature, preview, or comparison result.
    //
    // 从所选图片提取一个对比槽位；调用方提供页面/槽位有效性检查，防止已替换图片发布旧特征、预览或对比结果。
    void previewComparisonPhoto(bool first, const std::string& path, const std::function<bool()>& cancelled = {});
    bool resultPending() const { return result_pending_; }
    void showFlowError(char mode, const DemoError& error);
    void clearPageResults();
    void imageOperation(const std::string& operation, const std::string& first, const std::string& second,
        const std::string& id, const std::string& group, const std::string& tag);
    // Run offline image search on the workflow thread and retain owned display results. Cancellation
    // checks suppress publication after a newer image or page replaces this request.
    //
    // 在工作流线程执行离线图片搜索并持有展示结果；新图片或新页面取代当前请求后，通过取消检查阻止旧结果发布。
    void searchPhoto(const std::string& path, const std::function<bool()>& cancelled = {});
    void clearPhotoSearch();
    std::string photoSearchSummary() const;
    std::shared_ptr<Image> search_photo;
    std::shared_ptr<const ImageSearchReport> photo_search;
    std::string search_photo_path;
    // Load a filtered management page with explicit offset and append behavior. Keep UI pagination on
    // published row counts/cursors; these rows are presentation data rather than handles into SDK result
    // storage.
    //
    // 按明确偏移和追加选项加载筛选后的管理页；UI 根据返回条目及游标分页，展示行不借用 SDK 结果句柄。
    void loadGallery(uint32_t offset, const std::string& id, const std::string& group, const std::string& tag, bool append = false);
    void deleteEntry(const std::string& id);
    void updateEntry(const std::string& id, const std::string& group, const std::string& tag);
    void selectReference(const std::string& id);
    void clearReference();
    static constexpr size_t localPhotoLimit = 100;
    void startImport(const std::string& path, const std::string& kind, std::vector<std::string> photos = {});
    std::string imported_photo_id;
    // Process a bounded portion of the current import, updating processed/saved/failed counts. The worker
    // returns to its command queue between steps so cancellation is observable during large imports.
    //
    // 处理当前导入的一段有限工作，并更新处理/成功/失败计数；每步之间返回命令队列，让大批量导入也能响应取消。
    void stepImport();
    // Stop future import steps and release pending input lists. Writes already committed by completed
    // steps remain stored; cancellation does not roll back the whole import.
    //
    // 停止后续导入步骤并释放待处理清单；已完成步骤提交的数据继续保留，取消不回滚整次导入。
    void cancelImport();
    bool importing() const { return importing_; }
    void pauseSearch();
    void enterPausedSearch();
    void toggleMirror();
    char mode() const { return mode_; }
    std::string status = "Ready. Look at the camera.";
    std::shared_ptr<const SearchFrameImage> search_frame_image;
    SearchOverlay search_overlay;
    std::vector<Box> boxes;
    double inference_ms = 0;
    uint64_t gallery_count = 0;
    uint64_t filtered_count = 0;
    uint32_t gallery_offset = 0;
    uint32_t gallery_next_offset = 0;
    bool gallery_has_more = false;
    std::vector<GalleryEntry> gallery_rows;
    std::vector<GalleryEntry> image_matches;
    std::string reference_id;
    std::vector<GalleryEntry> captured_faces;
    std::string result_title;
    std::optional<RecognitionResult> recognition_result;
    std::shared_ptr<const Image> result_frame; // Optional RGBA view for verification/liveness cards.
    // All guided flows expose the same Core JPEG; empty/zero means no image for this result.
    std::vector<uint8_t> result_frame_jpeg;
    uint32_t result_frame_width = 0, result_frame_height = 0;
    // UI acknowledgment counters for successful saves and new guided-flow result dialogs.
    uint64_t saved_capture_generation = 0, flow_result_generation = 0;
    char saved_capture_kind = 0;
    bool result_can_retry = true;
    bool result_passed = false;
    bool comparison_first_ready = false, comparison_second_ready = false;
    std::string comparison_first_path, comparison_second_path, comparison_first_error, comparison_second_error;
    std::optional<float> comparison_similarity;
    std::shared_ptr<Image> image_first, image_second, aligned_preview;
    uint32_t import_saved = 0, import_failed = 0, import_blurry = 0, import_processed = 0, import_total = 0;
private:
    // Consume and copy the terminal Core result before stopping its flow handle. Successful capture
    // becomes a draft; verification/liveness becomes a display result with optional JPEG and scores.
    //
    // 停止流程句柄前读取并复制 Core 终态；成功采集形成待确认草稿，验证/活体形成携带可选 JPEG 与分数的展示结果。
    void finishFlow();
    // Configure and start one SDK capture/liveness/verification run, retiring the preceding flow first.
    // Camera ownership stays with DesktopApp; successful capture still requires explicit confirmation.
    //
    // 先结束旧流程，再配置并启动本轮 SDK 采集/活体/验证；相机仍由 DesktopApp 持有，采集成功后仍须明确确认保存。
    void startFlow(char mode, bool record_video);
    void stageEnrollment(const Feature& feature, char kind);
    void saveReference(const Feature& feature, const std::string& id);
    void recount();
    Session session_;
    bool detailed_detection_ready_ = false;
    Database database_;
    // Separate store for 1:1 captured references. database_ serves the search library.
    std::unique_ptr<Database> captured_database_;
    std::filesystem::path data_directory_;
    Feature reference_{};
    // The source flag tells each store's deletion handler whether to clear the selected reference.
    bool has_reference_ = false, reference_from_captured_ = false;
    char mode_ = 'D';
    bool recording_ = false;
    DemoSettings settings_;
    EnrollmentDraft enrollment_;
    uint64_t enrollment_generation_ = 0; // The UI uses this to show each new draft once.
    char pending_capture_kind_ = 0; // 'C' is 1:1 reference, 'E' is search enrollment, 0 is idle.
    bool result_pending_ = false;
    // Features stay on the workflow thread; UI snapshots receive only previews and comparison scores.
    Feature comparison_first_feature_{}, comparison_second_feature_{};
    bool importing_ = false;
    std::vector<GalleryEntry> import_entries_;
    std::vector<std::string> import_photos_;
};
int64_t monotonicMilliseconds();
}
