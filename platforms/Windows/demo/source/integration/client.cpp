#include "hiface/client.hpp"
#include "hiface/database.hpp"
#include <cmath>
#include <algorithm>
#include <chrono>
#include <exception>
#include <memory>
#include <thread>
#include "hiface/hiface_windows.h"
#include "hiface/hiface_result_envelope.h"
namespace hiface {
namespace {
HiFaceCaptureConfigV1 captureConfig(const FaceCaptureConfig& config) {
    const auto output = static_cast<HiFaceCaptureOutputV1>(config.output);
    if (output < HIFACE_CAPTURE_ALIGNED_ONLY || output > HIFACE_CAPTURE_BOTH ||
        !std::isfinite(config.minSharpness) || config.minSharpness < 0 ||
        config.minSharpness > HIFACE_MAX_MIN_SHARPNESS)
        throw std::invalid_argument("Invalid capture output or minSharpness outside [0,6]");
    if (config.quality & ~HIFACE_CAPTURE_QUALITY_ALL)
        throw std::invalid_argument("Invalid capture quality selection");
    return {output, config.minSharpness, config.quality};
}
void checkCaptureQuality(const HiFaceCaptureResultV1& target, uint32_t requested) {
    const auto& q = target.quality;
    const auto score = [](float value) { return value >= 0 && value <= 1; };
    if (!std::isfinite(target.x) || !std::isfinite(target.y)
        || !std::isfinite(target.width) || target.width <= 0 || !std::isfinite(target.height) || target.height <= 0
        || q.requested != requested
        || q.has_detection_confidence != !!(requested & HIFACE_CAPTURE_QUALITY_DETECTION_CONFIDENCE)
        || (q.has_detection_confidence && !score(q.detection_confidence))
        || q.has_left_eye > !!(requested & HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE)
        || q.has_right_eye > !!(requested & HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE)
        || (q.has_left_eye && !score(q.left_eye_open_score)) || (q.has_right_eye && !score(q.right_eye_open_score))
        || q.has_head_pose > !!(requested & HIFACE_CAPTURE_QUALITY_HEAD_POSE)
        || (q.has_head_pose && (!std::isfinite(q.pitch) || !std::isfinite(q.yaw) || !std::isfinite(q.roll)))
        || q.has_sharpness != !!(requested & HIFACE_CAPTURE_QUALITY_SHARPNESS)
        || (q.has_sharpness && (!std::isfinite(q.sharpness) || q.sharpness < 0))
        || q.has_brightness != !!(requested & HIFACE_CAPTURE_QUALITY_BRIGHTNESS)
        || (q.has_brightness && (!(q.brightness >= 0 && q.brightness <= 255) || q.brightness != std::floor(q.brightness))))
        check(HIFACE_STATUS_INTERNAL_ERROR, "invalid capture quality");
}
int32_t HIFACE_CALL receiveSearchImage(const uint8_t* jpeg, size_t size, uint32_t width,
        uint32_t height, uint64_t frame_id, void* context) {
    auto& update = *static_cast<FrameUpdate*>(context);
    if (frame_id != update.frame_id) return 0;
    try {
        update.frame_jpeg.assign(jpeg, jpeg + size);
        update.frame_width = width; update.frame_height = height;
        return 1;
    } catch (...) { update.frame_jpeg.clear(); update.frame_width = update.frame_height = 0; return 0; }
}
// Scratch references are cleared on success, cancellation and exceptions.
//
// 临时参考特征在成功、取消和异常退出时都清理；返回结果另持有自身数据。
struct ClearFeature {
    Feature& value;
    ~ClearFeature() {
        // volatile 写入避免退出前的敏感数据擦除被优化器当作无效存储删除。
        volatile float* data = value.data();
        for (size_t i = 0; i < value.size(); ++i) data[i] = 0;
    }
};
int64_t nowMilliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
HiFaceFrameResultV1 frameResult(HiFaceFaceV1* faces, uint32_t capacity) {
    HiFaceFrameResultV1 result{};
    result.struct_size = sizeof(result); result.faces = faces; result.capacity = capacity;
    return result;
}
void validateImage(const Image& image) {
    if (image.width < 2 || image.height < 2
        || image.width > static_cast<int>(HIFACE_MAX_IMAGE_DIMENSION)
        || image.height > static_cast<int>(HIFACE_MAX_IMAGE_DIMENSION)
        || image.rgba.size() != static_cast<size_t>(image.width) * image.height * 4)
        throw std::runtime_error("Expected a tightly packed RGBA image with dimensions from 2 to " + std::to_string(HIFACE_MAX_IMAGE_DIMENSION));
}
}
// Configure CPU, open the gallery and load only detection capabilities.
// Flow/search-specific models are loaded lazily by their start methods.
//
// 创建 CPU 会话并打开人脸库；动作/活体能力到实际使用时再加载。
Client::Client(const std::filesystem::path& database) {
    const auto path = database.u8string();
    if (path.find('\0') != std::string::npos) throw std::invalid_argument("Database path contains NUL");
    if (hiface_get_api_version_v1() != HIFACE_C_API_VERSION_V1)
        throw std::runtime_error("HiFace DLL/header version mismatch");
    HiFaceRuntimeConfigV1 runtime{sizeof(runtime), HIFACE_C_API_VERSION_V1, 0, 0};
    check(hiface_runtime_configure_v1(&runtime), "configure CPU runtime");
    HiFaceConfigV1 config{};
    config.struct_size = sizeof(config); config.api_version = HIFACE_C_API_VERSION_V1;
    config.compute_mode = HIFACE_COMPUTE_CPU;
    config.enable_feature = config.enable_landmark = 1;
    config.eye_closed_ear_threshold = HIFACE_DEFAULT_EYE_CLOSED_EAR_THRESHOLD;
    config.mouth_open_mar_threshold = HIFACE_DEFAULT_MOUTH_OPEN_MAR_THRESHOLD;
    auto clear = [&] {
        hiface_search_close_v1(database_); hiface_session_destroy_v1(session_);
        database_ = nullptr; session_ = nullptr; loaded_.fill(false);
    };
    constexpr int delays[] = {100, 300, 900};
    for (unsigned attempt = 0;; ++attempt) {
        try {
            check(hiface_session_create_v1(&config, &session_), "create session");
            if (database.has_parent_path()) std::filesystem::create_directories(database.parent_path());
            check(hiface_search_open_v1(reinterpret_cast<const char*>(path.c_str()), &database_), "open face database");
            load(HIFACE_MODEL_DETECTOR);
            break;
        } catch (const Error& error) {
            clear();
            if (error.status != HIFACE_STATUS_BUSY || attempt >= 3) throw;
            // Release failed handles before a bounded retry, off the UI thread.
            //
            // 仅重试临时占用；先释放失败句柄，后台退避期间不持有会话或数据库。
            std::this_thread::sleep_for(std::chrono::milliseconds(delays[attempt]));
        } catch (...) { clear(); throw; }
    }
}
Client::~Client() {
    if (session_) {
        hiface_session_search_stop_v1(session_);
        hiface_session_face_flow_stop_v1(session_);
        hiface_session_destroy_v1(session_);
    }
    hiface_search_close_v1(database_);
}
void Client::load(HiFaceModelIdV1 id) {
    if (loaded_.at(static_cast<size_t>(id))) return;
    HiFaceModelLoadReportV1 report{}; report.struct_size = sizeof(report);
    check(hiface_windows_session_load_model_v1(session_, id, &report), "load built-in model");
    check(hiface_session_prepare_loaded_models_v1(session_, &report), "prepare models");
    if (report.gpu_fell_back) throw std::runtime_error("Unexpected GPU request in CPU client");
    loaded_.at(static_cast<size_t>(id)) = true;
}
void Client::loadAllModels() {
    load(HIFACE_MODEL_FEATURE);
    load(HIFACE_MODEL_LANDMARKS);
    load(HIFACE_MODEL_SILENT_LIVENESS_S);
    load(HIFACE_MODEL_SILENT_LIVENESS_M);
}
HiFaceFlowConfigV1 flowConfig(const FlowOptions& options, const Feature* reference) {
    if (options.kind != FlowKind::Capture && options.kind != FlowKind::Liveness && options.kind != FlowKind::Verification)
        throw std::invalid_argument("Invalid camera flow kind");
    if (options.actions.size() > HIFACE_MAX_FACE_FLOW_ACTIONS || !std::isfinite(options.threshold)
        || options.threshold < 0 || options.threshold > 1)
        throw std::runtime_error("Expected at most four actions and a threshold in [0,1]");
    if (options.kind == FlowKind::Capture && !options.actions.empty())
        throw std::runtime_error("Guided capture does not accept actions");
    if (options.frontal_hold_ms && *options.frontal_hold_ms < 0)
        throw std::runtime_error("Frontal hold must be non-negative");
    if (!(options.rgb_liveness_threshold >= HIFACE_SEARCH_RGB_LIVENESS_MIN
          && options.rgb_liveness_threshold <= HIFACE_SEARCH_RGB_LIVENESS_MAX))
        throw std::invalid_argument("RGB liveness threshold must be between 0.80 and 0.99");
    HiFaceFlowConfigV1 config{};
    config.struct_size = sizeof(config); config.api_version = HIFACE_C_API_VERSION_V1;
    if (options.kind == FlowKind::Capture) {
        config.capture = captureConfig(options.capture);
        if (!std::isfinite(options.capture.maxPoseAngle))
            throw std::invalid_argument("maxPoseAngle must be finite");
        config.has_max_pose_angle = 1;
        config.max_pose_angle = std::clamp(options.capture.maxPoseAngle,
            HIFACE_CAPTURE_POSE_ANGLE_MIN, HIFACE_CAPTURE_POSE_ANGLE_MAX);
    }
    config.mode = options.kind == FlowKind::Capture
        ? (config.capture.output != HIFACE_CAPTURE_ALIGNED_ONLY ? HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE : HIFACE_FLOW_GUIDED_CAPTURE)
        : options.kind == FlowKind::Liveness ? HIFACE_FLOW_ACTION_LIVENESS
        : options.silent_liveness ? HIFACE_FLOW_FACE_AUTHENTICATION : HIFACE_FLOW_FACE_VERIFICATION;
    config.min_face_size_pixels = HIFACE_FLOW_DEFAULT_MIN_FACE_SIZE_PIXELS;
    config.verification_threshold = options.threshold;
    config.rgb_liveness_threshold = options.rgb_liveness_threshold;
    config.frontal_hold_ms = options.frontal_hold_ms.value_or(options.kind == FlowKind::Capture
        ? HIFACE_CAPTURE_FRONTAL_HOLD_MS : HIFACE_FLOW_DEFAULT_FRONTAL_HOLD_MS);
    config.multiple_faces_allowed = options.allow_multiple ? 1 : 0;
    if (options.kind != FlowKind::Capture) {
        config.action_count = static_cast<uint32_t>(options.actions.size());
        for (size_t i = 0; i < options.actions.size(); ++i) {
            const auto action = options.actions[i];
            if (action < HIFACE_ACTION_SHAKE_HEAD || action > HIFACE_ACTION_MOUTH_OPEN) throw std::runtime_error("Invalid action");
            config.actions[i] = action;
        }
        config.action_timeout_ms = HIFACE_FLOW_DEFAULT_ACTION_TIMEOUT_MS;
        config.face_acquisition_timeout_ms = HIFACE_FLOW_DEFAULT_FACE_ACQUISITION_TIMEOUT_MS;
        config.face_lost_timeout_ms = HIFACE_FLOW_DEFAULT_FACE_LOST_TIMEOUT_MS;
        config.multiple_faces_timeout_ms = HIFACE_FLOW_DEFAULT_MULTIPLE_FACES_TIMEOUT_MS;
        config.final_capture_timeout_ms = options.kind == FlowKind::Liveness
            ? HIFACE_LIVENESS_FINAL_CAPTURE_TIMEOUT_MS : HIFACE_FLOW_DEFAULT_FINAL_CAPTURE_TIMEOUT_MS;
    }
    if (options.kind == FlowKind::Verification) {
        if (!reference) throw std::runtime_error("Verification requires a reference feature");
        config.verification_reference = reference->data(); config.verification_reference_count = reference->size();
    }
    return config;
}
void Client::startSearch() {
    if (!search_enabled_ || search_paused_ || flow_active_) return;
    // 直到模型、Core 搜索均启动成功才按搜索模式处理下一帧。
    search_enabled_ = false;
    load(HIFACE_MODEL_FEATURE);
    if (search_.quality & (HIFACE_SEARCH_QUALITY_EYE_OPEN_SCORE | HIFACE_SEARCH_QUALITY_HEAD_POSE))
        load(HIFACE_MODEL_LANDMARKS);
    if (search_.liveness) {
        load(HIFACE_MODEL_SILENT_LIVENESS_S);
        load(HIFACE_MODEL_SILENT_LIVENESS_M);
    }
    HiFaceSearchCameraConfigV1 config{};
    config.struct_size = sizeof(config); config.multi_face = search_.multi_face ? 1 : 0;
    config.max_faces = search_.max_faces; config.need_liveness = search_.liveness ? 1 : 0;
    config.threshold = search_.threshold; config.interval_ms = search_.interval_ms; config.timeout_ms = search_.timeout_ms;
    config.rgb_liveness_threshold = search_.rgb_liveness_threshold;
    config.return_frame_jpeg = search_.return_frame_jpeg;
    config.quality = search_.quality;
    config.group = search_.group.c_str(); config.tag = search_.tag.c_str();
    check(hiface_session_search_start_v1(session_, &config), "start camera search");
    search_enabled_ = true;
}
void Client::configureSearch(const SearchOptions& options) {
    if ((options.multi_face && options.quality) || (options.quality & ~HIFACE_SEARCH_QUALITY_ALL))
        throw std::invalid_argument("Search quality requires valid single-face options");
    if (!std::isfinite(options.threshold) || options.threshold < .75f || options.threshold > .85f
        || !(options.rgb_liveness_threshold >= HIFACE_SEARCH_RGB_LIVENESS_MIN
             && options.rgb_liveness_threshold <= HIFACE_SEARCH_RGB_LIVENESS_MAX)
        || options.max_faces < 1 || options.max_faces > 5
        || (options.multi_face && options.liveness)
        || options.group.size() > HIFACE_SEARCH_MAX_TEXT_BYTES || options.tag.size() > HIFACE_SEARCH_MAX_TEXT_BYTES
        || options.group.find('\0') != std::string::npos || options.tag.find('\0') != std::string::npos)
        throw std::runtime_error("Search: threshold .75-.85, RGB liveness .80-.99, max faces 1-5. M:N disables liveness");
    if (flow_active_) throw std::runtime_error("Cancel the active camera flow before changing search settings");
    auto next = options;
    next.interval_ms = std::clamp<uint32_t>(options.interval_ms, 100, 6000);
    next.timeout_ms = std::clamp<uint32_t>(options.timeout_ms, 1000, 15000);
    if (!search_enabled_ || search_paused_) {
        search_ = std::move(next);
        return;
    }
    check(hiface_session_search_stop_v1(session_), "stop search");
    std::swap(search_, next);
    try {
        startSearch();
    } catch (...) {
        const auto failure = std::current_exception();
        search_ = std::move(next);
        search_enabled_ = true;
        // Preserve the first failure if rollback also fails. startSearch leaves
        // detection usable and allows a later explicit useSearch(true) retry.
        //
        // 恢复旧配置再次失败也保留最初错误；实际搜索关闭，基础检测和显式重试仍可使用。
        try { startSearch(); } catch (...) {}
        std::rethrow_exception(failure);
    }
}
void Client::setLiveness(bool enabled) {
    if (enabled == search_.liveness) return;
    auto options = search_; options.liveness = enabled; configureSearch(options);
}
void Client::pauseSearch(bool paused) {
    if (search_paused_ == paused) return;
    if (paused) {
        check(hiface_session_search_stop_v1(session_), "pause search");
        search_paused_ = true;
        check(hiface_search_release_memory_v1(database_), "release search cache");
        return;
    }
    search_paused_ = false;
    try {
        startSearch();
    } catch (...) {
        search_paused_ = true;
        search_enabled_ = true;
        throw;
    }
}
void Client::useSearch(bool enabled) {
    if (flow_active_) stopFlow();
    check(hiface_session_search_stop_v1(session_), "switch camera mode");
    search_enabled_ = enabled; startSearch();
}
void Client::prepareDetection(uint32_t max_faces, bool detailed) {
    if (max_faces < 1 || max_faces > HIFACE_MAX_FACES) throw std::runtime_error("Detection supports 1-10 faces");
    if (detailed) load(HIFACE_MODEL_LANDMARKS);
}
void Client::configureDetection(uint32_t max_faces, bool detailed) {
    prepareDetection(max_faces, detailed);
    detection_max_ = max_faces; detailed_ = detailed;
}
void Client::startCameraCapture(const FaceCaptureConfig& config) {
    FlowOptions options;
    options.capture = config;
    beginFlow(options);
}
void Client::beginFlow(const FlowOptions& options) {
    if (flow_active_) throw std::runtime_error("A camera flow is already running; cancel it first");
    Feature reference{};
    ClearFeature clear{reference};
    if (options.kind == FlowKind::Verification) reference = decodeFeature(options.reference);
    const auto config = flowConfig(options, options.kind == FlowKind::Verification ? &reference : nullptr);
    if (options.kind == FlowKind::Verification || config.mode == HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE)
        load(HIFACE_MODEL_FEATURE);
    load(HIFACE_MODEL_LANDMARKS);
    if (options.kind == FlowKind::Liveness || (options.kind == FlowKind::Verification && options.silent_liveness)) {
        load(HIFACE_MODEL_SILENT_LIVENESS_S); load(HIFACE_MODEL_SILENT_LIVENESS_M);
    }
    check(hiface_session_search_stop_v1(session_), "stop search for flow");
    const auto status = hiface_session_face_flow_start_with_media_v1(
        session_, &config, nowMilliseconds(), options.recordVideo);
    if (status != HIFACE_STATUS_OK) {
        try { startSearch(); } catch (...) {}
        check(status, "start camera flow");
    }
    flow_capture_ = config.capture;
    flow_mode_ = config.mode; flow_active_ = true;
}
void Client::stopFlow() {
    check(hiface_session_face_flow_stop_v1(session_), "stop camera flow");
    flow_active_ = false;
}
void Client::cancelFlow() {
    if (!flow_active_) return;
    stopFlow(); startSearch();
}
bool Client::cancelIfStale(FrameUpdate& update, const std::function<bool()>& current) {
    if (!current || current()) return false;
    // 取消单次流程并恢复原搜索模式。整帧作废，不能留下身份、评分、事件或媒体。
    cancelFlow();
    update = {};
    update.cancelled = true;
    return true;
}
namespace {
void copyFaces(FrameUpdate& update, const HiFaceFrameResultV1& result) {
    update.faces.reserve(result.count);
    update.details.reserve(result.count);
    for (uint32_t i = 0; i < result.count; ++i) {
        const auto& face = result.faces[i];
        auto& box = update.faces.emplace_back();
        box.x = face.x; box.y = face.y; box.width = face.width; box.height = face.height; box.confidence = face.confidence;
        for (size_t j = 0; j < HIFACE_MAX_LANDMARKS; ++j) {
            box.landmarks[j * 2] = face.landmarks[j].x;
            box.landmarks[j * 2 + 1] = face.landmarks[j].y;
        }
        auto& detail = update.details.emplace_back();
        detail.face = face;
        detail.face.mesh = nullptr;
        if (face.mesh_valid && face.mesh) detail.mesh.assign(face.mesh, face.mesh + face.mesh_count);
    }
}

// 结束帧是可选媒体。授权、会话和存储繁忙状态必须在交付业务结果前返回。
HiFaceStatus frameAccessStatus(HiFaceStatus status) {
    if (status == HIFACE_STATUS_BUSY || status == HIFACE_STATUS_INVALID_STATE ||
            (status >= HIFACE_STATUS_LICENSE_MISSING && status <= HIFACE_STATUS_LICENSE_CLOCK_INVALID))
        return status;
    return HIFACE_STATUS_OK;
}

HiFaceStatus copyFlowFrame(HiFaceSessionHandle session, Image& output) {
    uint32_t width = 0, height = 0;
    auto status = hiface_session_face_flow_copy_frame_v1(session, nullptr, 0, &width, &height);
    if (status != HIFACE_STATUS_RESOURCE_EXHAUSTED || !width || !height || width > 720 || height > 720)
        return frameAccessStatus(status);
    try {
        Image frame{static_cast<int>(width), static_cast<int>(height), std::vector<uint8_t>(size_t(width) * height * 4)};
        status = hiface_session_face_flow_copy_frame_v1(session, frame.rgba.data(), frame.rgba.size(), &width, &height);
        if (status == HIFACE_STATUS_OK) output = std::move(frame);
    } catch (const std::bad_alloc&) {}
    return frameAccessStatus(status);
}
}
// Copy the SDK-owned result before stopping the flow. A page change may still
// cancel publication; required result flags are checked before exposing data.
//
// 停止流程前复制 SDK 结果；旧页面取消后不发布，必要标志缺失时不伪造成功。
void Client::completeFlow(FrameUpdate& update, const std::function<bool()>& current) {
    FlowResult completed; completed.metadata.struct_size = sizeof(completed.metadata);
    Feature feature{};
    ClearFeature clear{feature};
    const bool expects_preview = flow_capture_.output != HIFACE_CAPTURE_FEATURE_ONLY;
    if (expects_preview) completed.preview = {HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE, std::vector<uint8_t>(HIFACE_ALIGNED_PREVIEW_RGBA_BYTES)};
    HiFaceFlowMediaV1 media{};
    auto release = std::unique_ptr<HiFaceFlowMediaV1, decltype(&hiface_flow_media_release_v1)>(&media, hiface_flow_media_release_v1);
    auto status = hiface_session_face_flow_copy_result_with_media_v1(
        session_, &completed.metadata, feature.data(), feature.size(),
        expects_preview ? completed.preview.rgba.data() : nullptr, completed.preview.rgba.size(), &media);
    const auto mode = flow_mode_;
    // JPEG 是五端统一的照片结果；仅旧活体/验证显示路径还需 RGBA，录入不重复保留整帧。
    if (status == HIFACE_STATUS_OK && mode != HIFACE_FLOW_GUIDED_CAPTURE
            && mode != HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE) {
        if (cancelIfStale(update, current)) return;
        status = copyFlowFrame(session_, completed.frame);
    }
    if (status != HIFACE_STATUS_OK) {
        try { stopFlow(); startSearch(); } catch (...) {}
        check(status, "copy flow result");
    }
    stopFlow();
    startSearch();
    update.flow_active = false;
    if (cancelIfStale(update, current)) return;
    if (mode == HIFACE_FLOW_GUIDED_CAPTURE || mode == HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE) {
        if (completed.metadata.outcome != HIFACE_FLOW_OUTCOME_PASSED)
            check(HIFACE_STATUS_INTERNAL_ERROR, "unexpected capture outcome");
        checkCaptureQuality(completed.metadata.capture, flow_capture_.quality);
    }
    if (media.jpeg_size) {
        completed.frameJpeg.assign(media.jpeg, media.jpeg + media.jpeg_size);
        completed.frameWidth = media.width;
        completed.frameHeight = media.height;
    }
    if (media.video_size) completed.videoMP4.assign(media.video_mp4, media.video_mp4 + media.video_size);
    const auto flags = completed.metadata.flags;
    if (!(flags & HIFACE_FLOW_RESULT_HAS_PREVIEW)) completed.preview = {};
    if (flags & HIFACE_FLOW_RESULT_HAS_FEATURE) {
        if (completed.metadata.feature_count != feature.size()) throw std::runtime_error("Incomplete flow feature");
        completed.feature = encodeFeature(feature);
    }
    const bool compared = completed.metadata.outcome == HIFACE_FLOW_OUTCOME_PASSED || completed.metadata.outcome == HIFACE_FLOW_OUTCOME_NOT_MATCHED;
    if (((mode == HIFACE_FLOW_GUIDED_CAPTURE || mode == HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE)
            && (bool(flags & HIFACE_FLOW_RESULT_HAS_PREVIEW) != expects_preview
                || bool(flags & HIFACE_FLOW_RESULT_HAS_FEATURE) != (mode == HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE)))
        || ((mode == HIFACE_FLOW_FACE_VERIFICATION || mode == HIFACE_FLOW_FACE_AUTHENTICATION) && compared && !(flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY))
        || ((mode == HIFACE_FLOW_ACTION_LIVENESS || mode == HIFACE_FLOW_FACE_AUTHENTICATION) && compared && !(flags & HIFACE_FLOW_RESULT_HAS_LIVENESS)))
        throw std::runtime_error("Core flow result is missing required data");
    update.matched = completed.metadata.outcome == HIFACE_FLOW_OUTCOME_PASSED;
    update.result = std::move(completed);
}
FrameUpdate Client::process(const CameraFrame& input, const std::function<bool()>& current) {
    FrameUpdate update;
    if (cancelIfStale(update, current)) return update;
    processCurrentFrame(input.view(), update, current);
    // 即使跳帧或复制最后一份媒体时离页，也只交付取消状态。
    if (!update.cancelled) cancelIfStale(update, current);
    return update;
}
void Client::processCurrentFrame(const HiFaceYuv420FrameV1& frame, FrameUpdate& update,
                                 const std::function<bool()>& current) {
    update.flow_active = flow_active_;
    update.paused = search_paused_;
    if (flow_active_ || !search_enabled_ || search_paused_) {
        // Detection and guided/action flows share the Core camera pipeline.
        //
        // 检测与采集/动作流程复用 Core 相机管线；返回前拷贝借用的 mesh 数据。
        std::array<HiFaceFaceV1, HIFACE_MAX_FACES> faces{};
        auto result = frameResult(faces.data(), detection_max_);
        HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, detection_max_, detailed_ ? 1u : 0u};
        HiFaceFlowEventV1 event{}; event.struct_size = sizeof(event);
        const auto status = hiface_session_process_camera_yuv420_v1(session_, &frame, &request, nowMilliseconds(), &result, &event);
        if (status == HIFACE_STATUS_FRAME_SKIPPED) { update.skipped = true; return; }
        check(status, "process camera frame");
        if (event.kind == HIFACE_FLOW_EVENT_ERROR) { cancelFlow(); check(event.flow_status, "camera flow"); }
        if (cancelIfStale(update, current)) return;
        copyFaces(update, result);
        update.event = event;
        if (event.kind == HIFACE_FLOW_EVENT_RESULT_AVAILABLE) {
            completeFlow(update, current);
        }
        return;
    }
    // Search has three stages: prepare frames, resolve against the gallery, then
    // complete liveness/interval state. The batch owns all borrowed C result pointers.
    //
    // 搜索依次准备帧、查询人脸库、完成本轮；结果指针只在 batch 存活期间有效。
    HiFaceSearchBatchHandle raw = nullptr;
    const auto status = hiface_session_search_prepare_yuv420_v1(session_, database_, &frame, nowMilliseconds(), &raw);
    if (status == HIFACE_STATUS_FRAME_SKIPPED) { update.skipped = true; return; }
    check(status, "prepare camera search");
    std::unique_ptr<HiFaceSearchBatchOpaque, decltype(&hiface_search_batch_destroy_v1)> batch(raw, hiface_search_batch_destroy_v1);
    if (cancelIfStale(update, current)) return;
    check(hiface_search_batch_resolve_v1(raw, database_), "resolve camera search");
    if (cancelIfStale(update, current)) return;
    check(hiface_session_search_complete_v1(session_, raw), "complete camera search");
    if (cancelIfStale(update, current)) return;
    HiFaceSearchCameraResultV1 result{}; result.struct_size = sizeof(result);
    check(hiface_search_batch_read_v1(raw, &result), "read camera search");
    if (cancelIfStale(update, current)) return;
    update.frame_id = result.frame_id;
    update.detected_count = result.detected_count;
    if (search_.return_frame_jpeg && result.end_reason != HIFACE_SEARCH_END_NONE) {
        const auto image = hiface_session_search_copy_jpeg_v1(session_, raw, receiveSearchImage, &update);
        check(frameAccessStatus(image), "check search frame access");
        if (cancelIfStale(update, current)) return;
    }
    if (result.face_count) update.faces.assign(result.faces, result.faces + result.face_count);
    update.end_reason = result.end_reason; update.has_liveness = result.has_liveness_score != 0; update.liveness_score = result.liveness_score;
    update.matched = result.end_reason == HIFACE_SEARCH_END_MATCH_FOUND;
    update.searching = true; update.search_progress = result.progress;
}
std::vector<HiFaceFaceV1> Client::detect(const Image& image) {
    validateImage(image);
    std::vector<HiFaceFaceV1> faces(HIFACE_MAX_FACES);
    auto result = frameResult(faces.data(), static_cast<uint32_t>(faces.size()));
    HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, HIFACE_MAX_FACES, 0};
    check(hiface_session_process_rgba_v1(session_, image.rgba.data(), image.rgba.size(),
        image.width, image.height, &request, &result), "detect image");
    faces.resize(result.count);
    return faces;
}
FrameUpdate Client::detectDetailed(const Image& image, uint32_t max_faces, bool detailed) {
    validateImage(image);
    prepareDetection(max_faces, detailed);
    std::array<HiFaceFaceV1, HIFACE_MAX_FACES> faces{};
    auto result = frameResult(faces.data(), max_faces);
    HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, max_faces, detailed ? 1u : 0u};
    check(hiface_session_process_rgba_v1(session_, image.rgba.data(), image.rgba.size(), image.width, image.height, &request, &result), "detect image");
    FrameUpdate update;
    copyFaces(update, result);
    return update;
}
CaptureResult Client::capture(const Image& image, bool include_feature) {
    // 通用图片比对沿用原行为，仅录入默认启用质量门槛。
    return captureImage(image, {include_feature ? FaceCaptureOutput::BOTH : FaceCaptureOutput::ALIGNED_ONLY, 0});
}
CaptureResult Client::captureImage(const Image& image, const FaceCaptureConfig& config) {
    validateImage(image);
    const auto options = captureConfig(config);
    HiFaceCaptureResultV1 target{};
    if (options.quality & (HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE | HIFACE_CAPTURE_QUALITY_HEAD_POSE))
        load(HIFACE_MODEL_LANDMARKS);
    CaptureResult result;
    if (config.output != FaceCaptureOutput::ALIGNED_ONLY) {
        load(HIFACE_MODEL_FEATURE);
        result.feature.emplace();
    }
    if (config.output != FaceCaptureOutput::FEATURE_ONLY)
        result.preview = {HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE,
                          std::vector<uint8_t>(HIFACE_ALIGNED_PREVIEW_RGBA_BYTES)};
    check(hiface_session_capture_image_v1(session_, image.rgba.data(), image.rgba.size(), image.width,
        image.height, &options, &target, result.feature ? result.feature->data() : nullptr,
        result.feature ? result.feature->size() : 0, result.preview.rgba.empty() ? nullptr : result.preview.rgba.data(),
        result.preview.rgba.size()), "capture image");
    checkCaptureQuality(target, options.quality);
    result.x = target.x;
    result.y = target.y;
    result.width = target.width;
    result.height = target.height;
    if (options.quality) result.quality = target.quality;
    if (result.feature) result.text = encodeFeature(*result.feature);
    return result;
}
Feature Client::extractFeature(const Image& image) {
    validateImage(image);
    load(HIFACE_MODEL_FEATURE);
    Feature feature{};
    check(hiface_session_capture_rgba_v1(session_, image.rgba.data(), image.rgba.size(), image.width,
        image.height, feature.data(), feature.size(), nullptr, 0), "capture image");
    return feature;
}
std::vector<ImageFaceCapture> Client::captureFaces(const Image& image, uint32_t maximum, bool previews, bool include_feature) {
    validateImage(image);
    if (maximum < 1 || maximum > HIFACE_MAX_FACES)
        throw std::invalid_argument("Image capture supports 1-10 faces");
    if (!previews && !include_feature) throw std::invalid_argument("Request a preview or a feature");
    if (include_feature) load(HIFACE_MODEL_FEATURE);
    std::vector<HiFaceFaceV1> faces(maximum);
    std::vector<HiFaceStatus> statuses(maximum);
    std::vector<float> features(include_feature ? maximum * HIFACE_FACE_FEATURE_DIMENSION : 0);
    // Feature buffers are temporary; the returned successful captures own copies.
    //
    // 特征缓冲仅临时使用；成功返回的采集结果持有独立副本。
    struct Clear {
        std::vector<float>& values;
        ~Clear() {
            volatile float* data = values.data();
            for (size_t i = 0; i < values.size(); ++i) data[i] = 0;
        }
    } clear{features};
    std::vector<uint8_t> pixels(previews ? maximum * size_t{HIFACE_ALIGNED_PREVIEW_RGBA_BYTES} : 0);
    uint32_t count = 0;
    check(hiface_session_capture_faces_rgba_v1(session_, image.rgba.data(), image.rgba.size(), image.width, image.height,
        faces.data(), statuses.data(), include_feature ? features.data() : nullptr, maximum, &count,
        previews ? pixels.data() : nullptr, pixels.size()), "capture image faces");
    if (count > maximum) throw std::runtime_error("Invalid image capture count");
    std::vector<ImageFaceCapture> result;
    result.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        ImageFaceCapture face; face.face = faces[i]; face.face.mesh = nullptr; face.status = statuses[i];
        if (face.status == HIFACE_STATUS_OK) {
            CaptureResult captured;
            if (include_feature) {
                auto& output = captured.feature.emplace();
                std::copy_n(features.data() + i * HIFACE_FACE_FEATURE_DIMENSION, output.size(), output.begin());
                captured.text = encodeFeature(output);
            }
            if (previews) {
                const auto first = pixels.begin() + i * HIFACE_ALIGNED_PREVIEW_RGBA_BYTES;
                captured.preview = {HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE,
                    std::vector<uint8_t>(first, first + HIFACE_ALIGNED_PREVIEW_RGBA_BYTES)};
            }
            face.capture = std::move(captured);
        }
        result.push_back(std::move(face));
    }
    return result;
}
void Client::saveFeature(const std::string& id, const Feature& feature) {
    if (id.empty() || id.size() > HIFACE_SEARCH_MAX_TEXT_BYTES || id.find('\0') != std::string::npos)
        throw std::invalid_argument("Invalid face ID");
    const auto text = encodeFeature(feature);
    HiFaceSearchFeatureEntryV1 entry{sizeof(entry), id.c_str(), "", "", text.c_str(),
        HIFACE_FEATURE_TEXT_LENGTH, 0, HIFACE_FEATURE_SPACE_ID};
    const HiFaceSearchFeatureEntryV1* entries[] = {&entry};
    check(hiface_search_upsert_v1(database_, entries, 1), "save person");
}
std::vector<std::pair<std::string, float>> Client::query(const Feature& feature) {
    HiFaceSearchResultsHandle raw = nullptr;
    check(hiface_search_query_v1(database_, feature.data(), feature.size(), search_.group.c_str(), search_.tag.c_str(),
        5, search_.threshold, &raw), "search gallery");
    std::unique_ptr<HiFaceSearchResultsOpaque, decltype(&hiface_search_results_destroy_v1)>
        results(raw, hiface_search_results_destroy_v1);
    std::vector<std::pair<std::string, float>> matches;
    for (uint32_t i = 0; ; ++i) {
        HiFaceSearchEntryV1 entry{}; entry.struct_size = sizeof(entry);
        float score = 0;
        const auto status = hiface_search_results_get_v1(raw, i, &entry, &score);
        if (status == HIFACE_STATUS_NOT_FOUND) break;
        check(status, "read match");
        matches.emplace_back(entry.face_id, score);
    }
    return matches;
}
uint64_t Client::count() const {
    uint64_t count = 0;
    check(hiface_search_count_v1(database_, nullptr, nullptr, &count), "count gallery");
    return count;
}
}
