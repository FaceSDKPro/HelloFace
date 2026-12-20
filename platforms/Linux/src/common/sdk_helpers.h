#pragma once
#include "hiface/hiface_linux.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <clocale>
#include <fstream>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace hiface_linux_demo {
using Feature = std::array<float, HIFACE_FACE_FEATURE_DIMENSION>;
using FeatureText = std::array<char, HIFACE_FEATURE_TEXT_BUFFER_SIZE>;
// Demo error text with an optional known SDK status. sdk_status_known distinguishes SDK failures from
// local parsing/filesystem errors.
//
// 附带可选已知 SDK 状态的 Demo 错误文字；sdk_status_known 区分 SDK 失败与本地解析/文件系统错误。
struct DemoError {
    std::string message;
    HiFaceStatus status = HIFACE_STATUS_INTERNAL_ERROR;
    bool sdk_status_known = false;
    explicit DemoError(std::string text) : message(std::move(text)) {}
    DemoError(std::string text, HiFaceStatus code) : message(std::move(text)), status(code), sdk_status_known(true) {}
};

using AccessErrorMapper = decltype(&hiface_access_error_code_v1);

inline std::string accessMessage(HiFaceStatus status, AccessErrorMapper mapper = hiface_access_error_code_v1) {
    const auto code = mapper ? mapper(status) : 0;
    if (!code) return {};
    const char* locale = std::setlocale(LC_CTYPE, nullptr);
    if (locale && std::string_view(locale).rfind("zh", 0) == 0) {
        return u8"功能不可用（错误码 " + std::to_string(code) + u8"）";
    }
    return "Feature unavailable. (Error code " + std::to_string(code) + ")";
}

inline const char* statusName(HiFaceStatus status) {
    switch (status) {
        case HIFACE_STATUS_OK: return "OK";
        case HIFACE_STATUS_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case HIFACE_STATUS_INVALID_STATE: return "INVALID_STATE";
        case HIFACE_STATUS_MODEL_LOAD_FAILED: return "MODEL_LOAD_FAILED";
        case HIFACE_STATUS_UNSUPPORTED_FORMAT: return "UNSUPPORTED_FORMAT";
        case HIFACE_STATUS_RESOURCE_EXHAUSTED: return "RESOURCE_EXHAUSTED";
        case HIFACE_STATUS_FRAME_SKIPPED: return "FRAME_SKIPPED";
        case HIFACE_STATUS_BUSY: return "BUSY";
        case HIFACE_STATUS_DATABASE_ERROR: return "DATABASE_ERROR";
        case HIFACE_STATUS_NOT_FOUND: return "NOT_FOUND";
        case HIFACE_STATUS_GALLERY_FULL: return "GALLERY_FULL";
        case HIFACE_STATUS_IMAGE_NO_FACE: return "IMAGE_NO_FACE";
        case HIFACE_STATUS_IMAGE_FACE_TOO_SMALL: return "IMAGE_FACE_TOO_SMALL";
        case HIFACE_STATUS_LICENSE_MISSING: return "LICENSE_MISSING";
        case HIFACE_STATUS_LICENSE_INVALID: return "LICENSE_INVALID";
        case HIFACE_STATUS_LICENSE_NOT_YET_VALID: return "LICENSE_NOT_YET_VALID";
        case HIFACE_STATUS_LICENSE_EXPIRED: return "LICENSE_EXPIRED";
        case HIFACE_STATUS_LICENSE_FEATURE_DENIED: return "LICENSE_FEATURE_DENIED";
        case HIFACE_STATUS_LICENSE_CLOCK_INVALID: return "LICENSE_CLOCK_INVALID";
        default: return "INTERNAL_ERROR";
    }
}

inline void require(bool condition, const std::string& message) {
    if (!condition) throw DemoError{message};
}

inline const char* galleryFullMessage() {
    const char* locale = std::setlocale(LC_CTYPE, nullptr);
    if (locale && std::string_view(locale).rfind("zh", 0) == 0)
        return u8"本次写入将超过人脸库 5 万条容量上限，整批未写入。";
    return "This batch would exceed the 50,000-record gallery limit. No records in this batch were saved.";
}

