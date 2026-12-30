#include "workflow.h"
#include "rgbir/page.h"
#include "rgbir/search_session.h"
#include "image_decode.h"
#include "face_photo_store.h"
#include "face_flow_video.h"
#include "hiface/hiface_result_envelope.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <unistd.h>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>
namespace hiface_linux_demo {
int64_t monotonicMilliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
namespace {
// Core owns the full frame until stop(). Copy it once for the optional result preview.
std::shared_ptr<const Image> copyFlowFrame(HiFaceSessionHandle session) {
    uint32_t width = 0, height = 0;
    const auto probe = hiface_session_face_flow_copy_frame_v1(session, nullptr, 0, &width, &height);
    checkFrameAccess(probe);
    if (probe != HIFACE_STATUS_RESOURCE_EXHAUSTED ||
        width == 0 || height == 0 || width > 720 || height > 720) return {};
    std::shared_ptr<Image> frame;
    try {
        frame = std::make_shared<Image>(Image{static_cast<int>(width), static_cast<int>(height),
            std::vector<uint8_t>(size_t(width) * height * 4)});
    } catch (const std::bad_alloc&) { return {}; }
    const auto status = hiface_session_face_flow_copy_frame_v1(session, frame->rgba.data(), frame->rgba.size(), &width, &height);
    checkFrameAccess(status);
    return status == HIFACE_STATUS_OK ? frame : nullptr;
}
std::string score(float value) { std::ostringstream out; out << std::fixed << std::setprecision(3) << value; return out.str(); }
const char* actionInstruction(HiFaceFlowActionV1 action) {
    switch (action) {
        case HIFACE_ACTION_BLINK: return "Blink";
        case HIFACE_ACTION_NOD_HEAD: return "Nod";
        case HIFACE_ACTION_SHAKE_HEAD: return "Shake head";
        case HIFACE_ACTION_MOUTH_OPEN: return "Open mouth";
        default: return "Follow the prompt";
    }
}
std::string stage(HiFaceFlowStageV1 value) {
    switch (value) {
        case HIFACE_STAGE_MULTIPLE_FACES: return "One person at a time";
        case HIFACE_STAGE_FACE_TOO_LARGE: return "Move back a little";
        case HIFACE_STAGE_FACE_TOO_BLURRY: return "Face is blurry. Hold still.";
        case HIFACE_STAGE_FACE_TOO_SMALL: return "Move closer";
        case HIFACE_STAGE_FACE_NOT_FRONTAL: return "Face the camera";
        case HIFACE_STAGE_HOLD_STILL:
        case HIFACE_STAGE_FACE_UNSTABLE: return "Hold still";
        case HIFACE_STAGE_FACE_FORWARD: return "Look straight ahead";
        default: return "Place your face inside the circle";
    }
}
std::string outcome(HiFaceFlowOutcomeV1 value) {
    switch (value) {
        case HIFACE_FLOW_OUTCOME_PASSED: return "Passed";
        case HIFACE_FLOW_OUTCOME_NOT_MATCHED: return "Not matched";
        case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED: return "Rejected: spoof detected";
        case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT: return "No face: acquisition timeout";
        case HIFACE_FLOW_OUTCOME_FACE_LOST: return "Face lost";
        case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES: return "Rejected: multiple faces";
        case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT: return "Action timeout";
        case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT: return "Final capture timeout";
        default: return "Unknown flow outcome";
    }
}
std::string detectionLabel(const HiFaceFaceV1& face) {
    if (!std::isfinite(face.confidence) || face.confidence < 0 || face.confidence > 1) return {};
    auto label = std::to_string(std::lround(face.confidence * 100)) + "%";
    if (face.pose_valid && std::isfinite(face.pitch) && std::isfinite(face.yaw) && std::isfinite(face.roll)) {
        label += ", P: " + std::to_string(std::lround(face.pitch)) + ", Y: " + std::to_string(std::lround(face.yaw))
            + ", R: " + std::to_string(std::lround(face.roll));
    }
    return label;
}
} // namespace
std::vector<Box> detectionBoxes(const HiFaceFaceV1* faces, uint32_t count, bool contours, bool show_labels) {
    // Same lips, eyes, face outline and nose connections as Android; no eyebrows.
    static const std::vector<std::vector<uint16_t>> groups = {
        {61, 146, 146, 91, 91, 181, 181, 84, 84, 17, 17, 314, 314, 405, 405, 321, 321, 375, 375, 291, 61, 185, 185, 40, 40, 39, 39, 37, 37, 0, 0, 267, 267, 269, 269, 270, 270, 409, 409, 291, 78, 95, 95, 88, 88, 178, 178, 87, 87, 14, 14, 317, 317, 402, 402, 318, 318, 324, 324, 308, 78, 191, 191, 80, 80, 81, 81, 82, 82, 13, 13, 312, 312, 311, 311, 310, 310, 415, 415, 308},
        {263, 249, 249, 390, 390, 373, 373, 374, 374, 380, 380, 381, 381, 382, 382, 362, 263, 466, 466, 388, 388, 387, 387, 386, 386, 385, 385, 384, 384, 398, 398, 362},
        {33, 7, 7, 163, 163, 144, 144, 145, 145, 153, 153, 154, 154, 155, 155, 133, 33, 246, 246, 161, 161, 160, 160, 159, 159, 158, 158, 157, 157, 173, 173, 133},
        {10, 338, 338, 297, 297, 332, 332, 284, 284, 251, 251, 389, 389, 356, 356, 454, 454, 323, 323, 361, 361, 288, 288, 397, 397, 365, 365, 379, 379, 378, 378, 400, 400, 377, 377, 152, 152, 148, 148, 176, 176, 149, 149, 150, 150, 136, 136, 172, 172, 58, 58, 132, 132, 93, 93, 234, 234, 127, 127, 162, 162, 21, 21, 54, 54, 103, 103, 67, 67, 109, 109, 10},
        {168, 6, 6, 197, 197, 195, 195, 5, 5, 4, 4, 1, 1, 19, 19, 94, 94, 2, 98, 97, 97, 2, 2, 326, 326, 327}
    };
    auto finite = [](const HiFacePointV1& point) { return std::isfinite(point.x) && std::isfinite(point.y); };
    std::vector<Box> boxes; boxes.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& face = faces[i];
        Box box{face.x, face.y, face.width, face.height, {}, false, {}};
        if (show_labels) box.label = detectionLabel(face);
        box.frontal = face.pose_valid && std::abs(face.pitch) < 20 && std::abs(face.yaw) < 20 && std::abs(face.roll) < 20;
        box.points.reserve(5);
        for (const auto& point : face.landmarks) if (finite(point)) box.points.push_back(point);
        if (contours && face.mesh_valid && face.mesh) {
            box.contours.reserve(121);
            for (size_t group = 0; group < groups.size(); ++group) {
                const auto& indices = groups[group];
                const bool eye = group == 1 || group == 2;
                float min_x = INFINITY, min_y = INFINITY, max_x = -INFINITY, max_y = -INFINITY;
                if (eye) for (const auto index : indices) if (index < face.mesh_count) {
                    const HiFacePointV1 point{face.mesh[index].x, face.mesh[index].y};
                    if (!finite(point)) continue;
                    min_x = std::min(min_x, point.x); min_y = std::min(min_y, point.y);
                    max_x = std::max(max_x, point.x); max_y = std::max(max_y, point.y);
                }
                const float cx = (min_x + max_x) * .5f, cy = (min_y + max_y) * .5f;
                for (size_t index = 0; index + 1 < indices.size(); index += 2) {
                    const auto first = indices[index], second = indices[index + 1];
                    if (first >= face.mesh_count || second >= face.mesh_count) continue;
                    HiFacePointV1 start{face.mesh[first].x, face.mesh[first].y}, end{face.mesh[second].x, face.mesh[second].y};
                    if (!finite(start) || !finite(end)) continue;
                    if (eye) {
                        if (!std::isfinite(cx) || !std::isfinite(cy)) continue;
                        start = {cx + (start.x-cx)*1.4f, cy + (start.y-cy)*1.4f};
                        end = {cx + (end.x-cx)*1.4f, cy + (end.y-cy)*1.4f};
                    }
                    box.contours.push_back({start,end});
                }
            }
        }
        boxes.push_back(std::move(box));
    }
    return boxes;
}
namespace {
// These 200 fixed URLs match the mobile Demo manifest. Never accept a user-provided URL or path here.
constexpr uint32_t demoImageCount = 200;
const char* curlPath() {
    for (const auto* path : {"/usr/bin/curl", "/bin/curl", "/usr/local/bin/curl"})
        if (access(path, X_OK) == 0) return path;
    throw DemoError("Install curl to download demo images.");
}
Image downloadDemoImage(uint32_t index) {
    require(index < demoImageCount, "Invalid demo image index");
    const auto command = std::string(curlPath()) +
        " -q --fail --silent --connect-timeout 4 --max-time 8 --max-filesize 20971520 "
        "https://pub-ade53c292a5248dba06184931f9b1cd4.r2.dev/" + std::to_string(index) + ".png";
    std::unique_ptr<FILE, decltype(&pclose)> stream(popen(command.c_str(), "r"), pclose);
    require(stream != nullptr, "Cannot start image download");
    std::vector<uint8_t> bytes;
    std::array<uint8_t, 16384> chunk{};
    while (const auto size = fread(chunk.data(), 1, chunk.size(), stream.get())) {
        require(bytes.size() + size <= 20 * 1024 * 1024, "Image exceeds 20 MiB");
        bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + size);
    }
    require(!ferror(stream.get()) && pclose(stream.release()) == 0 && !bytes.empty(), "Image download failed");
    return decodePhotoBytes(bytes.data(), bytes.size(), PhotoMode::Capture);
}
}
FaceWorkflow::FaceWorkflow(const std::string&, const std::string& database)
    : database_(database.c_str()), data_directory_(std::filesystem::path(database).has_parent_path()
        ? std::filesystem::path(database).parent_path() : std::filesystem::path(".")) {
    loadModels(session_, 0);
    captured_database_ = std::make_unique<Database>((data_directory_ / "captured-faces.db").c_str());
    loadCapturedFaces();
    recount();
    try { settings_ = loadSettings((data_directory_ / "settings.conf").string()); }
    catch (const DemoError& error) { status = "Settings ignored: " + error.message; }
    const auto file = data_directory_ / "reference.hf1";
    if (std::filesystem::exists(file)) {
        try {
            std::ifstream input(file); std::string space, id, text, source;
            std::getline(input, space); std::getline(input, id); std::getline(input, text);
            require(space == HIFACE_FEATURE_SPACE_ID && !id.empty() && id.size() <= HIFACE_SEARCH_MAX_TEXT_BYTES, "Reference feature space or ID mismatch");
            check(hiface_feature_decode_text_v1(text.c_str(), text.size(), reference_.data(), reference_.size()), "read saved reference");
            std::getline(input, source); reference_from_captured_ = source == "captured";
            // Restoring a selection must not enroll it into another database.
            //
            // 恢复基准选择不应隐式录入另一张人脸库；录入仅由明确的保存操作执行。
            reference_id = id; has_reference_ = true;
        } catch (const DemoError& error) { status = "Reference ignored: " + error.message; }
    }
}
FaceWorkflow::~FaceWorkflow() {
    hiface_session_search_stop_v1(session_.handle);
    hiface_session_face_flow_stop_v1(session_.handle);
}
void FaceWorkflow::recount() { check(hiface_search_count_v1(database_.handle, nullptr, nullptr, &gallery_count), "count gallery"); }
void FaceWorkflow::stop() {
    recording_ = false;
    search_overlay = {};
    search_frame_image.reset();
    recognition_result.reset();
    result_frame.reset();
    result_frame_jpeg.clear();
    result_frame_width = result_frame_height = 0;
    check(hiface_session_search_stop_v1(session_.handle), "stop search");
    check(hiface_session_face_flow_stop_v1(session_.handle), "stop flow");
    mode_ = 'D'; boxes.clear();
    if (enrollment_.pending()) aligned_preview.reset();
    enrollment_.clear();
    pending_capture_kind_ = 0; result_pending_ = false;
}
void FaceWorkflow::clearPageResults() {
    stop(); image_first.reset(); image_second.reset(); aligned_preview.reset(); image_matches.clear(); clearPhotoSearch(); inference_ms = 0;
    comparison_first_ready = comparison_second_ready = false;
    comparison_first_path.clear(); comparison_second_path.clear(); comparison_first_error.clear(); comparison_second_error.clear(); comparison_similarity.reset();
}
// Publish a new draft for confirmation after either camera or album capture.
void FaceWorkflow::stageEnrollment(const Feature& feature, char kind) {
    enrollment_.stage(feature);
    pending_capture_kind_ = kind;
    ++enrollment_generation_;
}
void FaceWorkflow::confirmEnrollment(const std::string& id, const std::string& group, const std::string& tag) {
    const bool capture = pending_capture_kind_ == 'C';
    auto& target = capture ? *captured_database_ : database_;
    // Only the 1:1 list keeps the original enrollment time when a portrait is replaced.
    int64_t enrolled = 0;
    if (capture) {
        for (const auto& row : captured_faces) if (row.id == id) { enrolled = row.updated; break; }
    }
    enrollment_.save(target, id, capture ? "" : group, capture ? "" : tag, enrolled);
    // Store the aligned crop separately. A missing crop is displayed as a placeholder.
    FacePhotoStore(data_directory_, capture ? FacePhotoStore::Library::Reference : FacePhotoStore::Library::Search).save(id, aligned_preview.get());
    saved_capture_kind = pending_capture_kind_; ++saved_capture_generation;
    pending_capture_kind_ = 0;
    if (capture) { loadCapturedFaces(); status = "Face ID and feature saved: " + id; }
    else { recount(); status = "Enrollment confirmed: " + id; }
}
void FaceWorkflow::loadCapturedFaces() {
    captured_faces.clear();
    for (uint32_t offset = 0;; offset += 100) {
        auto rows = listGallery(*captured_database_, "", "", offset, 100, hiface_search_list_recent_v1);
        for (auto& row : rows) row.photo = FacePhotoStore(data_directory_, FacePhotoStore::Library::Reference).load(row.id);
        captured_faces.insert(captured_faces.end(), rows.begin(), rows.end());
        if (rows.size() < 100) break;
    }
}
void FaceWorkflow::selectCapturedReference(const std::string& id) {
    const auto row = getEntry(*captured_database_, id); Feature feature{};
    check(hiface_feature_decode_text_v1(row.feature.c_str(), row.feature.size(), feature.data(), feature.size()), "decode captured reference");
    atomicWrite((data_directory_ / "reference.hf1").string(), std::string(HIFACE_FEATURE_SPACE_ID) + '\n' + row.id + '\n' + row.feature + "\ncaptured\n");
    reference_ = feature; reference_id = row.id; has_reference_ = true; reference_from_captured_ = true; aligned_preview.reset();
    status = "Reference selected";
}
void FaceWorkflow::deleteCapturedReference(const std::string& id) {
    uint64_t deleted = 0;
    check(hiface_search_delete_v1(captured_database_->handle, id.c_str(), &deleted), "delete captured reference");
    FacePhotoStore(data_directory_, FacePhotoStore::Library::Reference).remove(id);
    if (id == reference_id && reference_from_captured_) clearReference();
    loadCapturedFaces();
    status = deleted ? "Deleted " + id : "Face ID not found";
}
void FaceWorkflow::pauseSearch() {
    require(mode_ == 'S' || mode_ == 'P', "Start search before pausing");
    if (mode_ == 'P') { action('S'); return; }
    enterPausedSearch();
}
void FaceWorkflow::enterPausedSearch() {
    // Restore the user's pause without briefly starting recognition or warming its cache.
    //
    // 恢复用户暂停状态，不先启动识别或预热搜索缓存。
    stop(); check(hiface_search_release_memory_v1(database_.handle), "release search cache");
    mode_ = 'P'; status = "Search paused";
}
void FaceWorkflow::applyFaceFlowOptions(const DemoSettings& settings) {
    // The recognition launcher supplies per-run choices without writing settings.conf.
    settings_ = parseSettings(settingsFields(settings));
}
void FaceWorkflow::applySettings(const DemoSettings& settings) {
    const auto validated = parseSettings(settingsFields(settings));
    saveSettings((data_directory_ / "settings.conf").string(), validated);
    stop(); settings_ = validated; status = "Settings saved. Start the required mode.";
}
void FaceWorkflow::toggleMirror() {
    auto next = settings_; next.mirror = !next.mirror;
    saveSettings((data_directory_ / "settings.conf").string(), next); settings_ = next;
}
void FaceWorkflow::saveReference(const Feature& feature, const std::string& id) {
    require(!id.empty() && id.find_first_of("\r\n") == std::string::npos, "Invalid reference ID");
    const auto text = encodeFeature(feature);
    // Use the same persisted HF1 for the current and future process, avoiding a
    // full-precision current reference that differs after a restart.
    //
    // 当前进程与后续进程使用同一份持久化 HF1，避免当前全精度基准与重启后基准不一致。
    Feature persisted{};
    check(hiface_feature_decode_text_v1(text.data(), HIFACE_FEATURE_TEXT_LENGTH, persisted.data(), persisted.size()), "decode saved reference");
    atomicWrite((data_directory_ / "reference.hf1").string(), std::string(HIFACE_FEATURE_SPACE_ID) + '\n' + id + '\n' + text.data() + '\n');
    reference_ = persisted; reference_id = id; has_reference_ = true; reference_from_captured_ = false;
}
void FaceWorkflow::selectReference(const std::string& id) {
    require(id.find_first_of("\r\n") == std::string::npos, "Reference ID must be a single line");
    const auto row = getEntry(database_, id);
    Feature feature{};
    check(hiface_feature_decode_text_v1(row.feature.c_str(), row.feature.size(), feature.data(), feature.size()), "decode reference");
    // Preserve the original Q7 text verbatim; do not quantize an existing HF1 again.
    //
    // 原样保留 Q7 文本，不对已有 HF1 再次量化。
    atomicWrite((data_directory_ / "reference.hf1").string(), std::string(HIFACE_FEATURE_SPACE_ID) + '\n' + row.id + '\n' + row.feature + '\n');
    reference_ = feature; reference_id = row.id; has_reference_ = true; reference_from_captured_ = false; aligned_preview.reset();
    status = "Reference selected";
}
void FaceWorkflow::clearReference() {
    stop(); std::filesystem::remove(data_directory_ / "reference.hf1");
    std::fill(reference_.begin(), reference_.end(), 0); reference_id.clear(); has_reference_ = reference_from_captured_ = false;
    aligned_preview.reset(); status = "Verification reference cleared";
}
void FaceWorkflow::startFlow(char mode, bool record_video) {
    const bool verification = mode == 'V', liveness = mode == 'L';
    const bool guided_capture = mode == 'C' || mode == 'E';
    if (verification) require(has_reference_, "Capture, load a photo, or select a gallery reference first");
    stop();
    // Standalone liveness needs the passive model even with an empty action list.
    const bool passive_liveness = liveness || (verification && settings_.verification_liveness);
    loadModels(session_, HIFACE_LINUX_LOAD_LANDMARKS | (liveness ? 0u : HIFACE_LINUX_LOAD_FEATURE)
            | (passive_liveness ? HIFACE_LINUX_LOAD_RGB_LIVENESS : 0u));
    detailed_detection_ready_ = true;

    HiFaceFlowConfigV1 config{};
    config.struct_size = sizeof(config);
    config.api_version = HIFACE_C_API_VERSION_V1;
    // Both registration flows request the face feature along with the aligned image.
    //
    // 此模式同时返回对齐图和浮点特征，可用 hiface_feature_encode_text_v1 生成人脸特征编码。
    // 仅取图时使用 HIFACE_FLOW_GUIDED_CAPTURE。
    config.mode = HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE;
    if (guided_capture) config.capture = HIFACE_CAPTURE_ENROLLMENT_INIT;
    if (verification) config.mode = passive_liveness ? HIFACE_FLOW_FACE_AUTHENTICATION : HIFACE_FLOW_FACE_VERIFICATION;
    else if (liveness) config.mode = HIFACE_FLOW_ACTION_LIVENESS;
    config.frontal_hold_ms = guided_capture ? HIFACE_CAPTURE_FRONTAL_HOLD_MS : HIFACE_LIVENESS_FRONTAL_HOLD_MS;
    config.min_face_size_pixels = HIFACE_FLOW_DEFAULT_MIN_FACE_SIZE_PIXELS;
    // The 1:1 identity score must reach 0.80. RGB liveness has its own threshold below.
    config.verification_threshold = HIFACE_DEFAULT_VERIFICATION_THRESHOLD;
    config.multiple_faces_allowed = false;
    if (verification || liveness) {
        // The flow mode enables passive RGB liveness for standalone checks and optionally for 1:1.
        // The C API accepts 0.80–0.99 inclusive or 0 for the default 0.88. Search has its own setting.
        //
        // 独立活体始终检查 RGB 静默活体，1:1 由上面的 mode 决定是否检查。
        // C 接口允许 0.80–0.99，含边界，传 0 使用默认值 0.88。搜索页的阈值单独设置。
        config.rgb_liveness_threshold = HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD;
        const auto& actions = verification ? settings_.verification_actions : settings_.actions;
        config.action_count = actions.size();
        std::copy(actions.begin(), actions.end(), config.actions);
        config.action_timeout_ms = HIFACE_FLOW_DEFAULT_ACTION_TIMEOUT_MS;
        config.face_acquisition_timeout_ms = HIFACE_FLOW_DEFAULT_FACE_ACQUISITION_TIMEOUT_MS;
        config.face_lost_timeout_ms = HIFACE_FLOW_DEFAULT_FACE_LOST_TIMEOUT_MS;
        config.multiple_faces_timeout_ms = HIFACE_FLOW_DEFAULT_MULTIPLE_FACES_TIMEOUT_MS;
        config.final_capture_timeout_ms = liveness
                ? HIFACE_LIVENESS_FINAL_CAPTURE_TIMEOUT_MS : HIFACE_FLOW_DEFAULT_FINAL_CAPTURE_TIMEOUT_MS;
    }
    if (verification) {
        config.verification_reference = reference_.data();
        config.verification_reference_count = reference_.size();
    }
    const bool record = record_video && (verification || liveness);
    // Delete recordings promptly after use. After each successful save, the Demo removes its own
    // recordings older than 31 days. The host manages any copies it saves elsewhere.
    check(hiface_session_face_flow_start_with_media_v1(session_.handle, &config, monotonicMilliseconds(),
        record ? 1u : 0u), "start flow");
    recording_ = record;
    mode_ = mode;
    status = "Look at the camera and hold still";
}
void FaceWorkflow::action(char key, bool record_video) {
    if (key == 'X' || key == 'D') {
        cancelImport();
        stop();
        status = "Detection running";
        return;
    }
    require(!importing_, "Stop the import before starting another operation");
    if (key == 'C' || key == 'E' || key == 'L' || key == 'V') { startFlow(key, record_video); return; }
    if (key != 'S') return;

    stop();
    const bool passive_liveness = settings_.search_liveness && !settings_.search_multi;
    loadModels(session_, HIFACE_LINUX_LOAD_FEATURE | (passive_liveness ? HIFACE_LINUX_LOAD_RGB_LIVENESS : 0u));
    // Warm the same group/tag scope the continuous search will use.
    check(hiface_search_warm_up_v1(database_.handle, settings_.group.c_str(), settings_.tag.c_str()), "warm search scope");
    HiFaceSearchCameraConfigV1 config{};
    config.struct_size = sizeof(config);
    config.max_faces = settings_.search_faces;
    config.multi_face = settings_.search_multi;
    config.need_liveness = passive_liveness;
    // Camera search requires the identity score to meet the configured threshold (0.80 by default).
    config.threshold = settings_.search_threshold;
    config.rgb_liveness_threshold = settings_.rgb_liveness_threshold;
    config.return_frame_jpeg = settings_.return_frame_jpeg;
    config.timeout_ms = settings_.search_timeout;
    config.interval_ms = settings_.search_interval;
    config.group = settings_.group.c_str();
    config.tag = settings_.tag.c_str();
    check(hiface_session_search_start_v1(session_.handle, &config), "start camera search");
    mode_ = 'S';
    status = "Face the camera.";
}
void FaceWorkflow::finishFlow() {
    HiFaceFlowResultV1 result{}; result.struct_size = sizeof(result);
    Feature feature{}; std::vector<uint8_t> preview(HIFACE_ALIGNED_PREVIEW_RGBA_BYTES);
    HiFaceFlowMediaV1 media{};
    auto release = std::unique_ptr<HiFaceFlowMediaV1, decltype(&hiface_flow_media_release_v1)>(
        &media, hiface_flow_media_release_v1);
    const char finished_mode = mode_;
    const bool recorded = recording_;
    const bool verification = finished_mode == 'V', liveness = finished_mode == 'L';
    const bool guided_capture = finished_mode == 'C' || finished_mode == 'E';
    std::shared_ptr<const Image> frame;
    try {
        check(hiface_session_face_flow_copy_result_with_media_v1(session_.handle, &result, feature.data(),
            feature.size(), preview.data(), preview.size(), &media), "copy flow result");
        // Enrollment uses the aligned preview and JPEG; only recognition cards need an extra RGBA image.
        if (verification || liveness) frame = copyFlowFrame(session_.handle);
    } catch (...) {
        // Cleanup must preserve the original failure for the UI.
        try { stop(); } catch (...) {}
        throw;
    }
    // Always release the completed Core flow, including when a later disk write fails.
    //
    // 即使后续磁盘写入失败，也必须释放已经结束的 Core 流程。
    stop();
    result_frame = std::move(frame);
    if (media.jpeg_size) {
        // Copy before releasing Core media; this single result survives stop() without writing a file.
        result_frame_jpeg.assign(media.jpeg, media.jpeg + media.jpeg_size);
        result_frame_width = media.width;
        result_frame_height = media.height;
    }
    std::string message = outcome(result.outcome);
    if (result.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) message += " | liveness " + score(result.liveness_score);
    if (result.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) message += " | similarity " + score(result.similarity);
    if (verification || liveness) {
        RecognitionResult display{result.outcome, verification, verification ? reference_id : "", {}, {}};
        if (recorded && result.outcome == HIFACE_FLOW_OUTCOME_PASSED)
            display.video = saveFlowVideo(data_directory_, media.video_mp4, media.video_size);
        if ((result.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) && std::isfinite(result.similarity))
            display.similarity = result.similarity;
        if ((result.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) && std::isfinite(result.liveness_score))
            display.liveness = result.liveness_score;
        recognition_result = std::move(display);
    }
    // Keep the aligned thumbnail for the capture confirmation step.
    if (guided_capture && (result.flags & HIFACE_FLOW_RESULT_HAS_PREVIEW))
        aligned_preview = std::make_shared<Image>(Image{HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE, std::move(preview)});
    if (result.outcome == HIFACE_FLOW_OUTCOME_PASSED && guided_capture) {
        require(result.flags & HIFACE_FLOW_RESULT_HAS_FEATURE, "Capture returned no feature");
        require(result.flags & HIFACE_FLOW_RESULT_HAS_PREVIEW, "Capture returned no aligned preview");
        stageEnrollment(feature, finished_mode);
        status = "Capture ready. Review the preview and enter a Face ID before saving.";
        return;
    }
    status = message;
    if (guided_capture || verification || liveness) {
        result_passed = result.outcome == HIFACE_FLOW_OUTCOME_PASSED;
        result_title = verification ? "1:1 Face Verification" : liveness ? "Liveness" : "Face Capture";
        result_pending_ = true; result_can_retry = true; ++flow_result_generation;
    }
}
void FaceWorkflow::showFlowError(char mode, const DemoError& error) {
    stop(); status = error.message; result_passed = false;
    if (mode != 'C' && mode != 'E' && mode != 'L' && mode != 'V') return;
    result_title = mode == 'V' ? "Unable to verify" : mode == 'L' ? "Unable to run liveness" : "Unable to capture a face";
    result_can_retry = error.status != HIFACE_STATUS_INVALID_ARGUMENT &&
        !(error.status >= HIFACE_STATUS_LICENSE_MISSING && error.status <= HIFACE_STATUS_LICENSE_CLOCK_INVALID);
    result_pending_ = true; ++flow_result_generation;
}
void FaceWorkflow::previewComparisonPhoto(bool first, const std::string& path, const std::function<bool()>& cancelled) {
    auto stopped = [&] { return cancelled && cancelled(); };
    std::shared_ptr<Image> photo;
    try { photo = std::make_shared<Image>(readImage(path.c_str())); }
    catch (const DemoError& error) {
        if (!stopped()) { (first ? comparison_first_error : comparison_second_error) = error.message; status = "Unable to read the image. Select it again."; }
        return; // Android retains the previous photo/feature when the picker fails.
    }
    Feature feature{}; std::string failure;
    try { loadModels(session_, HIFACE_LINUX_LOAD_FEATURE); feature = captureFeature(session_, *photo); }
    catch (const DemoError& error) {
        failure = accessMessage(error.status);
        if (failure.empty()) failure = error.message;
    }
    if (stopped()) return;
    stop(); aligned_preview.reset(); image_matches.clear(); boxes.clear(); comparison_similarity.reset();
    (first ? image_first : image_second) = std::move(photo);
    (first ? comparison_first_ready : comparison_second_ready) = failure.empty();
    (first ? comparison_first_path : comparison_second_path) = path;
    (first ? comparison_first_error : comparison_second_error) = failure;
    (first ? comparison_first_feature_ : comparison_second_feature_) = feature;
    status = !failure.empty() ? failure : comparison_first_ready && comparison_second_ready ? "Photos ready. Click Compare." : "Photo ready. Choose the other photo.";
}
std::vector<Box> searchBoxes(const HiFaceSearchCameraResultV1& result, bool completed, bool multi_search) {
    std::vector<Box> boxes;
    boxes.reserve(std::min<uint32_t>(result.face_count, HIFACE_SEARCH_MAX_FACES));
    for (uint32_t i = 0; i < std::min<uint32_t>(result.face_count, HIFACE_SEARCH_MAX_FACES); ++i) {
        const auto& face = result.faces[i];
        if (!std::isfinite(face.x) || !std::isfinite(face.y) || !std::isfinite(face.width) ||
            !std::isfinite(face.height) || face.width <= 0 || face.height <= 0) continue;
        const bool spoof = completed && result.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED;
        const bool rejected = spoof || (completed && result.end_reason == HIFACE_SEARCH_END_TIMEOUT);
        const bool matched = completed && result.end_reason == HIFACE_SEARCH_END_MATCH_FOUND &&
            face.threshold_passed && face.face_id[0];
        const bool quiet = multi_search || result.progress == HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL;
        Box box{face.x, face.y, face.width, face.height, quiet ? "" : "Searching...", matched, {}};
        if (matched) box.face_id.assign(face.face_id, strnlen(face.face_id, sizeof(face.face_id)));
        if (completed && !spoof && face.has_similarity && std::isfinite(face.similarity)) box.similarity = face.similarity;
        if (completed && result.has_liveness_score && std::isfinite(result.liveness_score)) box.liveness = result.liveness_score;
        box.search_mark = matched ? SearchMark::Matched : rejected ? SearchMark::Rejected : SearchMark::Pending;
        if (result.progress == HIFACE_SEARCH_STAGE_EMPTY_GALLERY) box.label = "Empty gallery";
        else if (result.progress == HIFACE_SEARCH_STAGE_FACE_TOO_LARGE) box.label = "Move back a little";
        else if (result.progress == HIFACE_SEARCH_STAGE_FACE_TOO_SMALL) box.label = "Move closer";
        if (matched)
            box.label = CameraSearchScores{box.similarity, box.liveness, box.face_id}
                .caption(box.liveness.has_value(), "MaxSim", true);
        else if (rejected || (completed && face.has_similarity && !face.threshold_passed)) {
            box.label = spoof ? "Liveness failed" : "Unknown"; box.search_mark = SearchMark::Rejected;
        }
        if (!box.label.empty() && !matched && box.similarity)
            box.label += " " + score(*box.similarity);
        boxes.push_back(std::move(box));
    }
    return boxes;
}
std::vector<Box> rgbir::pairedBoxes(const HiFaceSearchCameraResultV1& result, const SearchFeedback& feedback) {
    // Take geometry only from RGB. Only the current pair's validated feedback can name a face.
    auto boxes = searchBoxes(result, false);
    if (boxes.size() != 1 || result.face_count != 1) return boxes;
    auto& box = boxes.front();
    const auto& scores = feedback.scores;
    box.liveness = scores.liveness;
    box.similarity = scores.similarity;
    if (!scores.face_id.empty()) {
        box.face_id = scores.face_id;
        box.matched = true;
        box.search_mark = SearchMark::Matched;
        box.label = scores.caption(true, "MaxSim", true);
    } else if (feedback.rejected) {
        box.search_mark = SearchMark::Rejected;
        box.label = "Liveness failed";
    } else if (scores.similarity && (!result.faces[0].threshold_passed || result.end_reason == HIFACE_SEARCH_END_TIMEOUT)) {
        box.search_mark = SearchMark::Rejected;
        box.label = "Unknown " + score(*scores.similarity);
    }
    return boxes;
}
namespace {
float overlap(const Box& a, const Box& b) {
    const float w = std::max(0.f, std::min(a.x + a.width, b.x + b.width) - std::max(a.x, b.x));
    const float h = std::max(0.f, std::min(a.y + a.height, b.y + b.height) - std::max(a.y, b.y));
    return w * h / (a.width * a.height + b.width * b.height - w * h);
}
bool nearby(const Box& a, const Box& b) {
    const float wr = a.width / b.width, hr = a.height / b.height;
    const float dx = (a.x - b.x + (a.width - b.width) / 2) / std::min(a.width, b.width);
    const float dy = (a.y - b.y + (a.height - b.height) / 2) / std::min(a.height, b.height);
    return wr >= .7f && wr <= 1.4f && hr >= .7f && hr <= 1.4f &&
        dx * dx + dy * dy <= .09f && overlap(a, b) >= .5f;
}
// Reject crowded faces and require a unique correspondence in both directions, even after reordering.
const Box* previousMatch(const Box& box, const std::vector<Box>& current, const std::vector<Box>& previous) {
    const Box* match = nullptr;
    for (const auto& old : previous) {
        if (!nearby(box, old)) continue;
        if (match || !old.matched) return nullptr;
        match = &old;
    }
    if (!match) return nullptr;
    for (const auto& other : current)
        if (&other != &box && (overlap(box, other) > .25f || nearby(other, *match))) return nullptr;
    for (const auto& other : previous)
        if (&other != match && overlap(*match, other) > .25f) return nullptr;
    return match;
}

void copyMatch(Box& box, const Box& old) {
    box.label = old.label; box.face_id = old.face_id;
    box.similarity = old.similarity; box.liveness = old.liveness;
    box.matched = true; box.search_mark = SearchMark::Matched;
}
}

