#pragma once
#include "camera.h"
#include "worker_commands.h"
#include "data_exchange.h"
#include "demo_service.h"
#include <windows.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace hiface_demo {
constexpr UINT kFrameReady = WM_APP + 1;
struct ComparisonPhoto {
    std::filesystem::path filename;
    std::shared_ptr<const Image> preview;
    std::string error;
    uint64_t request = 0;
    bool preparing = false, ready = false;
};
struct CapturedPhoto {
    explicit CapturedPhoto(Image image);
    Image original, display;
};
using FaceThumbnails=std::unordered_map<std::string,std::shared_ptr<const Image>>;
struct GalleryRows {
    std::vector<Person> people;
    FaceThumbnails photos;
};
inline const std::shared_ptr<const GalleryRows>& emptyGalleryRows() {
    static const auto empty=std::make_shared<const GalleryRows>();
    return empty;
}
// Published UI state shared through const snapshots. Images and display metadata may outlive a worker
// iteration, while SDK handles, features, camera objects, and mutable database state remain on the worker
// thread.
//
// 通过 const 快照发布给 UI 的状态；图像与展示资料可跨工作线程迭代保留，SDK 句柄、特征、相机对象和可变数据库状态留在工作线程。
struct Snapshot {
    Settings settings;
    std::shared_ptr<const CameraList> camera_list;
    std::shared_ptr<const Image> preview;
    std::shared_ptr<const Image> detection_photo;
    std::shared_ptr<const CapturedPhoto> captured;
    Update update;
    std::shared_ptr<const Image> search_photo; // BGRA for the native view / 供原生视图显示的 BGRA。
    std::filesystem::path search_file;
    std::shared_ptr<const ImageSearchResult> image_search;
    std::shared_ptr<const GalleryRows> gallery_rows=emptyGalleryRows();
    std::shared_ptr<const std::vector<std::string>> reference_ids=std::make_shared<const std::vector<std::string>>();
    std::shared_ptr<const FaceThumbnails> reference_photos;
    std::string reference_id;
    std::optional<RecognitionResultText> recognition_result;
    std::shared_ptr<const Image> flow_frame; // Full terminal frame in display-ready BGRA.
    std::filesystem::path flow_video; // Only the saved path crosses the worker boundary.
    std::optional<float> comparison_similarity;
    std::array<ComparisonPhoto, 2> comparison_photos;
    bool enrollment_photo = false;
    // Monotonic completion number lets the UI open each guided-flow result dialog once.
    uint64_t flow_completion = 0;
    bool flow_passed = false;
    bool pending_reference = false;
    // Whole-library count, filtered management count, and current camera-search scope size.
    uint64_t total = 0, filtered = 0, search_population = 0;
    // Command completion, photo-search request, and view lifetime use separate counters.
    uint64_t completed_command = 0, search_generation = 0, view_generation = 0;
    uint64_t controls_revision = 0;
    uint64_t import_command = 0;
    std::optional<ImportProgress> import_progress;
    std::string import_source;
    // Monotonic stamps for checking freshness separately for the preview and its analysis.
    int64_t preview_at_ms = -1, analysis_at_ms = -1;
    bool gallery_more = false;
    bool error = false, pending_enrollment = false;
    bool camera_open = false, busy = false, importing = false, flow_active = false, paused = false, has_reference = false, fatal = false;
    double capture_fps = 0, analysis_fps = 0, inference_ms = 0;
};
// One worker owns SDK, database, and camera resources; the UI submits bounded commands.
//
// 工作线程统一管理 SDK、数据库和相机资源；UI 通过有界队列提交命令。
class App {
public:
    HWND window = nullptr;
    std::filesystem::path database;
    void requestCameraRefresh();
    void requestReferencePhotos(const std::vector<std::string>& ids,uint64_t view);
    // Admitted commands advance the epoch; typing an ID query invalidates immediately.
    // The worker checks this before publishing or writing.
    //
    // 命令入队后推进代次；ID 输入立即失效旧查询。工作线程在发布/写库前检查。
    std::atomic<uint64_t> generation{0};
    // Coalesce snapshots into one pending UI message. The UI reads the latest snapshot when it runs.
    std::atomic<bool> notification_pending{false};
    // Visibility is independent of import/write generations. The worker releases camera resources and
    // rejects in-flight camera results while minimized, locked, or sleeping.
    void setCameraSuspended(bool suspended);
    bool cameraSuspended() const { return camera_suspended_.load(); }
    ~App();
    // Start the worker once after window and database are configured. The worker creates its own native
    // resources; pair this with stop() before destroying the UI that receives notifications.
    //
    // 配置 window 与 database 后启动一次工作线程；原生资源由该线程创建，销毁接收通知的 UI 前须配对调用 stop()。
    void start();
    // Invalidate in-flight view work, wake the queue, and join the worker. Shutdown waits for worker-owned
    // camera/SDK/database cleanup before the UI may release its window and COM state.
    //
    // 作废在途页面任务、唤醒队列并等待工作线程退出；待其相机、SDK 与数据库清理完成后，UI 才可释放窗口和 COM 状态。
    void stop();
    // Submit a value snapshot and return its admitted sequence for UI acknowledgment. Admission may throw
    // when unavailable/full; view generations advance only after admission, so callers must handle failure
    // before treating a new run as active.
    //
    // 提交值快照并返回已接纳序号，供 UI 确认完成；线程不可用或队列满时可能抛错，页面代次仅在接纳后推进，调用方须先处理入队失败。
    uint64_t enqueue(Command command);
    // Stop only the currently published import; its confirmed batches remain saved.
    // A later import has a different command sequence and cannot inherit this request.
    //
    // 仅停止当前已发布的导入；已提交批次保留，后续导入的命令序号不同，不继承停止请求。
    bool requestImportStop();
    // Read the latest shared snapshot under a short lock, then render without holding that lock. Existing
    // snapshots remain alive for their readers and expose no direct SDK access.
    //
    // 在短锁内取得最新共享快照，释放锁后再绘制；读者持有的旧快照仍然有效，不通过快照直接访问 SDK。
    std::shared_ptr<const Snapshot> current();
    void requestPhoto() { take_photo_ = true; }
private:
    std::atomic<bool> take_photo_{false};
    std::atomic<bool> stopping_{false};
    std::atomic<bool> active_{false};
    std::atomic<bool> camera_suspended_{false};
    std::atomic<uint64_t> camera_epoch_{0};
    std::atomic<uint64_t> stopped_import_{0};
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool camera_refresh_requested_ = false;
    struct ReferencePhotoRequest { std::vector<std::string> ids; uint64_t view; };
    std::optional<ReferencePhotoRequest> reference_photo_request_;
    WorkerCommands commands_;
    // Replaced under mutex_ by publish(); existing readers keep their previous snapshot alive.
    std::shared_ptr<const Snapshot> snapshot_ = std::make_shared<Snapshot>();
    // Worker-only publication: copy state before taking the queue lock, swap the snapshot pointer, and
    // coalesce native UI notifications. A notification means read current(), not one message per processed
    // frame.
    //
    // 仅由工作线程发布：先复制状态，再短暂加锁交换快照，并合并原生 UI 通知；收到通知后读取 current()，不依赖每帧都有一条消息。
    void publish(Snapshot& state, bool frame_only = false);
    // Own native resources inside the worker scope, serialize UI commands, and process preview/inference
    // between commands. Check view and photo-request generations before exposing asynchronous results or
    // applying cancellable work.
    //
    // 在工作线程作用域内持有原生资源，串行执行 UI 命令并穿插预览/推理；发布异步结果或执行可取消任务前检查页面及图片请求代次。
    void run();
};
std::shared_ptr<const Image> bgraImage(Image image);
}