inline void check(HiFaceStatus status, const char* operation) {
    if (status == HIFACE_STATUS_OK) return;
    auto message = std::string(operation) + ": " + statusName(status) + " (" + std::to_string(status) + ")";
    if (status == HIFACE_STATUS_GALLERY_FULL) message += std::string(" ") + galleryFullMessage();
    throw DemoError{std::move(message), status};
}

// An optional preview can be missing. A rejected session must never publish its result.
inline void checkFrameAccess(HiFaceStatus status) {
    if (status == HIFACE_STATUS_BUSY || status == HIFACE_STATUS_INVALID_STATE ||
            (status >= HIFACE_STATUS_LICENSE_MISSING && status <= HIFACE_STATUS_LICENSE_CLOCK_INVALID))
        check(status, "check camera frame access");
}

inline constexpr char searchSuccess[] = "Search successful";
inline const char* cameraSearchStatus(const HiFaceSearchCameraResultV1& result, bool quiet_progress = false) {
    switch (result.end_reason) {
        case HIFACE_SEARCH_END_MATCH_FOUND: return "Match found";
        case HIFACE_SEARCH_END_TIMEOUT: return "No match (timeout)";
        case HIFACE_SEARCH_END_NO_FACE: return "No face";
        case HIFACE_SEARCH_END_SPOOF_DETECTED: return "Liveness failed";
        default: break;
    }
    switch (result.progress) {
        case HIFACE_SEARCH_STAGE_EMPTY_GALLERY: return "No faces in scope";
        case HIFACE_SEARCH_STAGE_FACE_TOO_LARGE: return "Move back a little";
        case HIFACE_SEARCH_STAGE_FACE_TOO_SMALL: return "Move closer";
        case HIFACE_SEARCH_STAGE_SEARCHING: return quiet_progress ? "" : "Searching...";
        case HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL:
            if (!result.face_count) return "No face";
            if (!quiet_progress && result.detected_count > 1) return "One person at a time";
            return searchSuccess;
        default: return "No face";
    }
}

// Optional identity/liveness values for one search display or feedback update. Missing scores stay
// absent; SDK result state remains authoritative for acceptance.
//
// 一次搜索展示或反馈更新的可选身份/活体分数；缺失分数保持为空，通过判断仍以 SDK 结果状态为准。
struct CameraSearchScores {
    std::optional<float> similarity, liveness;
    std::string face_id;

    bool available() const { return similarity || liveness; }

    bool exceeds(float similarity_threshold, std::optional<float> liveness_threshold) const {
        return similarity && *similarity > similarity_threshold &&
            (!liveness_threshold || (liveness && *liveness >= *liveness_threshold));
    }

    std::string caption(bool show_liveness = true, const char* max_similarity_label = "MaxSim",
                        bool compact = false) const {
        // Fit eight complete UTF-8 characters beside both scores without modifying the ID.
        std::string_view id = face_id;
        if (compact && id.size() > 8) {
            size_t end = 0;
            for (unsigned count = 0; count < 8 && end < id.size(); ++count) {
                ++end;
                while (end < id.size() && (static_cast<unsigned char>(id[end]) & 0xc0) == 0x80) ++end;
            }
            id = id.substr(0, end);
        }
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << (id.empty() ? max_similarity_label : id) << '=' << std::fixed << std::setprecision(2);
        if (similarity) text << *similarity;
        else text << "—";
        if (show_liveness) {
            text << ", Liveness=";
            if (liveness) text << *liveness;
            else text << "—";
        }
        return text.str();
    }
};