void rgbir::PairedOverlay::clear(RgbIrView& view) {
    *this = {};
    view.boxes.reset();
    view.scores = {};
}

void rgbir::PairedOverlay::advance(RgbIrView& view, int64_t now) {
    if (match_until && now >= match_until) {
        // Published snapshots are immutable. Remove the caption without losing the latest geometry.
        const auto& box = view.boxes->front();
        view.boxes = std::make_shared<const std::vector<Box>>(1,
            Box{box.x, box.y, box.width, box.height, "", false, {}, false, {}, SearchMark::Pending});
        match_until = 0;
    }
    if (result_until && now >= result_until) {
        view.scores = pending = {};
        if (view.guidance != searchSuccess) view.guidance = "Searching...";
        result_until = 0;
    } else if (pending.available() && now >= next_refresh) {
        view.scores = std::move(pending);
        pending = {};
        next_refresh = now + 500;
    }
}

void rgbir::PairedOverlay::update(RgbIrView& view, const Sample& sample, const SearchFeedback& feedback, int64_t now) {
    // A timeout may select an earlier pair for the result card. Draw only the current pair.
    const auto& live = sample.live();
    const auto& rgb = live.search;
    const auto& ir = live.infrared;
    auto boxes = pairedBoxes(rgb, sample.preview ? searchFeedback(live) : feedback);
    const bool single = boxes.size() == 1 && rgb.detected_count == 1 && rgb.face_count == 1 && !sample.ir_only_face;
    const bool continuous = single && last_frame >= 0 && now >= last_frame && now - last_frame <= 300 &&
        source == ir.source_id && pair < ir.pair_id && view.analysis_width == rgb.image_width &&
        view.analysis_height == rgb.image_height && nearby(boxes.front(), view.boxes->front());
    const bool interval = !sample.preview && continuous && rgb.progress == HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL &&
        rgb.end_reason == HIFACE_SEARCH_END_NONE && ir.input_status == HIFACE_SEARCH_IR_NOT_EVALUATED &&
        !ir.has_score && !ir.ir_detected_count && !rgb.has_liveness_score && !rgb.faces[0].has_similarity;
    view.guidance = feedback.guidance;
    if (interval && now < match_until) {
        copyMatch(boxes.front(), view.boxes->front());
    } else {
        match_until = single && boxes.front().matched ? now + 500 : 0;
    }
    // A fresh verdict always supersedes the last one. Coalesce only repeated scores for the same ID.
    const auto& scores = feedback.scores;
    if (single && scores.available()) {
        const bool changed = !continuous || reason != sample.search.end_reason || rejected != feedback.rejected ||
            scores.face_id != view.scores.face_id || !view.scores.available();
        if (changed || now >= next_refresh) {
            view.scores = scores;
            pending = {};
            next_refresh = now + 500;
        } else {
            pending = scores;
        }
        reason = sample.search.end_reason;
        rejected = feedback.rejected;
        result_until = now + 1500;
    } else if (!interval) {
        view.scores = pending = {};
        result_until = 0;
    }
    last_frame = single ? now : -1;
    source = ir.source_id;
    pair = ir.pair_id;
    view.analysis_width = rgb.image_width;
    view.analysis_height = rgb.image_height;
    view.boxes = boxes.empty() ? nullptr : std::make_shared<const std::vector<Box>>(std::move(boxes));
    advance(view, now);
}

