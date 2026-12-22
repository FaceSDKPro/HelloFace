#include "ui_language.h"
#include "demo_service.h"
#include "enrollment_draft.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
namespace hiface_demo {
namespace {
const char* actionPrompt(HiFaceFlowActionV1 action) {
    switch (action) {
        case HIFACE_ACTION_BLINK: return uiText(u8"请眨眼");
        case HIFACE_ACTION_MOUTH_OPEN: return uiText(u8"请张嘴");
        case HIFACE_ACTION_NOD_HEAD: return uiText(u8"请点头");
        case HIFACE_ACTION_SHAKE_HEAD: return uiText(u8"请摇头");
        default: return uiText(u8"请完成当前动作");
    }
}
std::string progressText(const HiFaceFlowEventV1& event, FlowKind kind) {
    switch (event.stage) {
        case HIFACE_STAGE_MULTIPLE_FACES: return uiText(u8"请保持画面中只有一人");
        case HIFACE_STAGE_FACE_TOO_LARGE: return uiText(u8"请后退一点");
        case HIFACE_STAGE_FACE_TOO_SMALL: return uiText(u8"请靠近摄像头");
        case HIFACE_STAGE_HOLD_STILL:
        case HIFACE_STAGE_FACE_UNSTABLE:
            return uiText(kind == FlowKind::Capture ? u8"请保持不动" : u8"请正对镜头");
        case HIFACE_STAGE_WAITING_FOR_FACE: return uiText(u8"请正对镜头");
        case HIFACE_STAGE_PERFORM_ACTION: return actionPrompt(event.action);
        default: return uiText(u8"请正对镜头");
    }
}
}
std::string flowOutcomeText(HiFaceFlowOutcomeV1 outcome) {
    switch (outcome) {
        case HIFACE_FLOW_OUTCOME_PASSED: return uiText(u8"通过");
        case HIFACE_FLOW_OUTCOME_NOT_MATCHED: return uiText(u8"身份不匹配");
        case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED: return uiText(u8"活体未通过");
        case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT: return uiText(u8"等待人脸超时");
        case HIFACE_FLOW_OUTCOME_FACE_LOST: return uiText(u8"人脸丢失");
        case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES: return uiText(u8"检测到多人");
        case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT: return uiText(u8"动作超时");
        case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT: return uiText(u8"最终采样超时");
        default: return uiText(u8"检测未通过");
    }
}

RecognitionResultText recognitionResultText(const HiFaceFlowResultV1& result, bool verification, std::string reference_id) {
    RecognitionResultText display;
    const bool passed = result.outcome == HIFACE_FLOW_OUTCOME_PASSED;
    if (verification) display.reference_id = std::move(reference_id);
    auto score = [](float value, int digits) {
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << std::fixed << std::setprecision(digits) << value;
        return text.str();
    };
    if (verification && (passed || result.outcome == HIFACE_FLOW_OUTCOME_NOT_MATCHED)) {
        display.title = passed ? uiText(u8"验证通过") : uiText(u8"验证未通过");
        display.similarity = (result.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) && std::isfinite(result.similarity)
            ? score(result.similarity * 100.f, 2) + "%" : u8"—";
    } else if (passed) {
        display.title = uiText(u8"活体检测通过");
    } else {
        display.title = verification ? uiText(u8"验证未通过") : uiText(u8"活体检测未通过");
        switch (result.outcome) {
            case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED: display.reason = uiText(u8"疑似非真人"); break;
            case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT: display.reason = uiText(u8"等待人脸超时"); break;
            case HIFACE_FLOW_OUTCOME_FACE_LOST: display.reason = uiText(u8"目标人脸已离开画面"); break;
            case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES: display.reason = uiText(u8"画面中出现多张人脸"); break;
            case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT: display.reason = uiText(u8"指定动作超时"); break;
            case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT: display.reason = uiText(u8"最终采样未完成，请保持正脸并重试"); break;
            case HIFACE_FLOW_OUTCOME_NOT_MATCHED: display.title = uiText(u8"验证未通过"); display.reason = uiText(u8"不是同一个人"); break;
            default: break;
        }
    }
    if ((result.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) && std::isfinite(result.liveness_score))
        display.liveness = score(result.liveness_score, 4);
    return display;
}

bool isFrontal(const HiFaceFaceV1& face) {
    return face.pose_valid && std::abs(face.pitch) < 20 && std::abs(face.yaw) < 20 && std::abs(face.roll) < 20;
}

std::string detectionLabel(const HiFaceFaceV1& face) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    if (std::isfinite(face.confidence) && face.confidence >= 0 && face.confidence <= 1)
        text << std::lround(face.confidence * 100) << '%';
    if (face.pose_valid && std::isfinite(face.pitch) && std::isfinite(face.yaw) && std::isfinite(face.roll))
        text << ", P: " << std::lround(face.pitch) << ", Y: " << std::lround(face.yaw) << ", R: " << std::lround(face.roll);
    return text.str();
}

