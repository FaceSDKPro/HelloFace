#include "app.h"
#include "lighting.h"
#include "frame_pool.h"
#include "camera_recovery.h"
#include "navigation.h"
#include "search_power.h"
#include "rgbir/desktop_search.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string_view>
#include <sys/statvfs.h>
#include "camera_zoom.h"
#include "camera_devices.h"

namespace hiface_linux_demo {
namespace {
constexpr int kPreviewFps = 25;
constexpr int64_t kPreviewIntervalMs = 1000 / kPreviewFps;
constexpr int64_t kAnalysisIntervalMs = 125; // Target 8 FPS outside search; actual rate is reported separately. / 搜索以外目标为 8 FPS，实际帧率另行报告。
void zoomCameraFrame(CameraFrame& frame, int percent) {
    if (percent <= demo_zoom::minimum || frame.width < 2 || frame.height < 2) return;
    const auto crop = demo_zoom::centered(frame.width, frame.height, percent);
    if (!frame.rgba.empty()) {
        auto* pixels = frame.rgba.data();
        const auto offset = (static_cast<std::size_t>(crop.y) * frame.width + crop.x) * 4;
        demo_zoom::compactPlane(pixels, pixels + offset, frame.width * 4, crop.width * 4, crop.height);
        frame.rgba.resize(static_cast<std::size_t>(crop.width) * crop.height * 4);
    }
    if (!frame.i420.empty()) {
        demo_zoom::compactYuv420(frame.i420.data(), frame.width, frame.height, crop, false);
        frame.i420.resize(static_cast<std::size_t>(crop.width) * crop.height * 3 / 2);
    }
    frame.width = crop.width;
    frame.height = crop.height;
}
int storageError(const std::string& database, HiFaceStatus status) {
    if (status != HIFACE_STATUS_DATABASE_ERROR && status != HIFACE_STATUS_RESOURCE_EXHAUSTED) return 0;
    // Add a measured storage hint without replacing the SDK's original code.
    //
    // 根据实际剩余空间补充存储提示，不替换 SDK 原始错误码。
    const auto parent = std::filesystem::path(database).parent_path();
    struct statvfs space{};
    return statvfs(parent.empty() ? "." : parent.c_str(), &space) == 0 && space.f_bavail == 0 ? ENOSPC : 0;
}
int environmentInteger(const char* name, int fallback, int low, int high) {
    const char* value = std::getenv(name);
    if (!value || !*value) return fallback;
    char* end = nullptr;
    const long parsed = std::strtol(value, &end, 10);
    return end && !*end && parsed >= low && parsed <= high ? static_cast<int>(parsed) : fallback;
}
std::vector<Box> previewBoxes(const std::vector<Box>& source, int analysis_width, int analysis_height,
                              const CameraFrame* preview) {
    if (analysis_width <= 0 || analysis_height <= 0 || !preview ||
        (analysis_width == preview->width && analysis_height == preview->height))
        return source;
    const float x_scale = float(preview->width) / analysis_width;
    const float y_scale = float(preview->height) / analysis_height;
    auto mapped = source;
    for (auto& box : mapped) {
        box.x *= x_scale; box.width *= x_scale;
        box.y *= y_scale; box.height *= y_scale;
        for (auto& point : box.points) { point.x *= x_scale; point.y *= y_scale; }
        for (auto& line : box.contours) for (auto& point : line) { point.x *= x_scale; point.y *= y_scale; }
    }
    return mapped;
}
}
DesktopApp::DesktopApp(std::string models, std::string database, std::string device, bool smoke, std::string assets)
    : smoke_(smoke) {
    try {
        capture_worker_ = std::thread([this] { captureLoop(); });
        worker_ = std::thread([this, models, database, device, smoke, assets] { run(models, database, device, smoke, assets); });
    } catch (...) {
        // A failed second start must join the first thread before unwinding.
        //
        // 第二个线程启动失败时，先回收采集线程，再保留原异常交给界面处理。
        requestStop();
        if (capture_worker_.joinable()) capture_worker_.join();
        throw;
    }
}
DesktopApp::~DesktopApp() {
    requestStop();
    if (worker_.joinable()) worker_.join();
    if (capture_worker_.joinable()) capture_worker_.join();
}
void DesktopApp::requestStop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    capture_changed_.notify_all();
    work_changed_.notify_all();
}
namespace {
bool cancellable(const Command& command) {
    const auto& type=command.type;
    return type=="page" || type=="preview-photo" || type=="image-search" || type=="cancel-image-search" ||
        type=="gallery" || type=="gallery-more" || type=="connect" || type=="restart-camera" || type=="next" || type=="image" || type=="action" || type=="pause";
}
}
void DesktopApp::post(Command command) {
    std::lock_guard<std::mutex> lock(mutex_);
    work_changed_.notify_one();
    if (command.type == "detection-photo") { take_photo_ = true; return; }
    if (command.type == "page") {
        // Navigation supersedes queued read-only work, never admitted database writes.
        //
        // 切页丢弃旧的只读任务；已接受的数据库写入仍按顺序完成。
        commands_.erase(std::remove_if(commands_.begin(), commands_.end(), cancellable), commands_.end());
        command.page_generation = ++page_generation_;
        ++comparison_generations_[0];
        ++comparison_generations_[1];
        auto pending = std::make_shared<ViewState>(*state_);
        pending->changing_page = true;
        pending->busy = pending->can_cancel = true;
        pending->failed = false;
        pending->connected = false;
        pending->visual_revision = ++visual_revision_;
        pending->frame.reset();
        pending->detection_photo.reset();
        pending->status = "Changing page...";
        pending->flow_result_pending = false;
        pending->recognition_result.reset();
        pending->flow_result_frame.reset();
        state_ = std::move(pending);
        commands_.push_back(std::move(command));
        return;
    }
    command.page_generation=page_generation_;
    if (command.type == "preview-photo") {
        const int slot = command.values.at(0) == "first" ? 0 : 1;
        command.request_id = ++comparison_generations_[slot];
        commands_.erase(std::remove_if(commands_.begin(), commands_.end(), [&](const Command& queued) {
            return queued.type == "preview-photo" && queued.values.at(0) == command.values.at(0);
        }), commands_.end());
        auto pending = std::make_shared<ViewState>(*state_); pending->busy = pending->can_cancel = true; pending->comparison_similarity.reset();
        (slot == 0 ? pending->comparison_first_processing : pending->comparison_second_processing) = true;
        pending->visual_revision = ++visual_revision_; state_ = std::move(pending);
        commands_.push_back(std::move(command)); return;
    }
    if (command.type == "image-search" || command.type == "cancel-image-search") {
        command.request_id = ++photo_generation_;
        commands_.erase(std::remove_if(commands_.begin(), commands_.end(), [](const Command& queued) { return queued.type == "image-search" || queued.type == "cancel-image-search"; }), commands_.end());
        auto pending = std::make_shared<ViewState>(*state_);
        pending->visual_revision = ++visual_revision_;
        pending->photo_search_generation = command.request_id; pending->photo_search_busy = pending->busy = pending->can_cancel = true; pending->failed = false;
        pending->search_photo.reset(); pending->photo_search.reset(); pending->search_photo_path.clear();
        pending->status = command.type == "image-search" ? "Queued photo search..." : "Cancelling photo search..."; state_ = std::move(pending);
        commands_.push_back(std::move(command)); return;
    }
    // Bound repeated key presses while a model call is in flight.
    //
    // 模型调用执行期间限制重复按键产生的任务数量。
    if (commands_.size() < 32) {
        auto pending = std::make_shared<ViewState>(*state_); pending->busy = true; pending->can_cancel = cancellable(command); pending->visual_revision = ++visual_revision_;
        if(writesData(command)){++pending_writes_;pending->writes_pending=true;}
        state_ = std::move(pending); commands_.push_back(std::move(command));
    }
}
std::shared_ptr<const ViewState> DesktopApp::snapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    // Keep the old camera's frames out of the next page during shutdown.
    if (state_->changing_page) return state_;
    // RGB/IR updates arrive independently of the workflow. A newer revision
    // also covers clearing the dual-camera snapshot when the user presses Stop.
    if (!capture_state_.active && state_->ready && (rgbir_view_ || state_->visual_revision != visual_revision_)) {
        auto view = std::make_shared<ViewState>(*state_);
        view->rgbir = rgbir_view_;
        view->visual_revision = visual_revision_;
        return view;
    }
    if (!capture_state_.active) return state_;
    auto view = std::make_shared<ViewState>(*state_);
    view->connected = capture_state_.ready;
    const auto now = monotonicMilliseconds();
    view->camera_stalled = capture_state_.stalled(now);
    view->camera = capture_state_.description;
    view->frame = capture_state_.frame;
    view->fps = capture_state_.fps;
    view->preview_sequence = capture_state_.sequence;
    if (!capture_state_.ready || !view->overlayFresh(now, capture_state_.last_frame_ms, capture_request_.generation, view->frame.get())) {
        view->camera_boxes.reset(); view->boxes.clear();
        if (view->mode == 'S' && !view->failed && !view->busy && view->overlay_frame_ms > 0) {
            view->analysis_fps = 0;
            view->status = "Updating...";
        }
    }
    if (!view->connected || view->camera_stalled) {
        view->fps = view->analysis_fps = 0;
        if (view->camera_stalled && !view->failed)
            view->status = view->mode == 'S' ? "Camera stalled. Reconnect." : "No fresh camera frames. Use Reconnect to retry the current camera.";
    }
    if (!capture_state_.error.empty()) {
        view->failed = true;
        view->status = capture_state_.error;
    }
    // Share the expired overlay across subsequent preview-only snapshots.
    if (view->mode == 'S' && !view->busy && !view->failed && view->expireSearchScore(now)) state_ = view;
    return view;
}
DesktopApp::CaptureState DesktopApp::captureSnapshot() {
    std::lock_guard<std::mutex> lock(mutex_);
    return capture_state_;
}
void DesktopApp::configureCapture(const std::string& device, const DemoSettings& settings, bool open, bool search) {
    std::unique_lock<std::mutex> lock(mutex_);
    const uint64_t generation = ++capture_request_.generation;
    capture_request_.open = open;
    capture_request_.search = search;
    capture_request_.search_idle = false;
    capture_request_.white_light_until = 0;
    capture_request_.device = device;
    const auto size = settings.cameraSizeForCapture(search && !embeddedDisplay());
    capture_request_.width = size.width;
    capture_request_.height = size.height;
    capture_request_.rotation = settings.camera_rotation;
    capture_request_.zoom_percent = settings.camera_zoom_percent;
    capture_request_.fps = search ? captureFrameRate(settings.camera_fps, false) : settings.camera_fps;
    capture_request_.mjpeg = settings.camera_mjpeg;
    const char* preview_device = std::getenv("HIFACE_PREVIEW_DEVICE");
    capture_request_.preview_device = preview_device ? preview_device : "";
    capture_request_.preview_width = environmentInteger("HIFACE_PREVIEW_WIDTH", 1280, 2, 1920);
    capture_request_.preview_height = environmentInteger("HIFACE_PREVIEW_HEIGHT", 720, 2, 1080);
    capture_request_.preview_output_width = environmentInteger("HIFACE_PREVIEW_OUTPUT_WIDTH", 576, 2, 1920);
    capture_request_.preview_output_height = environmentInteger("HIFACE_PREVIEW_OUTPUT_HEIGHT", 1024, 2, 1920);
    capture_changed_.notify_all();
    capture_changed_.wait(lock, [&] { return stopping_ || capture_completed_ >= generation; });
    if (stopping_) return;
    if (open && !capture_state_.error.empty()) throw DemoError{capture_state_.error};
}
void DesktopApp::setCapturePolicy(bool idle, int64_t white_light_until) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (capture_request_.search_idle == idle && capture_request_.white_light_until == white_light_until) return;
    capture_request_.search_idle = idle;
    capture_request_.white_light_until = white_light_until;
    capture_changed_.notify_all();
}
void DesktopApp::captureLoop() {
    Camera camera, preview_camera;
    CameraFramePool preview_pool, analysis_pool;
    CameraLighting lighting;
    auto close_streams = [&] {
        camera.close();
        preview_camera.close();
    };
    auto disconnect = [&](std::string_view message) {
        lighting.setActive(false);
        close_streams();
        std::lock_guard<std::mutex> lock(mutex_);
        capture_state_.ready = false;
        capture_state_.dual_preview = false;
        capture_state_.fps = 0;
        capture_state_.frame.reset();
        capture_state_.analysis_frame.reset();
        capture_state_.error = message;
        capture_state_.description = "Camera disconnected";
    };
    uint64_t handled = 0;
    bool idle_applied = false;
    bool recycle_idle_analysis = false;
    int64_t fps_start = monotonicMilliseconds(), next_analysis_capture = fps_start;
    int64_t next_preview_capture = fps_start;
    uint32_t frames = 0;
    while (!stopping_) {
        CaptureRequest request;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            request = capture_request_;
        }
        if (request.generation != handled) {
            lighting.setActive(false);
            lighting.bindCamera(request.open && !smoke_ ? request.device : "");
            close_streams();
            CaptureState next;
            next.generation = request.generation;
            next.active = request.open;
            next.last_frame_ms = next.last_analysis_ms = monotonicMilliseconds();
            fps_start = next.last_frame_ms;
            next_analysis_capture = fps_start;
            next_preview_capture = fps_start;
            idle_applied = false;
            recycle_idle_analysis = false;
            frames = 0;
            try {
                if (request.open) {
                    if (smoke_) {
                        auto frame = std::make_shared<CameraFrame>();
                        rgbaFrame(Image{640, 360, std::vector<uint8_t>(640 * 360 * 4, 128)}, *frame);
                        next.description = "Synthetic frame / desktop smoke test";
                        next.frame = std::move(frame);
                    } else {
                        camera.open(request.device, request.width, request.height, request.fps, request.mjpeg, request.rotation);
                        next.description = camera.description();
                        const bool wants_dual = !request.preview_device.empty() && request.preview_device != request.device;
                        if (wants_dual) try {
                            preview_camera.open(request.preview_device, request.preview_width,
                                request.preview_height, request.fps, false, request.rotation);
                            next.description = "Preview: " + preview_camera.description() + " -> " +
                                std::to_string(request.preview_output_width) + "x" +
                                std::to_string(request.preview_output_height) + " RGA | Recognition: " +
                                camera.description();
                            next.dual_preview = true;
                        } catch (const DemoError& error) {
                            preview_camera.close();
                            next.description += " | HD preview fallback: " + error.message;
                        }
                    }
                    // A failed open closes both handles. Publish readiness only after setup succeeds.
                    next.ready = true;
                }
            } catch (const DemoError& error) {
                next.error = error.message;
            } catch (const std::exception& error) {
                next.error = error.what();
            } catch (...) {
                next.error = "Unexpected camera failure";
            }
            if (request.open && !next.ready) {
                next.description = "Camera disconnected";
                close_streams();
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                capture_state_ = std::move(next);
                capture_completed_ = request.generation;
                handled = request.generation;
            }
            capture_changed_.notify_all();
            continue;
        }

        bool ready, dual, preview_timed_out;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            ready = capture_state_.active && capture_state_.ready;
            dual = capture_state_.dual_preview;
            // The HD substream can silently stop while the main camera still works.
            preview_timed_out = dual && capture_state_.analysis_frame &&
                capture_state_.last_analysis_ms - capture_state_.last_frame_ms >= CaptureState::frame_timeout_ms;
        }
        if (!ready) {
            const bool light_off = lighting.setActive(false);
            std::unique_lock<std::mutex> lock(mutex_);
            const auto requested = [&] {
                return stopping_ || capture_request_.generation != handled;
            };
            if (light_off) capture_changed_.wait(lock, requested);
            else capture_changed_.wait_for(lock, std::chrono::milliseconds(250), requested);
            continue;
        }

        try {
            const auto cadence_now = monotonicMilliseconds();
            if (idle_applied != request.search_idle) {
                const int requested_fps = captureFrameRate(request.fps, request.search_idle);
                const bool camera_rate = smoke_ || camera.requestFrameRate(requested_fps);
                const bool preview_rate = smoke_ || !preview_camera.ready() || preview_camera.requestFrameRate(requested_fps);
                const char* board_rgb = std::getenv("HIFACE_RGBIR_WIDE_RGB_DEVICE");
                recycle_idle_analysis = request.search_idle && dual && !camera_rate &&
                    board_rgb && *board_rgb && request.device == board_rgb;
                std::fprintf(stderr, "[SearchPower] %s preview_target=%d hardware_rate=%s\n",
                    request.search_idle ? "idle" : "active", requested_fps,
                    camera_rate && preview_rate ? "requested" : "unsupported; processing throttled");
                idle_applied = request.search_idle;
                fps_start = next_analysis_capture = next_preview_capture = cadence_now;
                frames = 0;
            }
            const auto preview_interval = request.search ? 1000 / captureFrameRate(request.fps, request.search_idle) : kPreviewIntervalMs;
            const auto analysis_interval = request.search
                ? (request.search_idle ? int64_t(HIFACE_IDLE_FRAME_INTERVAL_MS) : kSearchActiveAnalysisIntervalMs)
                : kAnalysisIntervalMs;
            lighting.setActive(!smoke_ && request.white_light_until > cadence_now);
            // Both active and idle capture have deadlines. Sleep until the next
            // due stream instead of polling every millisecond between frames.
            //
            // 活跃和待机采集都有截止时间；等待下一路到期，避免帧间每毫秒轮询。
            const auto next_capture = std::min(next_preview_capture, next_analysis_capture);
            if (cadence_now < next_capture) {
                std::unique_lock<std::mutex> lock(mutex_);
                capture_changed_.wait_for(lock, std::chrono::milliseconds(next_capture - cadence_now), [&] {
                    return stopping_ || capture_request_.generation != handled || capture_request_.search_idle != idle_applied ||
                        capture_request_.white_light_until != request.white_light_until;
                });
                continue;
            }
            std::shared_ptr<CameraFrame> frame, analysis_frame;
            const auto now = monotonicMilliseconds();
            if (smoke_) {
                next_preview_capture = next_analysis_capture = advanceSearchDeadline(next_preview_capture, now, preview_interval);
                std::lock_guard<std::mutex> lock(mutex_);
                frame = analysis_frame = capture_state_.frame;
            } else {
                if (dual) {
                    try {
                        if (now >= next_preview_capture) {
                            auto candidate = preview_pool.acquire();
                            if (candidate && preview_camera.readPreview(*candidate, request.preview_output_width,
                                    request.preview_output_height, 10)) {
                                frame = std::move(candidate);
                                next_preview_capture = advanceSearchDeadline(next_preview_capture, now, preview_interval);
                            } else if (preview_timed_out) throw DemoError{"HD preview timed out"};
                        }
                    } catch (const DemoError& error) {
                        preview_camera.close();
                        std::lock_guard<std::mutex> lock(mutex_);
                        capture_state_.dual_preview = false;
                        capture_state_.description = camera.description() + " | HD preview fallback: " + error.message;
                    }
                    if (now >= next_analysis_capture) {
                        auto candidate = analysis_pool.acquire();
                        if (candidate && camera.readAnalysis(*candidate)) {
                            analysis_frame = std::move(candidate);
                            next_analysis_capture = advanceSearchDeadline(next_analysis_capture, now, analysis_interval);
                        }
                    } else if (frame && recycle_idle_analysis) {
                        // The T92P ISP delivers five frames per idle analysis interval
                        // into four buffers. Recycle them on the intervening preview.
                        camera.recycleAnalysisBuffers();
                    }
                    if (!frame && !analysis_frame) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        continue;
                    }
                } else {
                    auto candidate = preview_pool.acquire();
                    if (!candidate || !camera.read(*candidate, 10)) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                        continue;
                    }
                    frame = analysis_frame = std::move(candidate);
                    next_preview_capture = next_analysis_capture = advanceSearchDeadline(next_preview_capture, now, preview_interval);
                }
            }
            if (!smoke_) {
                if (frame) zoomCameraFrame(*frame, request.zoom_percent);
                if (analysis_frame && analysis_frame != frame) zoomCameraFrame(*analysis_frame, request.zoom_percent);
            }
            const auto captured = monotonicMilliseconds();
            if (frame) ++frames;
            std::lock_guard<std::mutex> lock(mutex_);
            if (capture_request_.generation != handled || !capture_state_.active) continue;
            if (frame) {
                capture_state_.frame = std::move(frame);
                capture_state_.last_frame_ms = captured;
                ++capture_state_.sequence;
            }
            if (analysis_frame) {
                capture_state_.analysis_frame = std::move(analysis_frame);
                capture_state_.last_analysis_ms = captured;
                ++capture_state_.analysis_sequence;
                work_changed_.notify_one();
                if (!capture_state_.dual_preview && !capture_state_.frame)
                    capture_state_.frame = capture_state_.analysis_frame;
            }
            const auto fps_interval = captured - fps_start;
            if (fps_interval >= 1000) {
                capture_state_.fps = frames * 1000.0 / fps_interval;
                frames = 0;
                fps_start = captured;
            }
        } catch (const DemoError& error) {
            disconnect(error.message);
        } catch (const std::exception& error) {
            disconnect(error.what());
        }
    }
    close_streams();
}
void DesktopApp::run(const std::string& models, const std::string& database, std::string device, bool smoke, const std::string& assets) {
    RuntimeInfo runtime;
    const auto read_version = [&] {
        // Read only sdkVersion from the loaded SDK's public profile API. A
        // failed query stays "unavailable"; the declared version is not actual.
        //
        // 仅从已加载 SDK 的公开接口提取 sdkVersion；查询失败保持未知，不把声明版本当实际版本。
        char profile[4096]{}; size_t size = 0;
        if (hiface_linux_license_profile_v1(profile, sizeof(profile), &size) != HIFACE_STATUS_OK) return;
        const std::string value(profile, size), key = "\"sdkVersion\":\"";
        const auto begin = value.find(key);
        if (begin == value.npos) return;
        const auto end = value.find('"', begin + key.size());
        if (end == value.npos) return;
        const auto version = value.substr(begin + key.size(), end - begin - key.size());
        if (!version.empty() && version.size() <= 48 && version.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.+-") == version.npos)
            runtime.actual_sdk = version;
    };
    uint64_t active_page_generation = 0;
    auto publish = [&](std::shared_ptr<ViewState> state) {
        state->runtime = runtime;
        std::lock_guard<std::mutex> lock(mutex_);
        if(state->ready && active_page_generation != page_generation_) return;
        if(!state->ready && state->failed)pending_writes_=0; // The worker is terminating; no queued operation can start.
        state->writes_pending=pending_writes_>0;
        state->visual_revision = ++visual_revision_;
        if (state->ready && state->photo_search_generation != photo_generation_) {
            state->photo_search_generation = photo_generation_; state->photo_search_busy = state->busy = true;
            state->search_photo.reset(); state->photo_search.reset(); state->search_photo_path.clear(); state->failed = false; state->status = state_->status;
        }
        state_ = std::move(state);
    };
    try {
        read_version();
        const auto data = std::filesystem::path(database).has_parent_path() ? std::filesystem::path(database).parent_path() : std::filesystem::path(".");
        const auto fixture = std::filesystem::path(assets) / "features_10000.json";
        const std::string demo_features = std::filesystem::exists(fixture) ? fixture.string() : "";
        std::filesystem::create_directories(data);
        // The ordinary workflow owns its SDK and database handles on this
        // thread. Dual-camera search opens separate handles for its worker.
        FaceWorkflow workflow(models, database);
        const bool embedded=embeddedDisplay();
        RgbIrSettings rgbir_settings;
        uint64_t rgbir_settings_attempt = 0;
        std::string rgbir_settings_error;
        try { if(embedded)rgbir_settings = loadRgbIrSettings(database); }
        catch (const DemoError& error) { rgbir_settings_error = error.message; }
        catch (const std::exception&) { rgbir_settings_error = "Cannot read dual-camera settings."; }
        SearchBacklight backlight;
        std::unique_ptr<rgbir::DesktopSearch> dual_search;
        const auto publish_rgbir = [this](std::shared_ptr<const RgbIrView> view) {
            std::lock_guard<std::mutex> lock(mutex_);
            rgbir_view_ = std::move(view);
            ++visual_revision_;
        };
        const auto stop_rgbir = [&] {
            // Join outside mutex_: the capture thread may still be publishing.
            // After the join, no frame from this run can replace the cleared view.
            dual_search.reset();
            publish_rgbir(nullptr);
        };
        const auto start_rgbir = [&] {
            if (!embedded || smoke || !rgbir_settings.hasDevices()) return;
            // Hand off the global backlight before the dual-camera worker starts.
            backlight.restore();
            const char* stats = std::getenv("HIFACE_RGBIR_STATS");
            dual_search = std::make_unique<rgbir::DesktopSearch>(database, rgbir_settings, publish_rgbir,
                stats && std::string_view(stats) == "1");
        };
        const char* fixed_env = std::getenv("HIFACE_FIXED_CAMERA_DEVICE");
        const std::string fixed_camera = fixed_env ? fixed_env : "";
        require(fixed_camera.empty() || fixed_camera == device, "The configured board camera differs from the startup device");
        const auto startup_device = device;
        std::vector<CameraDevice> camera_devices;
        bool failed = false;
        int system_error = 0;
        uint64_t settings_attempt = 0, photo_generation = 0;
        uint64_t enrollment_attempt = 0;
        uint64_t metadata_attempt = 0, gallery_attempt = 0, gallery_revision = 0;
        uint64_t comparison_completed[2]{};
        std::string page = "home", gallery_id, gallery_group, gallery_tag;
        std::shared_ptr<const Image> detection_photo;
        // Android keeps the photo-search Activity beneath library management.
        // Retain its immutable result only while that child page is open.
        //
        // 与 Android 一样，仅在人脸库子页打开期间保留图片搜索页的不可变结果。
        std::shared_ptr<Image> suspended_photo;
        std::shared_ptr<const ImageSearchReport> suspended_report;
        std::string suspended_photo_path;
        double suspended_photo_ms = 0;
        uint32_t gallery_offset = 0;
        int next_index = 0;
        SearchPowerPolicy search_power;
        CameraRecovery camera_recovery;
        std::string camera_failure_message;
        bool resume_search_after_camera_failure = false;
        int64_t analysis_fps_start = monotonicMilliseconds(), next_analysis = analysis_fps_start, last_publish = 0;
        uint64_t analyzed_sequence = 0;
        uint32_t analysis_frames = 0;
        uint64_t completed_analyses = 0;
        double analysis_fps = 0;
        int overlay_width = 0, overlay_height = 0;
        int64_t overlay_frame_ms = 0;
        uint64_t overlay_generation = 0;
        auto update_next_index = [&] {
            if (device.rfind("/dev/video", 0) == 0)
                try { next_index = std::stoi(device.substr(10)); } catch (...) {}
        };
        update_next_index();
        auto connect = [&](bool reset_flow = true) {
            search_power.reset(); backlight.update(false, false);
            require(fixed_camera.empty() || device == fixed_camera, "This board uses the fixed camera " + fixed_camera);
            if (reset_flow) workflow.clearPageResults();
            const bool search = cameraPage(page) && demoPage(page)->camera_mode == 'S';
            configureCapture(device, workflow.settings(), true, search);
            analyzed_sequence = 0;
            workflow.search_overlay = {};
            overlay_frame_ms = 0;
            analysis_fps_start = next_analysis = monotonicMilliseconds();
            analysis_frames = 0;
            analysis_fps = 0;
            if (reset_flow) workflow.status = "Camera connected. Look at the camera.";
        };
        auto camera_needs_reconnect = [&] {
            const auto capture = captureSnapshot();
            return !capture.active || !capture.hasFreshFrames(monotonicMilliseconds());
        };
        bool page_record_video = false;
        auto start_page_camera = [&] {
            const auto* feature=demoPage(page);
            if(!feature || !feature->camera_mode)return;
            if(feature->camera_mode=='S' && workflow.mode()=='P')workflow.enterPausedSearch();
            else if(feature->camera_mode!='D')workflow.action(feature->camera_mode, page_record_video);
        };
        auto reconnect_page_camera = [&] {
            const bool photo = bool(workflow.image_first);
            connect(photo);
            // RGB search starts from its page or a camera connection, with no separate Start button.
            if (photo || (page == "camera" && workflow.mode() == 'D')) start_page_camera();
        };
        workflow.status = "Choose a feature from Home to begin.";
        auto gallery = [&](bool append = false) {
            ++gallery_attempt;
            if (!append) { ++gallery_revision; gallery_offset = 0; }
            workflow.loadGallery(gallery_offset, gallery_id, gallery_group, gallery_tag, append);
        };
        while (!stopping_) {
            std::vector<Command> commands;
            { std::lock_guard<std::mutex> lock(mutex_); commands.swap(commands_); }
            bool workflow_updated = !commands.empty();
            for (const auto& command : commands) {
                if(cancellable(command) && command.page_generation != page_generation_) continue;
                if(command.type=="page"){active_page_generation=command.page_generation;photo_generation=photo_generation_;}
                if(command.type=="gallery-more" && (page!="gallery" || workflow.importing())){++gallery_attempt;continue;}
                const bool comparison_command = command.type == "preview-photo";
                const int comparison_slot = comparison_command && command.values.at(0) == "second" ? 1 : 0;
                if (comparison_command && command.request_id != comparison_generations_[comparison_slot]) continue;
                const bool photo_command = command.type == "image-search" || command.type == "cancel-image-search";
                if (photo_command && command.request_id != photo_generation_) continue;
                if (photo_command) photo_generation = command.request_id;
                // Only an explicit camera/flow change replaces recovery intent.
                //
                // 镜像、元数据等操作及已取消的旧任务不能丢失断线前的搜索状态。
                if (command.type == "page" || command.type == "connect" || command.type == "restart-camera" ||
                    command.type == "next" || command.type == "action" || command.type == "pause" ||
                    command.type == "settings" || command.type == "image") {
                    camera_recovery.reset();
                    camera_failure_message.clear();
                    resume_search_after_camera_failure = false;
                }
                if (command.type == "settings") ++settings_attempt;
                if (command.type == "confirm-enrollment") ++enrollment_attempt;
                if (command.type == "metadata") ++metadata_attempt;
                auto working = std::make_shared<ViewState>(*snapshot());
                working->busy = true; working->can_cancel = cancellable(command); working->failed = false; working->status = command.type == "image-search" ? "Detecting and searching every face..." : (command.type == "image" || command.type == "import-photo") ? "Processing photo" : command.type == "import" ? "Reading import source" : "Applying request";
                publish(working);
                try {
                    failed = false; system_error = 0;
                    const auto& v = command.values;
                    if(command.type.rfind("uvc-",0)==0)require(embedded,"Dual-camera controls are available only in the embedded Demo");
                    if (workflow.importing()) require(command.type == "cancel-import" || command.type == "gallery",
                        "Stop the import before another operation");
                    if (command.type == "page") {
                        const auto& next_page = v.at(0);
                        require(next_page == "home" || pageAvailable(next_page, embedded), "Feature page is unavailable in this Demo mode");
                        search_power.reset();
                        if (page == "gallery" && next_page != "gallery") {
                            workflow.gallery_rows.clear();
                            workflow.gallery_has_more = false;
                            workflow.gallery_next_offset = 0;
                        }
                        const bool returning_to_photo = page == "gallery" && next_page == "image-search";
                        if (page == "image-search" && next_page == "gallery") {
                            suspended_photo = workflow.search_photo;
                            suspended_report = workflow.photo_search;
                            suspended_photo_path = workflow.search_photo_path;
                            suspended_photo_ms = workflow.inference_ms;
                        } else if (!returning_to_photo) {
                            suspended_photo.reset();
                            suspended_report.reset();
                            suspended_photo_path.clear();
                        }

                        if (page == RgbIrSearchPage::route) stop_rgbir();
                        workflow.clearPageResults();
                        if ((next_page == "verification" || next_page == "liveness") && !command.fields.empty())
                            workflow.applyFaceFlowOptions(parseSettings(command.fields));
                        take_photo_ = false;
                        detection_photo.reset();
                        page = next_page;
                        page_record_video = command.record_video && (page == "verification" || page == "liveness");
                        analysis_fps = 0;
                        analysis_frames = 0;
                        comparison_completed[0] = comparison_generations_[0];
                        comparison_completed[1] = comparison_generations_[1];
                        if (returning_to_photo) {
                            workflow.search_photo = std::move(suspended_photo);
                            workflow.photo_search = std::move(suspended_report);
                            workflow.search_photo_path = std::move(suspended_photo_path);
                            workflow.inference_ms = suspended_photo_ms;
                        }
                        if (cameraPage(page)) {
                            // Resolve the selected reference before starting verification.
                            if (page == "verification" && v.size() > 1) workflow.selectCapturedReference(v.at(1));
                            if (!smoke && fixed_camera.empty() && !workflow.settings().camera_default_device.empty()) {
                                device = demo_camera_devices::resolve(demo_camera_devices::enumerate(),
                                    workflow.settings().camera_default_device, startup_device);
                                update_next_index();
                            }
                            connect();
                            const auto mode = demoPage(page)->camera_mode;
                            if (mode != 'D') {
                                if (mode == 'S' && v.size() > 1 && v[1] == "paused") workflow.enterPausedSearch();
                                else workflow.action(mode, page_record_video);
                            }
                        } else configureCapture(device, workflow.settings(), false);
                        if (page == "camera-settings" && !smoke) camera_devices = demo_camera_devices::enumerate();
                        if (page == "gallery") {
                            gallery_offset = 0; gallery_id.clear(); gallery_group.clear(); gallery_tag.clear(); gallery();
                        }
                        if (page == "recognition") workflow.loadCapturedFaces();
                        if (page == "references") { workflow.loadCapturedFaces(); workflow.status = "Select a captured Face ID to verify."; }
                        if (page == "image-search") workflow.status = workflow.photoSearchSummary();
                        if (page == "camera-settings") workflow.status = "Camera preferences save automatically. Open a camera feature to use them.";
                        if (page == "home") workflow.status = "Choose a feature from Home to begin.";
                        if (page == RgbIrSearchPage::route) {
                            workflow.status = RgbIrSearchPage::status;
                            start_rgbir();
                        }
                        if (page == "images") workflow.status = "Choose two photos to compare. Photo comparison does not perform liveness.";
                        if (page == "settings") workflow.status = "Edit this feature's settings, apply to save, then go back.";
                    } else if (command.type == "image-search") {
                        if (page == RgbIrSearchPage::route) stop_rgbir();
                        page = "image-search"; configureCapture(device, workflow.settings(), false);
                        workflow.searchPhoto(v.at(0), [&] { return stopping_ || command.request_id != photo_generation_ || command.page_generation != page_generation_; });
                    } else if (command.type == "cancel-image-search") { workflow.clearPhotoSearch(); workflow.status = "Photo search cancelled.";
                    } else if (command.type == "action") {
                        search_power.reset();
                        if (v.at(0).at(0) != 'X' && camera_needs_reconnect()) connect(false);
                        workflow.action(v.at(0).at(0), page_record_video);
                    } else if (command.type == "connect") {
                        require(!v.at(0).empty(), "Choose a camera device before connecting");
                        require(fixed_camera.empty() || v.at(0) == fixed_camera, "This board uses the fixed camera " + fixed_camera);
                        device = v.at(0);
                        reconnect_page_camera();
                    } else if(command.type=="restart-camera") {
                        const bool paused=workflow.mode()=='P';
                        connect();
                        if(paused && page=="camera")workflow.enterPausedSearch();else start_page_camera();
                    }
                    else if (command.type == "next") {
                        if (!fixed_camera.empty()) {
                            device = fixed_camera; connect(false);
                        } else {
                            const auto previous_device=device;
                            bool connected = false;
                            for (int i = 0; i < 64; ++i) {
                                next_index = (next_index + 1) % 64; device = "/dev/video" + std::to_string(next_index);
                                if (!std::filesystem::exists(device)) continue;
                                try { reconnect_page_camera(); connected = true; break; } catch (const DemoError&) {}
                            }
                            if (!connected) {
                                device=previous_device;
                                try { connect(false);workflow.status="No other usable camera. The previous camera is selected."; }
                                catch(const DemoError& error){failed=true;workflow.status="No usable camera. "+error.message;}
                            }
                        }
                    } else if (command.type == "mirror") workflow.toggleMirror();
                    else if (command.type == "pause") {
                        search_power.reset();
                        if (workflow.mode() == 'P' && camera_needs_reconnect()) connect(false);
                        workflow.pauseSearch(); overlay_frame_ms = 0;
                        analysis_fps = 0; analysis_frames = 0;
                        analysis_fps_start = next_analysis = monotonicMilliseconds();
                    }
                    else if (command.type == "settings") { workflow.applySettings(parseSettings(command.fields)); }
                    else if (command.type == "uvc-toggle") {
                        if (page == RgbIrSearchPage::route) {
                            const auto view = snapshot()->rgbir;
                            const bool running = dual_search && (!view || view->running);
                            stop_rgbir();
                            if (!running) start_rgbir();
                        }
                    }
                    else if (command.type == "uvc-save-settings") {
                        ++rgbir_settings_attempt;
                        try {
                            require(page == RgbIrSearchPage::route, "Open the dual-camera search page to apply these settings.");
                            const auto next = parseRgbIrSettings(command.fields);
                            saveRgbIrSettings(database, next);
                            rgbir_settings = next;
                            rgbir_settings_error.clear();
                        } catch (const DemoError& error) { rgbir_settings_error = error.message; }
                        catch (const std::exception&) { rgbir_settings_error = "Cannot save dual-camera settings."; }
                        if (rgbir_settings_error.empty()) {
                            stop_rgbir();
                            start_rgbir();
                        }
                    }
                    else if (command.type == "confirm-enrollment") { workflow.confirmEnrollment(v.at(0), v.at(1), v.at(2)); }
                    else if (command.type == "capture-reference") workflow.selectCapturedReference(v.at(0));
                    else if (command.type == "delete-captured-reference") workflow.deleteCapturedReference(v.at(0));
                    else if (command.type == "preview-photo") {
                        workflow.previewComparisonPhoto(comparison_slot == 0, v.at(1), [&] { return stopping_ || command.request_id != comparison_generations_[comparison_slot]; });
                        comparison_completed[comparison_slot] = command.request_id;
                    }
                    else if (command.type == "image") {
                        configureCapture(device, workflow.settings(), false); analysis_fps = 0; analysis_frames = 0;
                        workflow.imageOperation(v.at(0), v.at(1), v.at(2), v.at(3), v.at(4), v.at(5));
                    }
                    else if (command.type == "gallery") {
                        gallery_offset = static_cast<uint32_t>(std::stoul(v.at(0))); gallery_id = v.at(1); gallery_group = v.at(2); gallery_tag = v.at(3); gallery();
                    } else if (command.type == "gallery-more") {
                        if (page == "gallery" && gallery_id.empty() && workflow.gallery_has_more &&
                            std::stoull(v.at(1)) == gallery_revision && std::stoul(v.at(0)) == workflow.gallery_next_offset) {
                            gallery_offset = workflow.gallery_next_offset; gallery(true);
                        } else ++gallery_attempt;
                    } else if (command.type == "delete") { workflow.deleteEntry(v.at(0));const auto result=workflow.status;gallery();workflow.status=result; }
                    else if (command.type == "metadata") { workflow.updateEntry(v.at(0), v.at(1), v.at(2));const auto result=workflow.status;gallery();workflow.status=result; }
                    else if (command.type == "reference") workflow.selectReference(v.at(0));
                    else if (command.type == "clear-reference") workflow.clearReference();
                    else if (command.type == "import" || command.type == "import-photo") {
                        if (command.type == "import-photo") workflow.startImport("", "local", v);
                        else workflow.startImport(v.at(0), v.at(1));
                        gallery_id.clear(); gallery_group.clear(); gallery_tag.clear();
                    }
                    else if (command.type == "cancel-import") { workflow.cancelImport(); const auto status = workflow.status; gallery(); workflow.status = status; }
                } catch (const DemoError& error) {
                    failed = true; workflow.status = error.message;
                    system_error = error.sdk_status_known ? storageError(database, error.status) : 0;
                    if (!error.sdk_status_known && captureSnapshot().error == error.message) {
                        camera_failure_message = error.message;
                        resume_search_after_camera_failure = workflow.mode() == 'S' ||
                            (command.type == "page" && cameraPage(page) && demoPage(page)->camera_mode == 'S') ||
                            (page == "camera" && workflow.mode() != 'P' && (command.type == "connect" || command.type == "next")) ||
                            (command.type == "action" && !command.values.empty() && command.values[0] == "S");
                    }
                    if (command.type == "action" && !command.values.empty()) workflow.showFlowError(command.values[0][0], error);
                    if (command.type == "page" && !command.values.empty() && cameraPage(command.values[0]))
                        workflow.showFlowError(demoPage(command.values[0])->camera_mode, error);
                    std::fprintf(stderr, "[Demo] %s\n", error.message.c_str());
                }
                catch (const std::filesystem::filesystem_error& error) { failed = true; system_error = error.code().value(); workflow.status = error.what(); }
                catch (const std::exception& error) { failed = true; workflow.status = error.what(); }
                catch (...) { failed = true; workflow.status = "Unexpected command failure"; }
                if(writesData(command))--pending_writes_;
                // The recognition menu keeps only confirmed portraits after its preview closes.
                if (page == "recognition" && !workflow.pendingEnrollment()) {
                    workflow.image_first.reset();
                    workflow.aligned_preview.reset();
                }
            }
            if (workflow.importing()) {
                try {
                    workflow.stepImport();
                    if (!workflow.importing()) {
                        gallery_id = workflow.imported_photo_id;
                        const auto status = workflow.status;
                        gallery();
                        workflow.status = status;
                        workflow_updated = true;
                    }
                } catch (const DemoError& error) { failed = true; workflow.status += " | " + error.message; }
                catch (const std::exception& error) { failed = true; workflow.cancelImport(); workflow.status = error.what(); }
            }
            const auto recovery_capture = captureSnapshot();
            const auto recovery_now = monotonicMilliseconds();
            const bool recovery_eligible = !smoke_ && cameraPage(page) && recovery_capture.active &&
                !workflow.importing() && !workflow.pendingEnrollment() && !workflow.resultPending();
            if (!recovery_eligible) camera_recovery.reset();
            else {
                // Give a newly opened ISP stream its existing three-second warmup.
                const bool warming = recovery_capture.ready && !recovery_capture.frame
                    && recovery_now - recovery_capture.last_frame_ms < CaptureState::frame_timeout_ms;
                if (!warming && camera_recovery.retry(recovery_now, recovery_capture.hasFreshFrames(recovery_now))) {
                    std::fprintf(stderr, "[CameraRecovery] Reopening current camera, attempt=%u\n", camera_recovery.attempt());
                    try {
                        connect(false);
                        // Clear only the error originating in this camera. A license,
                        // model, database or flow-result failure is never retried here.
                        if (!camera_failure_message.empty() && workflow.status == camera_failure_message) {
                            failed = false; system_error = 0;
                            if (resume_search_after_camera_failure) {
                                try { workflow.action('S'); }
                                catch (const DemoError& error) {
                                    failed = true;
                                    system_error = error.sdk_status_known ? storageError(database, error.status) : 0;
                                    workflow.showFlowError('S', error);
                                }
                            } else workflow.status = "Camera reconnected.";
                            camera_failure_message.clear();
                            resume_search_after_camera_failure = false;
                        }
                        std::fprintf(stderr, "[CameraRecovery] Camera reopened; mode=%c\n", workflow.mode());
                    } catch (const DemoError& error) {
                        std::fprintf(stderr, "[CameraRecovery] %s\n", error.message.c_str());
                    }
                    workflow_updated = true;
                }
            }
            const bool analyze = cameraPage(page) && workflow.mode() != 'P' && !workflow.importing() && !workflow.pendingEnrollment() && !workflow.resultPending();
            // A live camera with skipped detections must not keep an old idle decision.
            //
            // 即使相机仍在出帧，连续未完成检测也要撤销旧的待机判断。
            search_power.expire(monotonicMilliseconds());
            const bool power_enabled = analyze && workflow.mode() == 'S' && !failed
                && captureSnapshot().hasFreshFrames(monotonicMilliseconds());
            if (!power_enabled) search_power.reset();
            if (analyze) {
                const auto latest = captureSnapshot();
                const auto now = monotonicMilliseconds();
                if (!latest.error.empty()) {
                    if (camera_failure_message.empty())
                        resume_search_after_camera_failure = workflow.mode() == 'S';
                    camera_failure_message = latest.error;
                    failed = true;
                    workflow.showFlowError(workflow.mode(), DemoError{latest.error});
                } else if (latest.ready && latest.analysis_frame && latest.analysis_sequence != analyzed_sequence && now >= next_analysis) {
                    analyzed_sequence = latest.analysis_sequence;
                    const auto begin = now;
                    const char active_mode = workflow.mode();
                    const bool was_idle = search_power.idle();
                    try {
                        // Consume the UI request once. Copy the next analysis frame without checking pose again.
                        //
                        // 按下快门后，工作线程取下一帧送检图像，不再复核角度。预览帧和送检帧的分辨率可能不同。
                        if (page == "detection" && take_photo_.exchange(false))
                            detection_photo = std::make_shared<Image>(latest.analysis_frame->toRgba());
                        // Commit boxes, identity and same-frame liveness together below.
                        // A provisional Searching snapshot would erase them once per frame.
                        //
                        // 下方一次性发布框、身份和本帧活体结果；中途发布 Searching 会导致逐帧闪烁。
                        const bool processed = workflow.process(*latest.analysis_frame);
                        ++completed_analyses;
                        if (processed) {
                            if (power_enabled) search_power.observeFrame(latest.last_analysis_ms, monotonicMilliseconds(), !workflow.boxes.empty());
                            ++analysis_frames;
                            overlay_width = latest.analysis_frame->width; overlay_height = latest.analysis_frame->height;
                            overlay_frame_ms = latest.last_analysis_ms; overlay_generation = latest.generation;
                        }
                    } catch (const DemoError& error) {
                        search_power.reset();
                        failed = true; overlay_frame_ms = 0; workflow.showFlowError(active_mode, error);
                    }
                    workflow_updated = true;
                    next_analysis = was_idle != search_power.idle() ? begin + search_power.analysisInterval() :
                        advanceSearchDeadline(next_analysis, begin, search_power.analysisInterval());
                }
            }
            const auto white_light_until = power_enabled && !failed && search_power.lightOn()
                ? overlay_frame_ms + kSearchLightFreshnessMs : 0;
            setCapturePolicy(search_power.idle(), white_light_until);
            backlight.update(embedded && power_enabled && !failed, search_power.idle());
            if (!analyze || workflow.pendingEnrollment() || workflow.resultPending()) { analysis_fps = 0; analysis_frames = 0; }
            const auto now = monotonicMilliseconds();
            if (now - analysis_fps_start >= 1000) {
                analysis_fps = analysis_frames * 1000.0 / std::max<int64_t>(1, now - analysis_fps_start);
                analysis_frames = 0;
                analysis_fps_start = now;
            }
            // Capture snapshots carry the newest preview independently. Only
            // copy the larger workflow/gallery state after actual work or the
            // one-second status heartbeat, not 33 times per second while idle.
            //
            // 采集快照独立携带最新预览；仅在实际工作完成或一秒状态心跳时复制较大的工作流与库状态，不在空闲时每秒复制 33 次。
            if (now - last_publish >= 1000 || workflow_updated || (workflow.importing() && now - last_publish >= 30)) {
                const auto capture = captureSnapshot();
                auto state = std::make_shared<ViewState>();
                state->ready = true; state->importing = workflow.importing(); state->connected = capture.ready;
                state->search_frame_image = workflow.search_frame_image;
                state->search_idle = search_power.idle();
                state->pending_enrollment = workflow.pendingEnrollment(); state->enrollment_generation = workflow.enrollmentGeneration();
                state->pending_capture_kind = workflow.pendingCaptureKind(); state->captured_faces = workflow.captured_faces;
                state->enrollment_attempt = enrollment_attempt;
                state->metadata_attempt = metadata_attempt; state->gallery_attempt = gallery_attempt; state->gallery_revision = gallery_revision;
                state->gallery_next_offset = workflow.gallery_next_offset; state->gallery_has_more = workflow.gallery_has_more; state->gallery_query_id = gallery_id;
                state->saved_capture_generation = workflow.saved_capture_generation; state->saved_capture_kind = workflow.saved_capture_kind;
                state->flow_result_pending = workflow.resultPending(); state->flow_result_generation = workflow.flow_result_generation; state->result_title = workflow.result_title;
                state->flow_result_can_retry = workflow.result_can_retry; state->flow_result_passed = workflow.result_passed;
                state->recognition_result = workflow.recognition_result;
                state->flow_result_frame = workflow.result_frame;
                state->comparison_first_processing = comparison_completed[0] != comparison_generations_[0];
                state->comparison_second_processing = comparison_completed[1] != comparison_generations_[1];
                state->comparison_first_ready = workflow.comparison_first_ready && !state->comparison_first_processing;
                state->comparison_second_ready = workflow.comparison_second_ready && !state->comparison_second_processing;
                state->comparison_first_error = workflow.comparison_first_error; state->comparison_second_error = workflow.comparison_second_error;
                state->comparison_similarity = state->comparison_first_processing || state->comparison_second_processing ? std::nullopt : workflow.comparison_similarity;
                state->failed = failed; state->system_error = failed ? system_error : 0; state->settings_attempt = settings_attempt;
                state->photo_search_generation = photo_generation;
                state->search_photo = workflow.search_photo; state->photo_search = workflow.photo_search; state->search_photo_path = workflow.search_photo_path;
                state->import_saved = workflow.import_saved; state->import_failed = workflow.import_failed;
                state->import_blurry = workflow.import_blurry; state->import_processed = workflow.import_processed; state->import_total = workflow.import_total;
                state->status = workflow.status; state->camera = capture.description;
                state->device = device; state->reference = workflow.reference_id; state->data_directory = data.string();
                state->fixed_camera_device = fixed_camera;
                if (page == "camera-settings") state->camera_devices = camera_devices;
                state->demo_features = demo_features;
                state->mode = workflow.mode(); state->count = workflow.gallery_count; state->filtered_count = workflow.filtered_count; state->gallery_offset = workflow.gallery_offset;
                state->settings = workflow.settings(); state->milliseconds = workflow.inference_ms;
                state->rgbir_settings = rgbir_settings;
                state->rgbir_available = embedded;
                state->rgbir_settings_attempt = rgbir_settings_attempt;
                state->rgbir_settings_error = rgbir_settings_error;
                state->fps = capture.fps; state->analysis_fps = analysis_fps; state->frame = capture.frame;
                state->preview_sequence = capture.sequence;
                state->detection_photo = detection_photo;
                state->analysis_sequence = completed_analyses;
                state->camera_stalled = capture.stalled(now);
                if (cameraPage(page) && state->camera_stalled)
                    state->status = "No fresh camera frames. Use Reconnect to retry the current camera.";
                if (cameraPage(page)) {
                    state->overlay_frame_ms = overlay_frame_ms; state->overlay_capture_generation = overlay_generation;
                    state->search_score_until_ms = workflow.search_overlay.score_until_ms;
                    state->overlay_preview_width = capture.frame ? capture.frame->width : 0;
                    state->overlay_preview_height = capture.frame ? capture.frame->height : 0;
                    if (capture.ready && state->mode != 'P' && state->overlayFresh(monotonicMilliseconds(), capture.last_frame_ms, capture.generation))
                        state->camera_boxes = std::make_shared<const std::vector<Box>>(previewBoxes(workflow.boxes, overlay_width, overlay_height, capture.frame.get()));
                } else state->boxes = workflow.boxes;
                state->gallery = workflow.gallery_rows; state->image_first = workflow.image_first; state->image_second = workflow.image_second; state->aligned_preview = workflow.aligned_preview;
                state->image_matches = workflow.image_matches;
                publish(state); last_publish = now;
            }
            if (workflow.importing()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            else {
                std::unique_lock<std::mutex> lock(mutex_);
                auto deadline = last_publish + 1000;
                if (analyze && capture_state_.ready && capture_state_.analysis_frame && capture_state_.analysis_sequence != analyzed_sequence)
                    deadline = std::min(deadline, std::max(now + 1, next_analysis));
                // Wake on a newly published frame even if it arrives just before
                // next_analysis. The next loop can then wait for that deadline;
                // otherwise the early notification is lost until another frame.
                //
                // 新帧即使略早于 next_analysis 也应唤醒，下一轮再等待识别截止时间；
                // 否则会错过本次通知，一直多等到另一帧到达。
                const auto waiting_sequence = capture_state_.analysis_sequence;
                work_changed_.wait_for(lock, std::chrono::milliseconds(std::max<int64_t>(1, deadline - now)), [&] {
                    return stopping_ || !commands_.empty() || (analyze && !workflow.pendingEnrollment() && !workflow.resultPending() && capture_state_.ready &&
                        capture_state_.analysis_sequence != waiting_sequence);
                });
            }
        }
        configureCapture(device, workflow.settings(), false);
        workflow.cancelImport(); workflow.stop();
    } catch (const DemoError& error) {
        if (runtime.actual_sdk.empty()) read_version();
        auto state = std::make_shared<ViewState>();
        state->failed = true; state->initialization_status = error.sdk_status_known ? error.status : HIFACE_STATUS_OK;
        state->system_error = error.sdk_status_known ? storageError(database, error.status) : 0;
        state->status = "SDK initialization failed: " + error.message;
        const auto now = std::time(nullptr); std::tm utc{}; char formatted[32]{};
        if (gmtime_r(&now, &utc) && std::strftime(formatted, sizeof(formatted), "%Y-%m-%d %H:%M:%S UTC", &utc))
            state->device_time_utc = formatted;
        std::fprintf(stderr, "[Startup] %s | device_time=%s\n", state->status.c_str(), state->device_time_utc.c_str());
        publish(state);
    }
    catch (const std::filesystem::filesystem_error& error) {
        auto state = std::make_shared<ViewState>(); state->failed = true; state->status = error.what();
        state->system_error = error.code().value(); publish(state);
    }
    catch (const std::exception& error) { auto state = std::make_shared<ViewState>(); state->failed = true; state->status = error.what(); publish(state); }
    catch (...) { auto state = std::make_shared<ViewState>(); state->failed = true; state->status = "Unexpected worker failure"; publish(state); }
}
}