const char* SearchOverlay::update(std::vector<Box>& boxes, const HiFaceSearchCameraResultV1& result, bool multi, int64_t now) {
    auto next = searchBoxes(result, true, multi);
    const bool interval = result.progress == HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL;
    const bool detection_only = result.end_reason == HIFACE_SEARCH_END_NONE &&
        (interval || (multi && result.progress == HIFACE_SEARCH_STAGE_SEARCHING)) && !result.has_liveness_score &&
        std::none_of(next.begin(), next.end(), [](const Box& b) { return b.similarity.has_value(); });
    // A hidden face can become the selected largest face. Never carry identity across that transition.
    const bool visible = !next.empty() && next.size() == result.face_count && result.detected_count == result.face_count &&
        (multi || result.face_count == 1);
    const bool continuous = visible && width == result.image_width && height == result.image_height &&
        last_frame_ms >= 0 && now >= last_frame_ms && now - last_frame_ms <= 300;
    if (detection_only && continuous && now < score_until_ms) {
        // Display only. Keep the original score deadline and the new detection's coordinates.
        bool held = false;
        for (auto& box : next) {
            const auto* old = previousMatch(box, next, boxes);
            if (!old) continue;
            copyMatch(box, *old);
            held = true;
        }
        if (!held) score_until_ms = 0;
    } else {
        score_until_ms = result.end_reason == HIFACE_SEARCH_END_MATCH_FOUND ? now + 1000 : 0;
    }
    last_frame_ms = visible ? now : -1;
    width = result.image_width; height = result.image_height;
    boxes = std::move(next);
    return cameraSearchStatus(result, multi);
}
bool FaceWorkflow::process(const CameraFrame& input) {
    if (mode_ == 'P' || importing_ || enrollment_.pending() || result_pending_) return false;
    search_frame_image.reset();
    const auto begin = monotonicMilliseconds(); const auto frame = input.view();
    if (mode_ == 'S') {
        HiFaceSearchBatchHandle raw = nullptr;
        const auto prepared = hiface_session_search_prepare_yuv420_v1(session_.handle, database_.handle, &frame, begin, &raw);
        if (prepared == HIFACE_STATUS_FRAME_SKIPPED) return false;
        check(prepared, "prepare camera search");
        std::unique_ptr<HiFaceSearchBatchOpaque, decltype(&hiface_search_batch_destroy_v1)> batch(raw, hiface_search_batch_destroy_v1);
        HiFaceSearchCameraResultV1 preview{}; preview.struct_size = sizeof(preview);
        check(hiface_search_batch_read_v1(raw, &preview), "read camera search preview");
        check(hiface_search_batch_resolve_v1(raw, database_.handle), "resolve camera search");
        check(hiface_session_search_complete_v1(session_.handle, raw), "complete camera search");
        HiFaceSearchCameraResultV1 result{}; result.struct_size = sizeof(result);
        check(hiface_search_batch_read_v1(raw, &result), "read camera search");
        if (settings_.return_frame_jpeg && result.end_reason != HIFACE_SEARCH_END_NONE)
            search_frame_image = copySearchFrameImage(session_.handle, raw, result.frame_id);
        // An earlier timeout sample belongs to its own scene, never to the live preview.
        const bool earlier = result.frame_id != preview.frame_id;
        status = search_overlay.update(boxes, earlier ? preview : result, settings_.search_multi, monotonicMilliseconds());
        if (earlier) status = cameraSearchStatus(result, settings_.search_multi);
    } else {
        std::array<HiFaceFaceV1, HIFACE_MAX_FACES> faces{};
        HiFaceFrameResultV1 result{}; result.struct_size = sizeof(result); result.faces = faces.data(); result.capacity = faces.size();
        // The live shutter needs pose even when the contour overlay is hidden.
        //
        // 关闭轮廓显示后仍需获取头姿，快门才能根据角度切换状态。
        const bool detailed = mode_ == 'D' || settings_.detailed;
        if (detailed && !detailed_detection_ready_) {
            loadBaseModels(session_);
            detailed_detection_ready_ = true;
        }
        HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, settings_.detection_faces, detailed ? 1u : 0u};
        HiFaceFlowEventV1 event{}; event.struct_size = sizeof(event);
        const auto processed = hiface_session_process_camera_yuv420_v1(session_.handle, &frame, &request, begin, &result, &event);
        if (processed == HIFACE_STATUS_FRAME_SKIPPED) return false;
        check(processed, "process camera frame");
        boxes = detectionBoxes(faces.data(), result.count, settings_.detailed, mode_ == 'D');
        // Core emits progress only when it changes. An empty event must not
        // replace the current action/hold instruction with its default stage.
        //
        // Core 仅在进度变化时发送事件；空事件不能覆盖当前动作或保持姿态提示。
        if (mode_ != 'D' && event.kind != HIFACE_FLOW_EVENT_NONE) {
            status = stage(event.stage);
            if (event.has_action && event.stage == HIFACE_STAGE_PERFORM_ACTION) {
                status = std::string(actionInstruction(event.action)) + " (" + std::to_string(event.step_number) + "/" + std::to_string(event.step_count) + ")";
            }
            if (event.kind == HIFACE_FLOW_EVENT_ERROR) { stop(); check(event.flow_status, "face flow"); }
            else if (event.kind == HIFACE_FLOW_EVENT_RESULT_AVAILABLE) finishFlow();
        }
    }
    inference_ms = monotonicMilliseconds() - begin;
    return true;
}