CaptureResult DemoService::captureEnrollmentImage(const Image& image) {
    auto faces = client_.captureFaces(image, 2, true, true);
    EnrollmentDraft::requireSingleFace(faces.size());
    check(faces.front().status, uiText(u8"图片录入采集失败，请选择清晰、足够大的正脸照片"));
    if (!faces.front().capture) throw std::runtime_error(uiText(u8"未取得录入预览，请重新选择图片"));
    return std::move(*faces.front().capture);
}
DemoService::DemoService(const std::filesystem::path& database)
    : client_(database), database_(database) {}
void DemoService::startFlow(const FlowOptions& options) {
    auto configured = options;
    if (configured.kind == FlowKind::Capture) {
        configured.frontal_hold_ms = kCaptureHoldMs;
        // Both registration pages use the face feature code from the photo in FlowResult::feature.
        //
        // true 表示从照片中提取人脸特征编码，通过 FlowResult::feature 返回。false 时该字段为空字符串。
        configured.include_feature = true;
    }
    client_.beginFlow(configured);
    progress_ = {};
    flow_kind_ = options.kind;
}
void DemoService::cancelFlow() {
    client_.cancelFlow();
    progress_ = {};
}
// Translate structured SDK outcomes; never persist a person while processing a frame.
//
// 逐帧调用只解释 SDK 状态，人员保存必须由确认命令执行。
Update DemoService::process(const CameraFrame& frame, const std::function<bool()>& current, bool multi_search) {
    Update update;
    const auto frame_at_ms = flowClockMs();
    static_cast<hiface::FrameUpdate&>(update) = client_.process(frame, current);
    if (update.cancelled) { update.message = uiText(u8"已取消"); return update; }
    if (update.skipped) return update;
    if (update.result) {
        const auto& result = *update.result;
        update.message = flowOutcomeText(result.metadata.outcome);
        update.speech = update.message;
        if (result.metadata.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) update.message += uiText(u8" | 活体=") + std::to_string(result.metadata.liveness_score);
        if (result.metadata.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) update.message += uiText(u8" | 相似度=") + std::to_string(result.metadata.similarity);
    } else if (update.flow_active) {
        progress_.observe(update.event, frame_at_ms, flow_kind_ == FlowKind::Capture);
        const auto& event = progress_.last;
        update.speech = progressText(event, flow_kind_);
        update.message = update.speech;
        if (event.stage == HIFACE_STAGE_PERFORM_ACTION) {
            update.speech_step = event.step_number;
            update.message += " (" + std::to_string(event.step_number) + "/" + std::to_string(event.step_count) + ")";
        }
        update.action_deadline_ms = progress_.deadline_ms;
        update.capture_deadline_ms = progress_.capture_deadline_ms;
    } else if (update.paused) update.message = uiText(u8"搜索已暂停");
    else if (!update.searching) update.message = uiText(u8"检测到 ") + std::to_string(update.faces.size()) + uiText(u8" 张人脸");
    // Scores and identities are formatted together by the visible search result.
    else if (!update.matched) update.message = searchStatusText(update, multi_search);
    return update;
}
Update DemoService::detectDetailed(const Image& image, uint32_t maximum, bool detailed) {
    Update update; static_cast<hiface::FrameUpdate&>(update) = client_.detectDetailed(image, maximum, detailed);
    update.message = uiText(u8"图片检测: ") + std::to_string(update.faces.size()) + uiText(u8" 张人脸"); return update;
}
}
