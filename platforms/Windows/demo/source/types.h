#pragma once
#include "ui_language.h"
#include "hiface/client.hpp"
#include "hiface/database.hpp"
#include <exception>
namespace hiface_demo {
using hiface::Image; using hiface::CameraFrame; using hiface::Feature;
using hiface::SearchOptions; using hiface::FlowKind; using hiface::FlowOptions;
using hiface::DetailedFace; using hiface::CaptureResult; using hiface::FlowResult;
using hiface::Person; using Gallery = hiface::Database; using SdkError = hiface::Error;
using hiface::check; using hiface::flowConfig;
using hiface::encodeFeature; using hiface::decodeFeature; using hiface::compareFeatureText;

inline std::string accessMessage(HiFaceStatus status) {
    const auto code = hiface_access_error_code_v1(status);
    if (!code) return {};
    return uiText(u8"功能不可用（错误码 ") + std::to_string(code) + uiText(u8"）");
}

// Keep the SDK error for diagnostics and use one prompt for unavailable features.
inline std::string demoErrorMessage(const SdkError& error, const char* prefix = "") {
    if (error.status == HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY) return uiText(u8"人脸模糊，请更换清晰照片");
    if (error.status == HIFACE_STATUS_GALLERY_FULL) return uiText(u8"本次写入将超过人脸库 5 万条容量上限，整批未写入。");
    if (auto message = accessMessage(error.status); !message.empty()) return message;
    return std::string(prefix) + error.what();
}

inline std::string demoErrorMessage(std::exception_ptr error, const char* prefix = "") {
    try {
        std::rethrow_exception(error);
    } catch (const SdkError& sdk) {
        return demoErrorMessage(sdk, prefix);
    } catch (const std::exception& other) {
        return std::string(prefix) + other.what();
    }
}
}
