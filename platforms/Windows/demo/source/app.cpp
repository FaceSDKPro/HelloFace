#include "ui_language.h"
#include "app.h"
#include "win_util.h"
#include "enrollment_draft.h"
#include "search_power.h"
#include "workflow_state.h"
#include "face_photo_store.h"
#include "image_download.h"
#include "import_presentation.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace hiface_demo {
static Image toBgra(Image image) {
    for (size_t i = 0; i + 3 < image.rgba.size(); i += 4) std::swap(image.rgba[i], image.rgba[i + 2]);
    return image;
}
std::shared_ptr<const Image> bgraImage(Image image) { return std::make_shared<const Image>(toBgra(std::move(image))); }
CapturedPhoto::CapturedPhoto(Image image) : original(std::move(image)), display(toBgra(original)) {}
App::~App() { stop(); }
void App::requestCameraRefresh() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        camera_refresh_requested_ = true;
    }
    changed_.notify_one();
}
void App::requestReferencePhotos(const std::vector<std::string>& ids,uint64_t view) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        reference_photo_request_=ReferencePhotoRequest{ids,view};
    }
    changed_.notify_one();
}
void App::setCameraSuspended(bool suspended) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if(camera_suspended_.exchange(suspended)!=suspended)++camera_epoch_;
    }
    changed_.notify_one();
}
void App::start() {
    active_ = true;
    try { worker_ = std::thread([this] { run(); }); } catch (...) { active_ = false; throw; }
}
void App::stop() {
    {
        // Update the wait predicate under the same mutex used by the worker entering wait().
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        ++generation;
    }
    changed_.notify_all();
    if (worker_.joinable()) worker_.join();
}
uint64_t App::enqueue(Command command) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_ || !active_) throw std::runtime_error("Demo worker is unavailable; check the diagnostic log and restart");
    const auto sequence = commands_.push(std::move(command), generation);
    changed_.notify_one(); return sequence;
}
bool App::requestImportStop() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!snapshot_->importing || !snapshot_->import_command) return false;
    stopped_import_ = snapshot_->import_command;
    return true;
}
std::shared_ptr<const Snapshot> App::current() { std::lock_guard<std::mutex> lock(mutex_); return snapshot_; }
void App::publish(Snapshot& state, bool frame_only) {
    if (!frame_only) ++state.controls_revision;
    // Large gallery pages and previews are immutable and shared across notifications.
    auto next = std::make_shared<const Snapshot>(state);
    { std::lock_guard<std::mutex> lock(mutex_); snapshot_.swap(next); }
    if (!notification_pending.exchange(true) && !PostMessageW(window, kFrameReady, 0, 0))
        notification_pending = false; // Retry on the next snapshot if the message queue was full. / 投递失败时允许下次快照重试。
}
// Worker main loop: serial commands first, then preview/inference. SDK handles,
// drafts and database writes never cross to the UI thread.
//
// 工作线程先处理命令，再预览/分析；SDK 句柄、采集草稿及数据库写入均留在此线程。
void App::run() {
    Snapshot state;
    try {
        ComApartment com;
        Gallery gallery(database);
        // External databases must not read, replace or invalidate this Demo's local portraits.
        //
        // 外部数据库不读取、替换或清理本 Demo 默认人脸库的头像。
        const auto gallery_photos = FacePhotoStore::libraryForDatabase(database);
        std::unique_ptr<DemoService> sdk;
        std::unique_ptr<Camera> camera;
        std::unique_ptr<CapturedReferences> references;
        std::string reference_store_error;
        auto set_reference_ids = [&](std::vector<std::string> ids) {
            if (*state.reference_ids!=ids)
                state.reference_ids=std::make_shared<const std::vector<std::string>>(std::move(ids));
        };
        auto load_references = [&] {
            try {
                if (!references) references = std::make_unique<CapturedReferences>(FacePhotoStore::databasePath(FacePhotoStore::Library::Reference));
                set_reference_ids(references->ids());reference_store_error.clear();
            } catch(const std::exception&) {
                references.reset();set_reference_ids({});reference_store_error=demoErrorMessage(std::current_exception());
            }
        };
        auto reference_store = [&]() -> CapturedReferences& {
            if(!references)throw std::runtime_error(uiText(u8"采集参考库不可用，原文件保留：")+reference_store_error);
            return *references;
        };
        // Separate unsaved 1:1 reference and search-library enrollment drafts.
        ReferenceDraft reference_draft;
        // Static comparison keeps SDK feature vectors on the worker. Snapshots carry only previews and scores.
        std::array<std::optional<Feature>, 2> comparison_features;
        std::optional<Image> enrollment_source;
        // Selected 1:1 feature stays on the worker; snapshots expose only its Face ID.
        std::string reference;
        EnrollmentDraft enrollment;
        auto clear_enrollment = [&] {
            enrollment.clear();
            state.pending_enrollment = state.enrollment_conflict = false;
            state.conflict_id.clear();
        };
        auto clear_reference = [&] {
            reference_draft.clear(); state.pending_reference = false;
        };
        auto clear_flow_result = [&] {
            state.recognition_result.reset(); state.flow_frame.reset(); state.flow_video.clear();
        };
        GalleryListing listing;
        std::string enrollment_notice;
        std::shared_ptr<const Image> search_source;
        // Owned offline photo-search display retained during a temporary visit to library management,
        // with its original request generation.
        //
        // 临时进入人脸库管理时保留的独立离线图片搜索展示，携带原始请求代次。
        struct SuspendedPhoto {
            std::shared_ptr<const Image> source, photo;
            std::shared_ptr<const ImageSearchResult> result;
            std::filesystem::path file;
            uint64_t generation = 0;
        };
        std::optional<SuspendedPhoto> suspended_photo;
        load_references();
        auto refresh = [&](bool append = false, bool preserve_loaded = false) {
            const auto loaded = preserve_loaded ? state.gallery_rows->people.size() : 0;
            state.total = gallery.count();
            const auto& search = state.settings.search;
            state.search_population = search.group.empty() && search.tag.empty() ? state.total : gallery.count(search.group, search.tag);
            if (state.settings.page == Page::Gallery) {
                auto rows=std::make_shared<GalleryRows>();
                auto load_photo = [&](const std::string& id) {
                    if (auto photo = gallery_photos ? FacePhotoStore::load(id, *gallery_photos) : nullptr) rows->photos[id] = bgraImage(*photo);
                    else rows->photos.erase(id);
                };
                if (append) {
                    rows->photos=state.gallery_rows->photos;
                    listing.append(gallery,load_photo);
                } else {
                    listing.reset(gallery, state.settings.query_id, state.settings.filter_group, state.settings.filter_tag);
                    while (listing.more && listing.people.size() < loaded) listing.append(gallery);
                    for (const auto& person : listing.people) load_photo(person.id);
                }
                rows->people=listing.people;
                state.gallery_rows=std::move(rows); state.filtered = listing.filtered;
                state.gallery_more = listing.more;
            } else {
                listing = {}; state.gallery_rows=emptyGalleryRows(); state.filtered = state.total; state.gallery_more = false;
            }
        };
        // Create inference resources on demand; metadata-only operations use the gallery directly.
        //
        // 按需创建推理资源；仅修改资料的操作直接使用人脸库。
        auto ensure = [&]() -> DemoService& {
            if (!sdk) sdk = std::make_unique<DemoService>(database);
            return *sdk;
        };
        // Navigation invalidates transient captures; returning from the gallery may restore
        // the offline photo search. Reapplying search parameters preserves an explicit pause.
        //
        // 切页清理临时采集；从图库返回时恢复图片搜索；搜索页应用参数保留主动暂停状态。
        auto apply = [&](const Settings& settings) {
            const bool keep_paused = state.settings.page == Page::Search && settings.page == Page::Search && state.paused;
            const bool returning_to_photo = state.settings.page == Page::Gallery && settings.page == Page::ImageSearch;
            if (state.settings.page == Page::ImageSearch && settings.page == Page::Gallery)
                suspended_photo = SuspendedPhoto{search_source, state.search_photo, state.image_search, state.search_file, state.search_generation};
            else if (state.settings.page != settings.page && !returning_to_photo) suspended_photo.reset();
            std::exception_ptr setup_failure;
            if (sdk) try {
                sdk->cancelFlow();
                if (settings.parameters_valid) {
                    // Camera search requires the identity score to meet the configured threshold (0.80 by default).
                    if (settings.page == Page::Search) sdk->configureSearch(settings.search);
                    if (usesCamera(settings.page) && settings.page != Page::CameraSettings)
                        sdk->configureDetection(settings.detection_max, settings.detailed && settings.page == Page::Detection);
                }
                sdk->useSearch(settings.parameters_valid && settings.page == Page::Search);
                sdk->pauseSearch(keep_paused);
            } catch (...) {
                // A failed SDK transition may have already stopped or changed its mode.
                // Retire those owners, finish the page transition below, then report the original error.
                //
                // SDK 失败前可能已改变模式；释放旧会话和相机，完成页面状态切换后再报告原错误。
                setup_failure = std::current_exception();
                camera.reset(); sdk.reset();
            }
            if (!usesCamera(settings.page) || state.settings.page != settings.page) camera.reset();
            if (state.settings.page != settings.page) {
                state.reference_photos.reset();
                clear_enrollment(); clear_reference();
                comparison_features = {}; state.comparison_photos = {}; state.comparison_similarity.reset();
                enrollment_source.reset(); state.enrollment_photo = false;
                if (settings.page == Page::Verification || state.settings.page == Page::Verification) {
                    reference.clear(); state.has_reference = false; state.reference_id.clear();
                }
                state.preview.reset(); state.captured.reset(); state.update = {};
                state.image_search.reset(); state.search_photo.reset(); search_source.reset(); state.search_file.clear();
                state.capture_fps = state.analysis_fps = state.inference_ms = 0;
            }
            state.preview_at_ms = state.analysis_at_ms = -1;
            clear_flow_result();
            state.settings = settings; state.flow_active = false; state.paused = keep_paused;
            if (returning_to_photo && suspended_photo) {
                search_source = std::move(suspended_photo->source); state.search_photo = std::move(suspended_photo->photo);
                state.image_search = std::move(suspended_photo->result); state.search_file = std::move(suspended_photo->file);
                state.search_generation = suspended_photo->generation; suspended_photo.reset();
            }
            state.camera_open = bool(camera);
            if (setup_failure) {
                state.preview.reset(); state.update = {};
                state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                std::rethrow_exception(setup_failure);
            }
            refresh();
        };
        bool cameras_need_scan = true;
        auto refresh_cameras = [&] {
            cameras_need_scan = false;
            auto list = std::make_shared<CameraList>();
            try {
                list->devices = Camera::devices();
                writeLog("Enumerated cameras=" + std::to_string(list->devices.size()));
            } catch (const std::exception& error) {
                writeLog(error.what());
                if (state.camera_list) list->devices = state.camera_list->devices;
                list->error = demoErrorMessage(std::current_exception(), uiText(u8"刷新摄像头失败："));
            }
            const auto& previous = state.camera_list;
            if (previous && previous->error == list->error &&
                std::equal(previous->devices.begin(), previous->devices.end(), list->devices.begin(), list->devices.end(),
                    [](const CameraDevice& a, const CameraDevice& b) { return a.name == b.name && a.symbolic_link == b.symbolic_link; }))
                return;
            state.camera_list = std::move(list);
        };
        refresh();
        if (state.update.message.empty()) state.update.message = uiText(u8"选择功能和摄像头后打开；图片和人脸库功能无需摄像头");
        publish(state);
        // Camera-flow ownership follows the command generation that started it.
        uint64_t flow_generation = 0;
        auto last_frame = std::chrono::steady_clock::now(), metric_time = last_frame;
        auto notice_until = last_frame;
        // Independent steady-clock deadlines let preview and SDK analysis use different rates.
        auto next_search_preview = last_frame, next_search_analysis = last_frame;
        SearchPreviewPower search_power;
        std::string notice;
        uint64_t analyzed = 0, previous_captured = 0;
        const auto update_frame_rates = [&] {
            const auto seconds = std::chrono::duration<double>(last_frame - metric_time).count();
            if (seconds < 1) return;
            const auto captured = camera->capturedFrames();
            state.capture_fps = (captured - previous_captured) / seconds;
            state.analysis_fps = analyzed / seconds;
            previous_captured = captured;
            analyzed = 0;
            metric_time = last_frame;
        };
        CameraFrame frame; // The worker owns this buffer and the SDK borrows it synchronously.
        bool suspended = false;
        uint64_t camera_epoch = 0;
        std::optional<Settings> resume_camera;
        uint64_t resume_generation = 0;
        while (!stopping_) {
            if (camera_epoch != camera_epoch_) {
                const bool was_suspended = suspended;
                camera_epoch = camera_epoch_;
                suspended = camera_suspended_;
                // Even a minimize/restore pair completed during inference must retire that session.
                if ((suspended || !was_suspended) && usesCamera(state.settings.page)) {
                    // Continuous pages may reconnect; one-shot flows require an explicit new attempt.
                    if (camera && !isCapturePage(state.settings.page) && !isFaceFlowPage(state.settings.page)) {
                        resume_camera = state.settings; resume_generation = generation;
                    }
                    if (sdk) { sdk->cancelFlow(); sdk->pauseSearch(true); }
                    camera.reset(); state.camera_open = state.flow_active = false;
                    state.preview.reset(); state.update = {};
                    state.preview_at_ms = state.analysis_at_ms = -1;
                    state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                    search_power.reset();
                    state.update.message = uiText(u8"相机已暂停；返回窗口后连续功能恢复，采集/验证请重新开始");
                }
                if (!suspended && resume_camera) {
                    const auto settings = *resume_camera; resume_camera.reset();
                    if (resume_generation == generation && settings.page == state.settings.page) {
                        try {
                            camera = std::make_unique<Camera>(settings.camera_index, settings.camera_link,
                                settings.width, settings.height, settings.page == Page::Search ? SearchPreviewPower::active_preview_fps : 30);
                            if (sdk) {
                                sdk->useSearch(settings.page == Page::Search);
                                sdk->pauseSearch(state.paused);
                            }
                            state.camera_open = true;
                            state.error = false;
                            previous_captured = analyzed = 0; metric_time = last_frame = std::chrono::steady_clock::now();
                            next_search_preview = next_search_analysis = last_frame;
                            state.update = {}; state.update.message = uiText(u8"相机已恢复，等待新结果");
                        } catch (const std::exception&) {
                            camera.reset(); state.camera_open = false; state.error = true;
                            state.update.message = demoErrorMessage(std::current_exception(), uiText(u8"恢复相机失败："));
                        }
                    }
                }
                publish(state);
            }
            if (!camera) frame = {};
            std::optional<Command> command;
            std::optional<ReferencePhotoRequest> thumbnails;
            bool scan_devices = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                if (!camera && commands_.empty()) changed_.wait(lock, [&] {
                    return stopping_ || !commands_.empty() || camera_refresh_requested_ || reference_photo_request_ || camera_epoch != camera_epoch_;
                });
                if (camera_epoch != camera_epoch_) continue;
                command = commands_.take();
                if (!command && !stopping_) scan_devices = std::exchange(camera_refresh_requested_, false);
                if (!command && !scan_devices && !stopping_) thumbnails=std::exchange(reference_photo_request_,std::nullopt);
            }
            if (thumbnails) {
                const auto current=[&] {
                    std::lock_guard<std::mutex> lock(mutex_);
                    return !stopping_ && generation==thumbnails->view && !reference_photo_request_;
                };
                if (state.settings.page!=Page::Recognition || state.view_generation!=thumbnails->view || !current()) continue;
                auto photos=std::make_shared<FaceThumbnails>();
                for (const auto& id:thumbnails->ids) {
                    if (!current()) break;
                    if (state.reference_photos) {
                        const auto cached=state.reference_photos->find(id);
                        if (cached!=state.reference_photos->end()) {photos->emplace(id,cached->second);continue;}
                    }
                    const auto portrait=FacePhotoStore::load(id,FacePhotoStore::Library::Reference);
                    photos->emplace(id,portrait?bgraImage(*portrait):nullptr);
                }
                if (current()) {state.reference_photos=std::move(photos);publish(state);}
                continue;
            }
            if (scan_devices) {
                if (!usesCamera(state.settings.page)) {
                    cameras_need_scan = true;
                    continue;
                }
                refresh_cameras();
                const auto& devices = state.camera_list->devices;
                if (camera && state.camera_list->error.empty() && std::none_of(devices.begin(), devices.end(),
                        [&](const CameraDevice& device) { return device.symbolic_link == state.settings.camera_link; })) {
                    if (sdk) {
                        try { sdk->cancelFlow(); }
                        catch (const std::exception& error) { writeLog(error.what()); sdk.reset(); }
                    }
                    camera.reset();
                    state.camera_open = state.flow_active = false;
                    state.preview.reset();
                    state.preview_at_ms = state.analysis_at_ms = -1;
                    state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                    state.update = {};
                    state.update.message = uiText(u8"摄像头已断开，请选择设备后重试");
                    state.error = true;
                    search_power.reset();
                }
                publish(state);
                continue;
            }
            if (sdk && sdk->flowActive() && flow_generation != generation) {
                sdk->cancelFlow(); state.flow_active = false; state.update.message = uiText(u8"已取消当前流程"); publish(state);
            }
            if (command && !stopping_) {
                search_power.reset();
                next_search_preview = next_search_analysis = std::chrono::steady_clock::now();
                state.busy = true; state.importing = isImportAction(command->action);
                state.import_command = state.importing ? command->sequence : 0;
                state.import_progress = state.importing ? std::optional<ImportProgress>(ImportProgress{}) : std::nullopt;
                state.import_source = state.importing && !command->files.empty() ? command->files.front().filename().u8string() : "";
                state.error = false; publish(state);
                size_t imported = 0;
                auto imported_person = [&](const std::string& id) {
                    if (gallery_photos) FacePhotoStore::remove(id, *gallery_photos);
                    ++imported;
                };
                try {
                    const auto& task = *command;
                    // Page generation cancels old tasks; comparison slots also have independent
                    // request numbers so replacing A cannot cancel the newest B.
                    //
                    // 页面代次拦截旧任务；A/B 各有请求号，换 A 不会误取消 B。
                    auto current = [&] {
                        return !stopping_ && commands_.current(task, generation)
                            && (!isImportAction(task.action) || stopped_import_ != task.sequence);
                    };
                    auto next_import_publish = std::chrono::steady_clock::time_point{};
                    auto last_import_phase = ImportPhase::Reading;
                    auto report_import = [&](const ImportProgress& progress) {
                        // Keep the worker's exact counts, but bound snapshot copies/UI updates to 10 Hz.
                        state.import_progress = progress;
                        const auto now = std::chrono::steady_clock::now();
                        if (now >= next_import_publish || last_import_phase != progress.phase || progress.phase == ImportPhase::Finished) {
                            state.update.message = std::string(importTitle(progress, progress.phase != ImportPhase::Finished)) + " | " + importCounts(progress);
                            publish(state); next_import_publish = now + std::chrono::milliseconds(100);
                            last_import_phase = progress.phase;
                        }
                        return current();
                    };
                    auto begin_flow = [&] {
                        if (!task.settings.parameters_valid) throw std::runtime_error(uiText(u8"请先修正参数，再开始流程"));
                        flow_generation = task.generation;
                        auto options = task.settings.flow;
                        options.reference = reference;
                        // For 1:1 verification, the score must meet the configured threshold (0.80 by default).
                        ensure().startFlow(options);
                        state.flow_active = true;
                        state.update.message = uiText(u8"流程已开始，请正对摄像头");
                        state.update.speech = uiText(u8"请正对镜头");
                        state.update.speech_step = 0;
                    };
                    // Page entry, device switching and retry share the same open/start path.
                    //
                    // 进入页面、切换设备和失败重试复用同一路径；验证页须先选择参考。
                    auto open_camera = [&] {
                        if (camera_suspended_) throw std::runtime_error(uiText(u8"窗口不可见或会话已锁定，返回后重试相机"));
                        if (!task.settings.parameters_valid) throw std::runtime_error(uiText(u8"请先修正参数，再打开摄像头"));
                        if (task.settings.page == Page::Reference) { load_references(); (void)reference_store(); }
                        if (task.settings.page == Page::Verification && reference.empty()) throw std::runtime_error(uiText(u8"请先选择采集基准"));
                        if (cameras_need_scan) refresh_cameras();
                        const auto& devices = state.camera_list->devices;
                        if (devices.empty()) throw std::runtime_error(state.camera_list->error.empty()
                            ? uiText(u8"未找到摄像头，请连接设备后刷新并重试") : state.camera_list->error);
                        auto link = task.settings.camera_link;
                        if (!link.empty() && std::none_of(devices.begin(),devices.end(),
                                [&](const CameraDevice& camera_device){return camera_device.symbolic_link==link;})) {
                            if (task.action != Action::EnterPage)
                                throw std::runtime_error(uiText(u8"摄像头已断开，请选择设备后重试"));
                            link.clear();
                        }
                        if (link.empty()) {
                            const auto preferred = std::find_if(devices.begin(), devices.end(), [&](const CameraDevice& device) {
                                return device.symbolic_link == task.settings.preferred_camera_link;
                            });
                            link = preferred != devices.end() ? preferred->symbolic_link :
                                devices[std::min<size_t>(task.settings.camera_index, devices.size()-1)].symbolic_link;
                        }
                        if (task.settings.page != Page::CameraSettings) ensure();
                        apply(task.settings);
                        if (!current()) return;
                        if (task.settings.page == Page::Enrollment) {
                            clear_enrollment();
                            enrollment_source.reset(); state.enrollment_photo = false;
                            state.captured.reset(); state.preview.reset();
                        }
                        camera.reset(); state.camera_open = false;
                        camera = std::make_unique<Camera>(task.settings.camera_index, link,
                            task.settings.width, task.settings.height, task.settings.page == Page::Search ? SearchPreviewPower::active_preview_fps : 30);
                        if (!current()) { camera.reset(); return; }
                        state.settings.camera_link = std::move(link);
                        state.camera_open = true; previous_captured = analyzed = 0;
                        metric_time = last_frame = std::chrono::steady_clock::now();
                        state.update = {};
                        if (task.settings.page == Page::Reference) { clear_reference(); state.captured.reset(); }
                        if (isCapturePage(task.settings.page) || isFaceFlowPage(task.settings.page)) {
                            begin_flow();
                        } else if (task.settings.page == Page::Search && !enrollment_notice.empty()) {
                            state.update.message = std::move(enrollment_notice); enrollment_notice.clear();
                        }
                    };
                    // A cancelled queued command must not reopen a camera, stage a face or write data.
                    if (current()) { state.view_generation = task.generation; switch (task.action) {
                        case Action::EnterPage: {
                            const auto page = task.settings.page;
                            if (usesCamera(page) && cameras_need_scan) refresh_cameras();
                            if (page == Page::Reference || page == Page::Verification || page == Page::Recognition) load_references();
                            // Clear the previous page even when camera/SDK initialization fails.
                            // open_camera reapplies after lazy SDK creation to configure the new session.
                            //
                            // 先清理旧页面；相机/SDK 初始化失败也留在目标页，SDK 新建后再配置会话。
                            apply(task.settings); state.update = {};
                            if (page == Page::Reference || page == Page::Verification) (void)reference_store();
                            if (!task.settings.parameters_valid)
                                state.update.message = uiText(u8"请修正尚未应用的参数，再打开摄像头开始");
                            else if (page == Page::Verification && !task.settings.reference_id.empty()) {
                                reference=reference_store().feature(task.settings.reference_id);
                                state.reference_id=task.settings.reference_id;state.has_reference=true;
                                if (task.settings.open_preview_on_entry) open_camera();
                            }
                            else if (page == Page::Verification)
                                state.update.message = uiText(u8"请选择已采集的 Face ID，选择后自动开始验证");
                            else if (task.settings.open_preview_on_entry && startsCameraOnEntry(page, task.settings.parameters_valid)) open_camera();
                            break;
                        }
                        case Action::SelectReference:
                            if (state.settings.page != Page::Verification) break;
                            if (sdk) sdk->cancelFlow();
                            camera.reset(); state.camera_open = state.flow_active = false;
                            reference.clear(); state.has_reference = false; state.reference_id.clear();
                            reference = reference_store().feature(task.settings.reference_id);
                            state.reference_id = normalizeMetadata(task.settings.reference_id); state.has_reference = true;
                            open_camera(); break;
                        case Action::OpenCamera: open_camera(); break;
                        case Action::Apply:
                            apply(task.settings); state.update = {};
                            state.update.message = state.settings.page == Page::ImageSearch && state.image_search ? state.image_search->summary
                                : state.paused ? uiText(u8"参数已应用，搜索仍暂停；点击恢复搜索后生效") : uiText(u8"参数已应用");
                            if (state.settings.page == Page::Search && !enrollment_notice.empty()) {
                                state.update.message = std::move(enrollment_notice); enrollment_notice.clear();
                            }
                            break;
                        case Action::CloseCamera:
                            clear_flow_result();
                            if (sdk) sdk->cancelFlow(); camera.reset(); state.camera_open = state.flow_active = false;
                            state.preview.reset(); state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                            state.update = {}; state.update.message = uiText(u8"摄像头已关闭，数据已保留"); break;
                        case Action::StartFlow: {
                            if (!camera) throw std::runtime_error("Open the camera before starting a flow");
                            apply(task.settings); if (!current()) break;
                            clear_enrollment();
                            clear_reference();
                            state.update = {}; state.captured.reset();
                            begin_flow(); break;
                        }
                        case Action::Cancel:
                            clear_flow_result();
                            if (sdk) sdk->cancelFlow(); state.flow_active = false;
                            if (state.settings.page == Page::Search && sdk) { sdk->pauseSearch(true); state.paused = true; }
                            clear_enrollment();
                            clear_reference();
                            if (isCapturePage(state.settings.page)) state.captured.reset();
                            if (state.settings.page == Page::ImageSearch) state.image_search.reset();
                            state.update = {}; state.update.message = state.paused ? uiText(u8"搜索已停止，点击恢复搜索重新识别") : uiText(u8"已取消；未确认的人脸不会写入人脸库"); break;
                        case Action::Pause:
                            if (!sdk || !camera || state.settings.page != Page::Search) throw std::runtime_error(uiText(u8"请先在搜索页打开摄像头"));
                            sdk->pauseSearch(!state.paused); state.paused = !state.paused;
                            state.update = {}; state.analysis_fps = state.inference_ms = 0;
                            state.update.message = state.paused ? uiText(u8"搜索已暂停，缓存已释放") : uiText(u8"搜索已恢复"); break;
                        case Action::LoadA:
                        case Action::LoadB: {
                            if (task.settings.page == Page::Comparison) {
                                const unsigned slot = task.action == Action::LoadA ? 0 : 1;
                                const auto& path = task.files.at(0);
                                auto& photo = state.comparison_photos[slot];
                                {
                                    // Both the feature and its preview belong to the admitted slot request.
                                    std::lock_guard<std::mutex> lock(mutex_);
                                    if (!current()) break;
                                    comparison_features[slot].reset();
                                    photo = {path.filename(),{}, {}, task.sequence, true, false};
                                    state.comparison_similarity.reset(); state.update = {};
                                }
                                publish(state);
                                try {
                                    const auto image = readImage(path, true, 1080);
                                    if (current()) {
                                        photo.preview = bgraImage(image);
                                        publish(state);
                                    }
                                    if (current()) {
                                        auto captured=ensure().captureWithPreview(image);
                                        const auto aligned = bgraImage(captured.preview);
                                        std::lock_guard<std::mutex> lock(mutex_);
                                        if (current()) {
                                            photo.preview = aligned;
                                            photo.ready = true;
                                            comparison_features[slot] = std::move(captured.feature);
                                        }
                                    }
                                } catch (const std::exception& failure) {
                                    writeLog(failure.what());
                                    if (current()) photo.error = demoErrorMessage(std::current_exception(), photo.preview ? uiText(u8"提取失败： ") : uiText(u8"读取失败： "));
                                }
                                photo.preparing = false;
                                break;
                            }
                            const auto page = task.settings.page;
                            if (task.action != Action::LoadA || (page != Page::Detection && page != Page::Enrollment)) break;
                            auto image = readImage(task.files.at(0), true, page == Page::Enrollment ? 1080 : HIFACE_MAX_IMAGE_DIMENSION);
                            if (!current()) break;
                            if (page == Page::Detection) {
                                state.update = ensure().detectDetailed(image, task.settings.detection_max, task.settings.detailed);
                                state.preview = bgraImage(image);
                            } else {
                                if (sdk) sdk->cancelFlow();
                                state.flow_active = false;
                                clear_enrollment(); state.captured.reset();
                                state.preview = bgraImage(image);
                                enrollment_source = std::move(image); state.enrollment_photo = true;
                                state.update = {}; state.update.message = uiText(u8"已选择图片，请采集待确认人脸");
                            }
                            camera.reset(); state.camera_open = false; state.settings.mirror = false;
                            break;
                        }
                        case Action::SearchPhoto:
                        case Action::SearchPhotoAgain: {
                            if (!current()) break;
                            apply(task.settings);
                            state.image_search.reset(); state.search_generation = task.generation; state.update = {}; state.error = false;
                            if (task.action == Action::SearchPhoto) {
                                search_source.reset(); state.search_photo.reset(); state.search_file = task.files.at(0);
                            }
                            state.update.message = uiText(u8"正在检测、矫正并搜索…"); publish(state);
                            if (task.action == Action::SearchPhoto) search_source = std::make_shared<Image>(readImage(task.files.at(0), true));
                            if (!current()) break;
                            if (!search_source) throw std::runtime_error("Choose an image to search first");
                            state.search_photo = bgraImage(*search_source); publish(state);
                            auto found = ensure().searchImage(*search_source, current);
                            if (!found || !current()) break;
                            state.image_search = std::make_shared<ImageSearchResult>(std::move(*found));
                            state.update.message = state.image_search->summary; break;
                        }
                        case Action::Compare: {
                            state.comparison_similarity.reset();
                            const auto& [a, b] = comparison_features;
                            if (!a || !b) throw std::runtime_error(uiText(u8"请先等待两张照片的特征提取完成"));
                            float score = 0;
                            // This API only returns a similarity score. For a match decision, the suggested cutoff is 0.80 (inclusive).
                            check(hiface_feature_compare_v1(a->data(), b->data(), a->size(), &score), "compare photos");
                            if (!current()) break;
                            state.comparison_similarity = score;
                            state.update = {};
                            break;
                        }
                        case Action::ClearComparisonA:
                        case Action::ClearComparisonB: {
                            if (state.settings.page != Page::Comparison || !current()) break;
                            const unsigned slot = task.action == Action::ClearComparisonA ? 0 : 1;
                            comparison_features[slot].reset(); state.comparison_photos[slot] = {};
                            state.comparison_similarity.reset();
                            state.update = {}; break;
                        }
                        case Action::SetImageReference: {
                            if (sdk) sdk->cancelFlow();
                            camera.reset(); state.camera_open = state.flow_active = false;
                            clear_reference(); state.captured.reset(); state.preview.reset();
                            const auto image = readImage(task.files.at(0), true, 1080);
                            if (!current()) break;
                            auto captured = ensure().captureEnrollmentImage(image);
                            // Image processing can outlive its page. Stage only the current result.
                            if (!current()) break;
                            auto preview = std::make_shared<CapturedPhoto>(std::move(captured.preview));
                            reference_draft.stage(captured.text);
                            state.captured = std::move(preview);
                            state.pending_reference = true;
                            state.update = {}; state.update.message = uiText(u8"基准采集成功，填写 Face ID 并确认后保存");
                            if (state.settings.page == Page::Recognition) state.settings.page = Page::Reference;
                            break;
                        }
                        case Action::ImportReference: {
                            const auto value = readFeatureFile(task.files.at(0));
                            if (!current()) break;
                            if(sdk)sdk->cancelFlow();camera.reset();state.camera_open=state.flow_active=false;
                            reference_draft.stage(value); state.pending_reference = true; state.captured.reset(); state.preview.reset();
                            state.update.message = uiText(u8"HF1 已导入为草稿，填写 Face ID 并确认后保存"); break;
                        }
                        case Action::SaveReference:
                            if (state.settings.page != Page::Reference || !current()) break;
                            reference_draft.save(reference_store(), task.settings.id);
                            FacePhotoStore::save(normalizeMetadata(task.settings.id), state.captured ? &state.captured->original : nullptr, FacePhotoStore::Library::Reference);
                            state.pending_reference = false; state.captured.reset(); set_reference_ids(reference_store().ids());
                            state.update = {}; state.update.message = uiText(u8"采集基准已保存"); break;
                        case Action::DeleteReference: {
                            const auto id = normalizeMetadata(task.settings.id);
                            const bool removed = reference_store().remove(id);
                            if (removed) FacePhotoStore::remove(id, FacePhotoStore::Library::Reference);
                            if (state.reference_id == id) {
                                if (sdk) sdk->cancelFlow();
                                camera.reset(); reference.clear();
                                state.camera_open = state.flow_active = state.has_reference = false;
                                state.reference_id.clear();
                            }
                            set_reference_ids(reference_store().ids());
                            state.update = {};
                            state.update.message = removed ? uiText(u8"已删除参考人脸 ") + id : uiText(u8"该 Face ID 不存在");
                            break;
                        }
                        case Action::ExportFeature:
                            if (reference.empty()) throw std::runtime_error(uiText(u8"请先在动态验证页选择采集基准"));
                            writeFeatureFile(task.files.at(0), reference); state.update.message = uiText(u8"HF1 特征已导出"); break;
                        case Action::ExportPreview:
                            if (!state.captured) throw std::runtime_error("Capture an aligned face first");
                            writeImage(task.files.at(0), state.captured->original); state.update.message = uiText(u8"333×333 对齐图已导出"); break;
                        case Action::ImageEnroll: {
                            if (state.settings.page != Page::Enrollment) throw std::runtime_error("Open the independent enrollment page first");
                            if (!enrollment_source) throw std::runtime_error("Choose an image before enrollment");
                            clear_enrollment(); state.captured.reset();
                            auto captured = ensure().captureEnrollmentImage(*enrollment_source);
                            if (!current()) break;
                            enrollment.stage(captured); state.pending_enrollment = true;
                            state.captured = std::make_shared<CapturedPhoto>(std::move(captured.preview));
                            state.update = {}; state.update.message = uiText(u8"图片采集成功，尚未入库；核对预览和 ID 后确认保存"); break;
                        }
                        case Action::SaveEnrollment: case Action::ReplaceEnrollment: {
                            if (state.settings.page != Page::Enrollment || !current()) break;
                            const bool replace = task.action == Action::ReplaceEnrollment;
                            if (replace && (!state.enrollment_conflict || state.conflict_id != task.settings.id))
                                throw std::runtime_error(uiText(u8"人员信息已改变，请重新确认保存"));
                            try { enrollment.save(gallery, task.settings.id, task.settings.group, task.settings.tag, replace); }
                            catch (const SdkError& error) {
                                if (error.status != HIFACE_STATUS_ALREADY_EXISTS || replace) throw;
                                state.enrollment_conflict = true; state.conflict_id = task.settings.id;
                                state.update.message = uiText(u8"此 ID 已存在；确认覆盖或修改 ID，当前预览保留"); break;
                            }
                            if (gallery_photos) FacePhotoStore::save(normalizeMetadata(task.settings.id), state.captured ? &state.captured->original : nullptr, *gallery_photos);
                            clear_enrollment(); refresh();
                            state.captured.reset();
                            enrollment_notice = uiText(u8"已录入人员 ") + task.settings.id + uiText(u8"；返回后自动恢复搜索");
                            enrollment_notice += uiText(u8"；搜索范围须包含该人员的分组和标签");
                            state.update = {}; state.update.message = enrollment_notice; break;
                        }
                        case Action::NextPage: if (state.settings.page == Page::Gallery) refresh(true); break;
                        case Action::RefreshGallery:
                            state.settings = task.settings; refresh();
                            state.update.message = state.gallery_rows->people.empty() ? (state.total == 0 ? uiText(u8"人脸库为空，请先录入人员") : uiText(u8"未找到该 Face ID 或筛选结果为空")) : uiText(u8"人脸库已加载，滚动到底部自动读取更多"); break;
                        case Action::DeletePerson: {
                            const auto removed = gallery.remove(task.settings.id);
                            if (removed && gallery_photos) FacePhotoStore::remove(task.settings.id, *gallery_photos);
                            refresh(false,true);
                            state.update.message = removed ? uiText(u8"人员已删除") : uiText(u8"该 ID 不存在"); break;
                        }
                        case Action::UpdatePerson:
                            gallery.updateMetadata(task.settings.id, task.settings.group, task.settings.tag); refresh(false,true); state.update.message = uiText(u8"分组和标签已更新"); break;
                        case Action::ImportJson: {
                            const auto progress = importDataset(gallery, task.files.at(0), report_import, imported_person, {task.settings.import_overwrite});
                            refresh(); state.update.message = std::string(importTitle(progress, false)) + " | " + importCounts(progress); break;
                        }
                        case Action::ExportJson:
                            state.update.message = uiText(u8"已导出 ") + std::to_string(exportDataset(gallery, task.files.at(0), task.settings.filter_group, task.settings.filter_tag)) + uiText(u8" 条原始 HF1"); break;
                        case Action::ImportImageUrls: {
                            const auto progress = importImageDataset(gallery, task.files.at(0), [&](const std::string& url) {
                                const auto encoded = downloadImage(url, current);
                                if (!current()) throw std::runtime_error("Image import cancelled");
                                return encodeFeature(ensure().capture(readImageBytes(encoded)));
                            }, report_import, imported_person, {task.settings.import_overwrite});
                            refresh();
                            state.update.message = std::string(importTitle(progress, false)) + " | " + importCounts(progress);
                            break;
                        }
                        case Action::ImportImages: {
                            ImportProgress progress; progress.total = task.files.size(); progress.phase = ImportPhase::Saving;
                            for (size_t i = 0; i < task.files.size() && current(); ++i) {
                                try {
                                    const auto id = task.files[i].stem().u8string();
                                    EnrollmentDraft::validateMetadata(id, task.settings.group, task.settings.tag);
                                    if (!task.settings.import_overwrite && gallery.contains(id)) {
                                        ++progress.skipped; ++progress.processed; report_import(progress); continue;
                                    }
                                    const auto capture = ensure().captureWithPreview(readImage(task.files[i], true, 1080));
                                    if (!current()) break;
                                    gallery.save({{id, task.settings.group, task.settings.tag, capture.text, 0}}, task.settings.import_overwrite);
                                    imported_person(id);
                                    ++progress.saved;
                                    if (gallery_photos) FacePhotoStore::save(id, &capture.preview, *gallery_photos);
                                } catch (const SdkError& error) {
                                    if (!task.settings.import_overwrite && error.status == HIFACE_STATUS_ALREADY_EXISTS) { ++progress.skipped; }
                                    else {
                                        if (error.status != HIFACE_STATUS_IMAGE_NO_FACE && error.status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL &&
                                            error.status != HIFACE_STATUS_INVALID_ARGUMENT && error.status != HIFACE_STATUS_UNSUPPORTED_FORMAT) throw;
                                        ++progress.failed; writeLog(error.what());
                                    }
                                } catch (const std::bad_alloc&) { throw; }
                                catch (const std::exception& error) { ++progress.failed; writeLog(error.what()); }
                                if (progress.failed && !progress.first_failed_row) { progress.first_failed_row = i + 1; progress.first_error = uiText(u8"图片读取或提取失败"); }
                                ++progress.processed; report_import(progress);
                            }
                            progress.stopped = !current(); progress.phase = ImportPhase::Finished; report_import(progress);
                            refresh(); state.update.message = std::string(importTitle(progress, false)) + " | " + importCounts(progress); break;
                        }
                        case Action::ReleaseMemory:
                            gallery.releaseMemory(); if (sdk) sdk->releaseMemory();
                            state.update.message = uiText(u8"数据库缓存已释放，磁盘记录保留"); break;
                    } }
                    if (state.import_progress && stopped_import_ == task.sequence && state.import_progress->phase != ImportPhase::Finished) {
                        state.import_progress->stopped = true; state.import_progress->phase = ImportPhase::Finished;
                        state.update.message = std::string(importTitle(*state.import_progress, false)) + " | " + importCounts(*state.import_progress);
                    }
                    notice = state.update.message; notice_until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
                } catch (const std::exception& error) {
                    writeLog(error.what());
                    if (sdk) { try { sdk->cancelFlow(); } catch (...) {} }
                    state.flow_active = false;
                    // A failed old file/SDK request must not flash an error over its replacement.
                    //
                    // 已取消的旧文件/SDK 请求失败，不覆盖新请求的界面状态。
                    if (!stopping_ && command->generation == generation) {
                        state.error = true; state.update.message = demoErrorMessage(std::current_exception());
                        if (state.import_progress && stopped_import_ == command->sequence) {
                            state.error = false; state.import_progress->stopped = true; state.import_progress->phase = ImportPhase::Finished;
                            state.update.message = std::string(importTitle(*state.import_progress,false)) + " | " + importCounts(*state.import_progress);
                        }
                        if (imported) {
                            try { refresh(); } catch (const std::exception& refresh_error) { writeLog(refresh_error.what()); }
                        }
                        notice = state.update.message; notice_until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
                    }
                }
                state.busy = state.importing = false; state.completed_command = command->sequence; publish(state);
            }
            if (!camera || stopping_) { search_power.reset(); continue; }
            const bool was_idle = search_power.idle();
            search_power.expire(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
            if (was_idle && !search_power.idle()) next_search_preview = next_search_analysis = std::chrono::steady_clock::now();
            const bool searching = state.settings.page == Page::Search;
            const bool preview_only = state.paused || state.settings.page == Page::CameraSettings || state.pending_enrollment
                || state.pending_reference || ((isCapturePage(state.settings.page) || isFaceFlowPage(state.settings.page)) && !state.flow_active);
            if (preview_only) search_power.reset();
            if (searching) {
                const auto deadline = preview_only ? next_search_preview : std::min(next_search_preview, next_search_analysis);
                std::unique_lock<std::mutex> lock(mutex_);
                if (std::chrono::steady_clock::now() < deadline) {
                    changed_.wait_until(lock, deadline, [&] { return stopping_ || !commands_.empty() || camera_refresh_requested_ || camera_epoch != camera_epoch_; });
                    if (stopping_ || !commands_.empty() || camera_refresh_requested_ || camera_epoch != camera_epoch_) continue;
                }
            }
            // Paused/pending-capture pages still preview, but do not run face analysis.
            //
            // 暂停或等待确认时继续预览，不分析人脸；搜索的活跃/待机阶段均限流。
            try {
                std::chrono::steady_clock::time_point captured_at;
                if (!camera->next(frame, std::chrono::milliseconds(100), &captured_at, state.settings.zoom_percent)) {
                    if (std::chrono::steady_clock::now() - last_frame > std::chrono::seconds(15)) throw std::runtime_error("Camera produced no frames for 15 seconds; check privacy settings and connection");
                    continue;
                }
                if (camera_suspended_ || camera_epoch != camera_epoch_) continue;
                last_frame = captured_at; frame.rotation_degrees = state.settings.rotation;
                const auto begin = std::chrono::steady_clock::now();
                const bool preview_due = !searching || begin >= next_search_preview;
                const bool analysis_due = !preview_only && (!searching || begin >= next_search_analysis);
                if (!preview_due && !analysis_due) continue;
                const auto captured_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    captured_at.time_since_epoch()).count();
                if (preview_due) {
                    state.preview = std::make_shared<Image>(frame.displayBgra(state.settings.mirror));
                    state.preview_at_ms = captured_ms;
                    next_search_preview = advanceSearchDeadline(next_search_preview, begin, search_power.previewInterval());
                }
                if (preview_only) {
                    state.update.faces.clear(); state.update.details.clear();
                    state.analysis_fps = state.inference_ms = 0;
                    analyzed = 0;
                    update_frame_rates();
                    publish(state, true); continue;
                }
                if (!analysis_due) { publish(state, true); continue; }
                next_search_analysis = advanceSearchDeadline(next_search_analysis, begin, search_power.analysisInterval());
                const auto frame_generation = state.view_generation;
                if (frame_generation != generation) continue;
                // A queued navigation request must invalidate the old page even if
                // it arrived between the worker's flow-cancel check and this frame.
                auto update = sdk->process(frame, [&] { return !stopping_ && !camera_suspended_ && camera_epoch == camera_epoch_ && frame_generation == generation; },
                                           state.settings.search.multi_face);
                if (stopping_ || camera_suspended_ || camera_epoch != camera_epoch_ || frame_generation != generation) continue;
                if (update.skipped) { if (preview_due) publish(state, true); continue; }
                state.analysis_at_ms = captured_ms;
                if (searching) {
                    const auto detected_at = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count();
                    const bool previous_idle = search_power.idle();
                    search_power.observeFrame(state.analysis_at_ms, detected_at, !update.faces.empty());
                    // Apply the new cadence on this result, including unmatched/rejected faces.
                    //
                    // 本帧即切换节奏，未匹配或活体拒绝的人脸同样唤醒。
                    if (previous_idle != search_power.idle()) {
                        next_search_analysis = begin + std::chrono::milliseconds(search_power.analysisInterval());
                        next_search_preview = begin + std::chrono::milliseconds(search_power.previewInterval());
                    }
                } else search_power.reset();
                state.inference_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
                const bool frame_only = !update.result && state.flow_active == sdk->flowActive() && !state.error;
                state.flow_active = sdk->flowActive(); ++analyzed;
                if (update.result) {
                    if (state.settings.page == Page::Reference && update.matched && !update.result->feature.empty()) {
                        reference_draft.stage(update.result->feature); state.pending_reference = true;
                        update.message = uiText(u8"采集成功，填写 Face ID 并确认后保存到参考库");
                    }
                    if (state.settings.page == Page::Enrollment && update.matched) {
                        clear_enrollment();
                        enrollment.stage(*update.result); state.pending_enrollment = true;
                        update.message = uiText(u8"采集成功，尚未入库；请核对预览和 ID 后确认保存，或重新采集");
                    }
                    if (isCapturePage(state.settings.page) && !update.result->preview.rgba.empty())
                        state.captured = std::make_shared<CapturedPhoto>(std::move(update.result->preview));
                    if (isFaceFlowPage(state.settings.page)) {
                        state.error = false;
                        state.flow_passed = update.matched;
                        state.recognition_result = recognitionResultText(update.result->metadata,
                            state.settings.page == Page::Verification, state.reference_id);
                        state.flow_video.clear();
                        if (state.settings.flow.recordVideo && state.flow_passed)
                            state.flow_video = saveFlowVideo(update.result->videoMP4);
                        // Convert once on the worker and share the image with the inline result card.
                        state.flow_frame.reset();
                        if (!update.result->frame.rgba.empty()) {
                            try { state.flow_frame = bgraImage(std::move(update.result->frame)); }
                            catch (const std::bad_alloc&) {} // Text remains usable if the preview cannot be allocated.
                        }
                        ++state.flow_completion;
                    }
                    notice = update.message; notice_until = last_frame + std::chrono::seconds(6);
                    update.result.reset(); // UI needs the outcome message/preview, never the HF1 payload. / UI 只需要结果提示与预览，不需要 HF1 内容。
                }
                if (!notice.empty() && !state.flow_active && state.settings.page != Page::Search && last_frame < notice_until) update.message = notice;
                else state.error = false;
                state.update = std::move(update);
                if (state.pending_reference || state.pending_enrollment) {
                    // The review shows a still. Retaking the photo explicitly opens a new camera session.
                    state.camera_open = state.flow_active = false;
                    state.preview.reset();
                    state.preview_at_ms = state.analysis_at_ms = -1;
                    state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                    publish(state);
                    camera.reset();
                } else {
                    update_frame_rates();
                    publish(state, frame_only);
                }
            } catch (const std::exception& error) {
                search_power.reset();
                writeLog(error.what());
                if (sdk) { try { sdk->cancelFlow(); } catch (...) {} }
                camera.reset(); state.camera_open = state.flow_active = false;
                state.preview.reset(); state.update = {};
                state.preview_at_ms = state.analysis_at_ms = -1;
                state.capture_fps = state.analysis_fps = state.inference_ms = 0;
                state.error = true; state.update.message = demoErrorMessage(std::current_exception(), uiText(u8"摄像头已停止: ")); publish(state);
            }
        }
        // All Native owners and pending samples die on this worker before COM.
        //
        // 所有 Native 资源持有者和待处理样本先在此工作线程销毁，再清理 COM。
        camera.reset(); sdk.reset();
    } catch (const std::exception& error) {
        writeLog(error.what()); state.busy = state.camera_open = state.flow_active = false;
        state.fatal = true;
        state.update.message = demoErrorMessage(std::current_exception(), uiText(u8"初始化失败: ")); publish(state);
    }
    active_ = false;
}
}