void FaceWorkflow::imageOperation(const std::string& operation, const std::string& first, const std::string& second,
        const std::string& id, const std::string& group, const std::string& tag) {
    if (operation == "compare") {
        if (comparison_first_path != first || !comparison_first_ready) previewComparisonPhoto(true, first);
        if (comparison_second_path != second || !comparison_second_ready) previewComparisonPhoto(false, second);
        require(comparison_first_ready && comparison_second_ready, "Choose two photos with valid face features before comparing");
        float similarity = 0;
        // This API only returns a similarity score. For a match decision, the suggested cutoff is 0.80 (inclusive).
        check(hiface_feature_compare_v1(comparison_first_feature_.data(), comparison_second_feature_.data(), comparison_first_feature_.size(), &similarity), "compare photos");
        comparison_similarity = similarity;
        std::ostringstream percent; percent << std::fixed << std::setprecision(2) << similarity * 100;
        status = "Similarity " + percent.str() + "% (photo comparison; no liveness)";
        return;
    }
    require(!importing_, "Stop the import before processing an image");
    require(operation=="detect" || operation=="reference" || operation=="enroll" || operation=="search", "Unknown image operation");
    // Decode before discarding the last usable photo; a cancelled/broken selection must be retryable.
    //
    // 先读新照片再替换旧结果，坏图或错误路径不应清空上一次可用照片。
    auto selected_image=std::make_shared<Image>(readImage(first.c_str()));
    stop();
    if (operation == "detect") {
        std::array<HiFaceFaceV1, HIFACE_MAX_FACES> faces{};
        if (settings_.detailed && !detailed_detection_ready_) {
            loadBaseModels(session_);
            detailed_detection_ready_ = true;
        }
        HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, settings_.detection_faces, settings_.detailed ? 1u : 0u};
        HiFaceFrameResultV1 result{}; result.struct_size = sizeof(result); result.faces = faces.data(); result.capacity = faces.size();
        check(hiface_session_process_rgba_v1(session_.handle, selected_image->rgba.data(), selected_image->rgba.size(), selected_image->width, selected_image->height, &request, &result), "detect image");
        image_first=std::move(selected_image);image_second.reset();aligned_preview.reset();image_matches.clear();
        boxes = detectionBoxes(faces.data(), result.count); status = "Photo faces: " + std::to_string(result.count); return;
    }
    loadModels(session_, HIFACE_LINUX_LOAD_FEATURE);
    std::vector<uint8_t> preview;
    const auto feature = operation == "search" ? captureFeature(session_, *selected_image, &preview)
                                               : captureEnrollmentPhoto(session_, *selected_image, &preview);
    image_first=std::move(selected_image);image_second.reset();image_matches.clear();
    aligned_preview = std::make_shared<Image>(Image{HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE, std::move(preview)});
    if (operation == "search") {
        HiFaceSearchResultsHandle raw = nullptr;
        // This query returns only scores at or above the configured threshold (0.80 by default).
        check(hiface_search_query_v1(database_.handle, feature.data(), feature.size(), settings_.group.c_str(), settings_.tag.c_str(), 5, settings_.search_threshold, &raw), "search photo");
        SearchResults owned(raw, hiface_search_results_destroy_v1); image_matches = readResults(raw);
        status = "Photo Top-5 matches: " + std::to_string(image_matches.size());
        return;
    }

    stageEnrollment(feature, operation == "reference" ? 'C' : 'E');
    status = operation == "reference"
        ? "Review the photo and enter a Face ID before saving."
        : "Photo capture ready. Review the preview and confirm saving; nothing has been added yet.";
}
void FaceWorkflow::clearPhotoSearch() { search_photo.reset(); photo_search.reset(); search_photo_path.clear(); }
std::string FaceWorkflow::photoSearchSummary() const {
    if (!photo_search) return "Choose a photo to search. A camera is not required.";
    auto summary = photo_search->faces.empty() ? std::string("No faces found in this photo.") : "Photo search: " + std::to_string(photo_search->faces.size()) + " faces, " + std::to_string(photo_search->matched) + " matched.";
    if (photo_search->library_count == 0) summary += " Face library is empty. Enroll faces or import features first.";
    return summary;
}
void FaceWorkflow::searchPhoto(const std::string& path, const std::function<bool()>& cancelled) {
    require(!importing_, "Stop the import before searching a photo"); stop(); clearPhotoSearch();
    const auto begin = monotonicMilliseconds();
    auto image = std::make_shared<Image>(readSearchImage(path.c_str()));
    if (cancelled && cancelled()) return;
    loadModels(session_, HIFACE_LINUX_LOAD_FEATURE);
    auto report = std::make_shared<ImageSearchReport>(searchImage(session_, database_, *image, cancelled));
    if (report->cancelled || (cancelled && cancelled())) return;
    search_photo = std::move(image); photo_search = std::move(report); search_photo_path = path;
    inference_ms = monotonicMilliseconds() - begin;
    status = photoSearchSummary();
}
void FaceWorkflow::loadGallery(uint32_t offset, const std::string& id, const std::string& group, const std::string& tag, bool append) {
    check(hiface_search_count_v1(database_.handle, group.c_str(), tag.c_str(), &filtered_count), "count filtered gallery");
    recount(); std::vector<GalleryEntry> loaded;
    if (id.empty()) loaded = listGallery(database_, group, tag, offset, 100);
    else {
        uint32_t exists = 0; check(hiface_search_contains_v1(database_.handle, id.c_str(), &exists), "find face ID");
        if (exists) loaded.push_back(getEntry(database_, id));
    }
    gallery_next_offset = offset + static_cast<uint32_t>(loaded.size());
    for (auto& row : loaded) row.photo = FacePhotoStore(data_directory_).load(row.id);
    gallery_has_more = id.empty() && !loaded.empty() && gallery_next_offset < filtered_count;
    if (!append || !id.empty()) { gallery_rows = std::move(loaded); gallery_offset = offset; }
    else {
        std::unordered_map<std::string,size_t> indices;indices.reserve(gallery_rows.size()+loaded.size());
        for(size_t i=0;i<gallery_rows.size();++i)indices.emplace(gallery_rows[i].id,i);
        for(auto& row:loaded) {
            const auto at=indices.emplace(row.id,gallery_rows.size());
            if(at.second)gallery_rows.push_back(std::move(row));else gallery_rows[at.first->second]=std::move(row);
        }
    }
    if (!importing_) status = id.empty() ? "Gallery loaded" : gallery_rows.empty() ? "Face ID not found" : "Face ID found";
}
void FaceWorkflow::deleteEntry(const std::string& id) {
    require(!importing_, "Stop import before deleting a face");
    uint64_t deleted = 0; check(hiface_search_delete_v1(database_.handle, id.c_str(), &deleted), "delete face ID"); recount();
    FacePhotoStore(data_directory_).remove(id);
    if (id == reference_id && !reference_from_captured_) clearReference();
    status = deleted ? "Deleted " + id : "Face ID not found";
}
void FaceWorkflow::updateEntry(const std::string& id, const std::string& group, const std::string& tag) {
    require(!importing_, "Stop import before editing a face");
    check(hiface_search_update_metadata_v1(database_.handle, id.c_str(), group.c_str(), tag.c_str(), 0), "update face metadata"); status = "Metadata updated: " + id;
}
void FaceWorkflow::startImport(const std::string& path, const std::string& kind, std::vector<std::string> photos) {
    require(!importing_, "An import is already running");
    stop();
    import_entries_.clear();
    imported_photo_id.clear();
    import_total = import_saved = import_failed = import_blurry = import_processed = 0;
    if (kind == "local") {
        require(!photos.empty() && photos.size() <= localPhotoLimit, "Choose 1 to 100 photos");
        loadModels(session_, HIFACE_LINUX_LOAD_FEATURE);
        import_photos_ = std::move(photos);
        import_total = import_photos_.size();
    } else if (kind == "features") {
        import_entries_ = readFeatureFile(path);
        import_total = import_entries_.size();
    } else {
        require(kind == "images", "Unknown import source");
        curlPath();
        loadModels(session_, HIFACE_LINUX_LOAD_FEATURE);
        import_total = demoImageCount;
    }
    importing_ = import_total != 0;
    status = importing_ ? "Import started. Stop import keeps completed batches." : "Import source is empty";
}
void FaceWorkflow::stepImport() {
    if (!importing_) return;
    try {
        if (import_entries_.empty()) {
            const bool local = !import_photos_.empty();
            GalleryEntry row;
            Image preview{HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE, {}};
            try {
                if (local) {
                    row.id = localPhotoId(import_photos_[import_processed]);
                    require(!row.id.empty() && row.id.size() <= HIFACE_SEARCH_MAX_TEXT_BYTES &&
                        row.id.find_first_of("\r\n") == std::string::npos, "Invalid photo ID");
                }
                const auto photo = local ? readImage(import_photos_[import_processed].c_str()) : downloadDemoImage(import_processed);
                row.feature = encodeFeature(captureEnrollmentPhoto(session_, photo, local ? &preview.rgba : nullptr)).data();
            } catch (const DemoError& error) {
                if (error.sdk_status_known && error.status != HIFACE_STATUS_IMAGE_NO_FACE &&
                    error.status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL &&
                    error.status != HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY) throw;
                if (error.sdk_status_known && error.status == HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY) ++import_blurry;
                ++import_failed;
            }
            if (!row.feature.empty()) {
                if (!local) {
                    row.id = std::to_string(import_processed) + ".png";
                    row.group = "image";
                }
                saveEntry(database_, row);
                if (local) {
                    FacePhotoStore(data_directory_).save(row.id, &preview);
                    if (import_total == 1) imported_photo_id = row.id;
                } else {
                    FacePhotoStore(data_directory_).remove(row.id);
                }
                ++import_saved;
            }
            ++import_processed;
        } else {
            const auto count = std::min<size_t>(100, import_entries_.size() - import_processed);
            saveEntries(database_, import_entries_, import_processed, count);
            for (size_t i = import_processed; i < import_processed + count; ++i) FacePhotoStore(data_directory_).remove(import_entries_[i].id);
            import_processed += count; import_saved += count;
        }
        recount();
        status = "Import " + std::to_string(import_processed) + "/" + std::to_string(import_total) + " | saved " + std::to_string(import_saved) + " | failed " + std::to_string(import_failed)
        + (import_blurry ? " | blurry " + std::to_string(import_blurry) : "");
        if (import_processed == import_total) { importing_ = false; import_entries_.clear(); import_photos_.clear(); status = "Completed: " + status; }
    } catch (...) {
        // Each completed batch already refreshed the count. Preserve the original failure.
        importing_ = false; import_entries_.clear(); import_photos_.clear();
        status = "Import failed; previous batches saved: " + std::to_string(import_saved); throw;
    }
}
void FaceWorkflow::cancelImport() {
    if (!importing_) return;
    importing_ = false; import_entries_.clear(); import_photos_.clear();
    status = "Import stopped | saved " + std::to_string(import_saved) + " | failed " + std::to_string(import_failed)
        + (import_blurry ? " | blurry " + std::to_string(import_blurry) : ""); recount();
}
}
