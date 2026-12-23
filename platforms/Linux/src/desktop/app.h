#pragma once
#include "workflow.h"
#include "rgbir/settings.h"
#include "rgbir/page.h"
#include "error_ui.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace hiface_linux_demo {
// Owned UI command with value/form payloads and independent navigation/photo-slot request identities.
//
// 独立持有值/表单负载及导航、图片槽位请求标识的 UI 命令。
struct Command {
    std::string type;
    std::vector<std::string> values;
    std::vector<FormField> fields;
    // Request ID for photo search or a comparison slot, in that operation’s own sequence.
    uint64_t request_id = 0;
    // Navigation generation captured when the worker command was queued.
    uint64_t page_generation = 0;
    bool record_video = false;
};
inline bool writesData(const Command& command) {
    const auto& type=command.type;
    return type=="confirm-enrollment" || type=="settings" || type=="metadata" || type=="delete" ||
        type=="import" || type=="import-photo" || type=="mirror" || type=="capture-reference" ||
        type=="reference" || type=="clear-reference" || type=="uvc-save-settings";
}
// UI reads published snapshots; mutable SDK/database state stays on the workflow thread.
//
// UI 读取已发布的状态快照；可变的 SDK 和数据库状态留在工作流线程。
struct ViewState {
    std::shared_ptr<const SearchFrameImage> search_frame_image;
    bool ready = false, importing = false, connected = false, busy = false, failed = false;
    bool can_cancel = false, changing_page = false;
    // Includes queued and executing writes so navigation/read completion cannot release close protection.
    bool writes_pending = false;
    bool camera_stalled = false, search_idle = false;
    std::string fixed_camera_device;
    std::vector<CameraDevice> camera_devices;
    HiFaceStatus initialization_status = HIFACE_STATUS_OK;
    int system_error = 0;
    RuntimeInfo runtime;
    std::string device_time_utc;
    // Settings and search counters acknowledge UI requests. Preview and visual counters trigger redraws.
    uint64_t settings_attempt = 0, photo_search_generation = 0, preview_sequence = 0, visual_revision = 0;
    uint64_t analysis_sequence = 0; // Completed calls, independent of face count and FPS resets.
    bool photo_search_busy = false, pending_enrollment = false;
    uint64_t enrollment_generation = 0;
    // C identifies a 1:1 reference, E identifies a search enrollment, and 0 means no capture.
    char pending_capture_kind = 0, saved_capture_kind = 0;
    uint64_t saved_capture_generation = 0, flow_result_generation = 0;
    uint64_t enrollment_attempt = 0;
    uint64_t metadata_attempt = 0, gallery_attempt = 0, gallery_revision = 0;
    uint32_t gallery_next_offset = 0;
    bool gallery_has_more = false;
    std::string gallery_query_id;
    bool flow_result_pending = false;
    bool flow_result_can_retry = true;
    bool flow_result_passed = false;
    std::optional<RecognitionResult> recognition_result;
    std::shared_ptr<const Image> flow_result_frame; // Shared unchanged between workflow and result card.
    std::string result_title;
    std::vector<GalleryEntry> captured_faces;
    bool comparison_first_ready = false, comparison_second_ready = false;
    bool comparison_first_processing = false, comparison_second_processing = false;
    std::string comparison_first_error, comparison_second_error;
    std::optional<float> comparison_similarity;
    std::shared_ptr<Image> search_photo;
    std::shared_ptr<const ImageSearchReport> photo_search;
    std::string search_photo_path;
    uint32_t import_saved = 0, import_failed = 0, import_blurry = 0, import_processed = 0, import_total = 0;
    std::string status = "Starting SDK...", camera, device = "/dev/video0", reference, data_directory, demo_features;
    char mode = 'D';
    uint64_t count = 0, filtered_count = 0;
    uint32_t gallery_offset = 0;
    double milliseconds = 0, fps = 0, analysis_fps = 0;
    DemoSettings settings;
    RgbIrSettings rgbir_settings;
    bool rgbir_available = false;
    std::shared_ptr<const RgbIrView> rgbir;
    uint64_t rgbir_settings_attempt = 0;
    std::string rgbir_settings_error;
    std::shared_ptr<CameraFrame> frame;
    std::shared_ptr<Image> image_first, image_second, aligned_preview;
    std::shared_ptr<const Image> detection_photo;
    std::vector<Box> boxes;
    // Live overlays are immutable and shared across preview-only snapshots.
    //
    // 实时叠加层不可变；仅更新预览时共享它，不反复复制轮廓和标签。
    std::shared_ptr<const std::vector<Box>> camera_boxes;
    // Overlays carry the source time, camera generation, and preview size to reject incompatible frames.
    int64_t overlay_frame_ms = 0, search_score_until_ms = 0;
    uint64_t overlay_capture_generation = 0;
    int overlay_preview_width = 0, overlay_preview_height = 0;
    // A new selection can replace pending navigation while the camera closes.
    bool canOpenFeature() const {
        return ready && !importing && !writes_pending && (!busy || changing_page);
    }
    const std::vector<Box>& liveBoxes() const { return camera_boxes ? *camera_boxes : boxes; }
    // A slow analysis can outlive a score while the preview and its geometry are still fresh.
    bool expireSearchScore(int64_t now) {
        if (!camera_boxes || !search_score_until_ms || now < search_score_until_ms) return false;
        auto pending = std::make_shared<std::vector<Box>>();
        pending->reserve(camera_boxes->size());
        const bool interval = status == searchSuccess;
        if (!interval) status = settings.search_multi ? "" : "Searching...";
        for (const auto& box : *camera_boxes) {
            pending->push_back({box.x, box.y, box.width, box.height, interval ? "" : status});
            pending->back().search_mark = SearchMark::Pending;
        }
        camera_boxes = std::move(pending);
        search_score_until_ms = 0;
        return true;
    }
    // Accept overlays only while their analysis, preview, camera binding, and dimensions still agree.
    bool overlayFresh(int64_t now, int64_t preview_frame_ms, uint64_t generation, const CameraFrame* preview = nullptr) const {
        return overlay_frame_ms > 0 && now >= overlay_frame_ms && now-overlay_frame_ms <= 1200 &&
            now >= preview_frame_ms && now-preview_frame_ms <= 500 && overlay_capture_generation == generation &&
            (!preview || (preview->width == overlay_preview_width && preview->height == overlay_preview_height));
    }
    std::vector<GalleryEntry> gallery;
    std::vector<GalleryEntry> image_matches;
};
// The capture thread owns V4L2 and continuously publishes only its newest frame.
// The workflow thread owns the SDK/database and analyzes snapshots independently,
// so a slow model call cannot reduce the live-preview cadence.
//
// 采集线程持有 V4L2 并持续发布最新帧；工作流线程持有 SDK/数据库并独立分析快照，
// 因此缓慢的模型调用不会降低实时预览的刷新频率。
class DesktopApp {
public:
    DesktopApp(std::string models, std::string database, std::string device, bool smoke, std::string assets = {});
    ~DesktopApp();
    // Queue a UI command under mutex_ and assign its page/photo/slot lifetime. Navigation supersedes
    // cancellable work while admitted writes retain close protection; repeated ordinary commands are
    // bounded by the queue policy.
    //
    // 在 mutex_ 内排入 UI 命令，并记录页面/图片/槽位代次；导航作废可取消任务，已接纳写入继续保留关闭保护，普通重复命令受队列策略限制。
    void post(Command command);
    // Combine the latest workflow state with the newest capture snapshot for UI rendering. Suppress stale
    // overlays when camera generation, dimensions, or source timestamps no longer agree.
    //
    // 合并最新工作流状态与采集快照供 UI 绘制；相机代次、尺寸或来源时间不再匹配时，隐藏过期叠加层。
    std::shared_ptr<const ViewState> snapshot();
private:
    // Generation-tagged camera configuration transferred from workflow to capture, including independent
    // preview/analysis dimensions and temporary lighting policy.
    //
    // 从工作流传到采集线程的带代次相机配置，包含独立预览/分析尺寸及临时补光策略。
    struct CaptureRequest {
        uint64_t generation = 0;
        bool open = false, search = false, search_idle = false;
        // Monotonic deadline in milliseconds for white-light feedback; zero leaves it off.
        int64_t white_light_until = 0;
        std::string device, preview_device;
        // Analysis-stream request, separate preview-stream request, then final display dimensions.
        int width = 640, height = 480, fps = 25, rotation = 0;
        int zoom_percent = 100;
        int preview_width = 1280, preview_height = 720;
        int preview_output_width = 576, preview_output_height = 1024;
        bool mjpeg = false;
    };
    // Capture-thread snapshot of newest preview/analysis frames, cadence, health, and configuration
    // generation. Freshness checks prevent stale frames from appearing connected.
    //
    // 采集线程发布的最新预览/分析帧、节奏、健康及配置代次快照，通过时效检查避免旧帧伪装仍连接。
    struct CaptureState {
        static constexpr int64_t frame_timeout_ms = 3000;
        bool active = false, ready = false, dual_preview = false;
        // Preview and analysis advance independently within a camera configuration generation.
        uint64_t sequence = 0, analysis_sequence = 0, generation = 0;
        int64_t last_frame_ms = 0, last_analysis_ms = 0;
        double fps = 0;
        std::string description = "Camera disconnected", error;
        std::shared_ptr<CameraFrame> frame, analysis_frame;
        bool hasFreshFrames(int64_t now) const {
            return ready && frame && analysis_frame && now - last_frame_ms < frame_timeout_ms
                && now - last_analysis_ms < frame_timeout_ms;
        }
        bool stalled(int64_t now) const { return active && ready && !hasFreshFrames(now); }
    };
    // Own V4L2 and board lighting on the capture thread, honoring configuration generations and stop
    // requests. Publish only recent preview/analysis frames so model latency cannot build a camera-frame
    // backlog.
    //
    // 在采集线程持有 V4L2 与板级灯控，按配置代次和停止请求运行；只发布近期预览/分析帧，避免模型延迟造成相机帧积压。
    void captureLoop();
    // Submit a new camera configuration generation and wait for the capture thread acknowledgment or
    // shutdown. Device access stays on the capture thread; never call this while holding mutex_ elsewhere.
    //
    // 提交新的相机配置代次，等待采集线程确认或退出；设备访问仍在采集线程执行，调用时不能在外层重复持有 mutex_。
    void configureCapture(const std::string& device, const DemoSettings& settings, bool open, bool search = false);
    void setCapturePolicy(bool idle, int64_t white_light_until);
    CaptureState captureSnapshot();
    void run(const std::string& models, const std::string& database, std::string device, bool smoke, const std::string& assets);
    // Set the shared stop predicate under mutex_ and wake both workers. Destruction joins the workers
    // afterward, keeping their shared state alive until cleanup has completed.
    //
    // 在 mutex_ 内设置共享停止条件并唤醒两个线程；析构随后等待线程退出，确保清理完成前共享状态仍然有效。
    void requestStop();
    // Read outside the mutex by capture and SDK work; written under mutex_ for the condition variables.
    std::atomic<bool> stopping_{false};
    std::atomic<bool> take_photo_{false};
    // Latest offline photo-search request; a new photo makes older search results obsolete.
    std::atomic<uint64_t> photo_generation_{0};
    // Navigation lifetime checked before the workflow publishes page-specific results.
    std::atomic<uint64_t> page_generation_{0};
    // Count queued and executing writes independently of the latest navigation/read request.
    //
    // 待执行和执行中的写入独立计数，切页或读取请求不能提前解除关闭保护。
    std::atomic<unsigned> pending_writes_{0};
    // Each image slot has its own request counter so selecting A does not invalidate B.
    std::atomic<uint64_t> comparison_generations_[2]{};
    bool smoke_ = false;
    std::mutex mutex_;
    std::condition_variable capture_changed_;
    std::condition_variable work_changed_;
    std::vector<Command> commands_;
    std::shared_ptr<const ViewState> state_ = std::make_shared<ViewState>();
    std::shared_ptr<const RgbIrView> rgbir_view_;
    CaptureRequest capture_request_;
    CaptureState capture_state_;
    // Last camera configuration handled, including failed opens; configureCapture waits for this acknowledgment.
    uint64_t capture_completed_ = 0;
    // Changes to non-preview state trigger a redraw even when no new camera frame arrives.
    uint64_t visual_revision_ = 0;
    std::thread capture_worker_, worker_;
};
}