// Own one SDK session; configure the runtime before creation and destroy the handle on scope exit.
//
// 管理单个 SDK 会话；创建前配置运行时，离开作用域时销毁句柄。
struct Session {
    HiFaceSessionHandle handle = nullptr;
    Session() {
        HiFaceRuntimeConfigV1 runtime{sizeof(runtime), HIFACE_C_API_VERSION_V1, 0, 0};
        if (const char* threads = std::getenv("HIFACE_CPU_THREADS")) {
            require(std::string(threads) == "2" || std::string(threads) == "4",
                "HIFACE_CPU_THREADS must be 2 or 4");
            runtime.cpu_threads = threads[0] - '0';
        }
        check(hiface_runtime_configure_v1(&runtime), "configure runtime");
        HiFaceConfigV1 config{};
        config.struct_size = sizeof(config);
        config.api_version = HIFACE_C_API_VERSION_V1;
        config.compute_mode = HIFACE_COMPUTE_CPU;
        config.enable_feature = config.enable_landmark = 1;
        config.eye_closed_ear_threshold = HIFACE_DEFAULT_EYE_CLOSED_EAR_THRESHOLD;
        config.mouth_open_mar_threshold = HIFACE_DEFAULT_MOUTH_OPEN_MAR_THRESHOLD;
        check(hiface_session_create_v1(&config, &handle), "create session");
    }
    ~Session() { hiface_session_destroy_v1(handle); }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

// Own one database handle; callers serialize access and never copy the owner.
//
// 管理单个数据库句柄；调用方串行访问，持有者不可复制。
struct Database {
    HiFaceSearchDatabaseHandle handle = nullptr;
    explicit Database(const char* path) { check(hiface_search_open_v1(path, &handle), "open database"); }
    ~Database() { hiface_search_close_v1(handle); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
};

// Basic detection remains available when advanced capabilities are not licensed.
inline void loadBaseModels(Session& session) {
    HiFaceModelLoadReportV1 report{}; report.struct_size = sizeof(report);
    check(hiface_linux_load_base_models_v1(session.handle, &report), "initialize detection models");
}

inline void loadModels(Session& session, uint32_t additional_models) {
    HiFaceModelLoadReportV1 report{}; report.struct_size = sizeof(report);
    check(hiface_linux_load_builtin_models_v1(session.handle, additional_models, &report), "initialize SDK models");
    require(report.detector_backend == HIFACE_MODEL_BACKEND_CPU
            && (!(additional_models & HIFACE_LINUX_LOAD_FEATURE) || report.feature_backend == HIFACE_MODEL_BACKEND_CPU)
            && (!(additional_models & HIFACE_LINUX_LOAD_LANDMARKS) || report.landmarks_backend == HIFACE_MODEL_BACKEND_CPU)
            && (!(additional_models & HIFACE_LINUX_LOAD_RGB_LIVENESS)
                || (report.silent_liveness_s_backend == HIFACE_MODEL_BACKEND_CPU
                    && report.silent_liveness_m_backend == HIFACE_MODEL_BACKEND_CPU)), "Expected CPU models");
}

// Owned RGBA image dimensions and bytes used for SDK input and Demo display copies.
//
// 供 SDK 输入及 Demo 展示副本使用的独立 RGBA 图像尺寸和字节。
struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

inline Feature captureFeature(Session& session, const Image& image, std::vector<uint8_t>* preview = nullptr) {
    Feature feature{};
    if (preview) preview->resize(HIFACE_ALIGNED_PREVIEW_RGBA_BYTES);
    check(hiface_session_capture_rgba_v1(session.handle, image.rgba.data(), image.rgba.size(),
        image.width, image.height, feature.data(), feature.size(),
        preview ? preview->data() : nullptr, preview ? preview->size() : 0), "capture largest face");
    return feature;
}

// Request two slots so a second detection, including one with a failed crop, rejects the photo.
inline Feature captureEnrollmentPhoto(Session& session, const Image& image, std::vector<uint8_t>* preview = nullptr) {
    constexpr uint32_t capacity = 2;
    std::array<HiFaceFaceV1, capacity> faces{};
    std::array<HiFaceStatus, capacity> statuses{};
    std::array<float, capacity * HIFACE_FACE_FEATURE_DIMENSION> features{};
    uint32_t count = 0;
    if (preview) preview->resize(capacity * HIFACE_ALIGNED_PREVIEW_RGBA_BYTES);
    check(hiface_session_capture_faces_rgba_v1(session.handle, image.rgba.data(), image.rgba.size(),
        image.width, image.height, faces.data(), statuses.data(), features.data(), capacity, &count,
        preview ? preview->data() : nullptr, preview ? preview->size() : 0), "capture enrollment photo");
    require(count == 1, "Choose a photo with exactly one face");
    check(statuses[0], "capture the face in the enrollment photo");
    if (preview) preview->resize(HIFACE_ALIGNED_PREVIEW_RGBA_BYTES);
    Feature feature{};
    std::copy_n(features.begin(), feature.size(), feature.begin());
    return feature;
}

inline FeatureText encodeFeature(const Feature& feature) {
    FeatureText text{};
    check(hiface_feature_encode_text_v1(feature.data(), feature.size(), text.data(), text.size()), "encode HF1");
    return text;
}

}
