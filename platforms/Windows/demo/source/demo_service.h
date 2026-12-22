#pragma once
#include "types.h"
#include "image_search.h"
#include <chrono>
namespace hiface_demo {
inline int64_t flowClockMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
constexpr int64_t kCaptureHoldMs = 1000;
// Hold the last changed Core prompt and one monotonic deadline for the full action sequence, including
// temporary face loss between steps. This countdown is presentation only.
//
// 保留最近变化的 Core 提示及整个动作序列共用的单调截止时间，包含步骤间短暂丢脸；倒计时仅用于展示。
struct GuidedFlowProgress {
    HiFaceFlowEventV1 last{};
    // steady_clock milliseconds; zero means no action-sequence countdown is active.
    int64_t deadline_ms = 0;
    // Start only on Core's stable frontal hold; losing pose/face/stability resets the visual countdown.
    int64_t capture_deadline_ms = 0;

    void observe(const HiFaceFlowEventV1& event, int64_t now_ms, bool capture = false) {
        if (event.kind != HIFACE_FLOW_EVENT_PROGRESS) return;
        last = event;
        if (capture && event.stage == HIFACE_STAGE_HOLD_STILL) {
            if (!capture_deadline_ms) capture_deadline_ms = now_ms + kCaptureHoldMs;
        } else capture_deadline_ms = 0;
        if (!event.has_action) deadline_ms = 0;
        else if (!deadline_ms && event.stage == HIFACE_STAGE_PERFORM_ACTION &&
                 event.step_count > 0 && event.step_count <= static_cast<int32_t>(HIFACE_MAX_FACE_FLOW_ACTIONS))
            deadline_ms = now_ms + HIFACE_FLOW_DEFAULT_ACTION_TIMEOUT_MS * event.step_count;
    }
};

// SDK frame-update value extended with localized guidance and its visual action deadline for the Demo
// worker/UI boundary.
//
// 在 SDK 帧更新值上补充本地化引导及展示动作截止时间，供 Demo 工作线程/UI 边界传递。
struct Update : hiface::FrameUpdate {
    std::string message;
    // Stable guidance without per-frame scores/countdowns, suitable for deduplicated offline speech.
    std::string speech;
    uint32_t speech_step = 0;
    int64_t action_deadline_ms = 0;
    int64_t capture_deadline_ms = 0;
};
struct RecognitionResultText {
    std::string title, reference_id, reason, similarity, liveness;
};
RecognitionResultText recognitionResultText(const HiFaceFlowResultV1& result, bool verification, std::string reference_id);
std::string flowOutcomeText(HiFaceFlowOutcomeV1 outcome);
bool isFrontal(const HiFaceFaceV1& face);
std::string detectionLabel(const HiFaceFaceV1& face);
bool searchFaceAccepted(const Update& update, const HiFaceSearchCameraFaceV1& face);
std::string searchFaceText(const Update& update, const HiFaceSearchCameraFaceV1& face, bool multi_search = false);
std::string bestSearchMatchCaption(const Update& update, bool include_liveness);
std::string bestSearchScoreCaption(const Update& update, bool include_liveness, bool chinese = false);
std::string searchStatusText(const Update& update, bool multi_search = false);
// Worker-thread SDK calls and presentation text. Capture only returns a draft;
// App confirms persistence through EnrollmentDraft or ReferenceDraft.
//
// 工作线程中的 SDK 调用和展示文案；采集只返回草稿，App 确认后才保存。
class DemoService {
public:
    explicit DemoService(const std::filesystem::path& database);
    // Start the configured SDK capture/liveness/verification flow on the worker and reset the visual
    // progress accumulator. The App retains responsibility for camera readiness and cancelling obsolete
    // page work.
    //
    // 在工作线程启动配置好的 SDK 采集/活体/验证流程，并重置展示进度；相机就绪及旧页面任务取消仍由 App 管理。
    void startFlow(const FlowOptions& options);
    // Cancel the current SDK flow and clear its cached visual countdown. This does not confirm or persist
    // an enrollment draft; the App owns that separate lifetime.
    //
    // 取消当前 SDK 流程并清空展示倒计时缓存；此操作不确认或保存录入草稿，草稿由 App 独立管理。
    void cancelFlow();
    bool flowActive() const { return client_.flowActive(); }
    // Synchronously borrow a worker-owned frame and translate structured SDK output to display values. The
    // freshness callback can suppress obsolete work; skipped/cancelled updates are distinct from terminal
    // pass/reject results, and no person is saved here.
    //
    // 同步借用工作线程持有的帧，将 SDK 结构化输出转成展示值；有效性回调可阻止过期任务，跳帧/取消与终态通过/拒绝不同，此处不保存人员。
    Update process(const CameraFrame& frame, const std::function<bool()>& is_current = {}, bool multi_search = false);
    Update detectDetailed(const Image& image, uint32_t maximum, bool detailed);
    std::optional<ImageSearchResult> searchImage(const Image& image, const std::function<bool()>& current = {}) {
        return searchPhoto(client_, database_, image, current);
    }
    void loadAllModels() { client_.loadAllModels(); }
    void setLiveness(bool enabled) { client_.setLiveness(enabled); }
    void configureSearch(const SearchOptions& options) { client_.configureSearch(options); }
    void pauseSearch(bool paused) { client_.pauseSearch(paused); }
    void releaseMemory() { database_.releaseMemory(); client_.pauseSearch(true); }
    void configureDetection(uint32_t maximum, bool detailed) { client_.configureDetection(maximum, detailed); }
    void useSearch(bool enabled) { client_.useSearch(enabled); }
    std::vector<HiFaceFaceV1> detect(const Image& image) { return client_.detect(image); }
    Image capturePreview(const Image& image) { return client_.capture(image).preview; }
    Feature capture(const Image& image) { return client_.extractFeature(image); }
    CaptureResult captureWithPreview(const Image& image) { return client_.capture(image, true); }
    // Require exactly one detected face before accepting an album enrollment sample, including detections
    // whose extraction failed. Return an owned capture preview/feature draft; explicit confirmation still
    // controls persistence.
    //
    // 相册录入要求检测结果恰有一张脸，提取失败的人脸也计数；返回独立持有的预览/特征草稿，保存仍须明确确认。
    CaptureResult captureEnrollmentImage(const Image& image);
    void saveFeature(const std::string& id, const Feature& feature) { client_.saveFeature(id, feature); }
    std::vector<std::pair<std::string, float>> query(const Feature& feature) { return client_.query(feature); }
    uint64_t count() const { return client_.count(); }
    HiFaceSessionHandle nativeHandle() const { return client_.nativeHandle(); }
private:
    hiface::Client client_;
    Gallery database_;
    GuidedFlowProgress progress_;
    FlowKind flow_kind_ = FlowKind::Capture;
};
void runSelfTest();
void runDatasetSelfTest(const std::filesystem::path& dataset);
}
