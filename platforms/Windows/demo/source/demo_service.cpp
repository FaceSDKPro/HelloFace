#include "demo_service.h"
#include "enrollment_draft.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
namespace hiface_demo {
namespace {
std::string actionName(HiFaceFlowActionV1 action) {
    switch (action) {
        case HIFACE_ACTION_BLINK: return u8"眨眼"; case HIFACE_ACTION_MOUTH_OPEN: return u8"张嘴";
        case HIFACE_ACTION_NOD_HEAD: return u8"点头"; case HIFACE_ACTION_SHAKE_HEAD: return u8"摇头";
        default: return u8"完成当前动作";
    }
}
std::string progressText(const HiFaceFlowEventV1& event, FlowKind kind) {
    switch (event.stage) {
        case HIFACE_STAGE_MULTIPLE_FACES: return u8"请保持画面中只有一人";
        case HIFACE_STAGE_FACE_TOO_SMALL: return u8"请靠近摄像头";
        case HIFACE_STAGE_HOLD_STILL: return kind == FlowKind::Capture ? u8"请保持正脸不动" : u8"请正对镜头";
        case HIFACE_STAGE_FACE_UNSTABLE: return u8"请保持人脸稳定";
        case HIFACE_STAGE_WAITING_FOR_FACE: return u8"请正对镜头";
        case HIFACE_STAGE_PERFORM_ACTION: return u8"请" + actionName(event.action) + " (" + std::to_string(event.step_number) + "/" + std::to_string(event.step_count) + ")";
        default: return u8"请正对镜头";
    }
}
}
std::string flowOutcomeText(HiFaceFlowOutcomeV1 outcome) {
    switch (outcome) {
        case HIFACE_FLOW_OUTCOME_PASSED: return u8"通过";
        case HIFACE_FLOW_OUTCOME_NOT_MATCHED: return u8"身份不匹配";
        case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED: return u8"活体未通过";
        case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT: return u8"等待人脸超时";
        case HIFACE_FLOW_OUTCOME_FACE_LOST: return u8"人脸丢失";
        case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES: return u8"检测到多人";
        case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT: return u8"动作超时";
        case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT: return u8"最终采样超时";
        default: return u8"检测未通过";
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
        display.title = passed ? u8"验证通过" : u8"验证未通过";
        display.similarity = (result.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) && std::isfinite(result.similarity)
            ? score(result.similarity * 100.f, 2) + "%" : u8"—";
    } else if (passed) {
        display.title = u8"活体检测通过";
    } else {
        display.title = u8"活体检测未通过";
        switch (result.outcome) {
            case HIFACE_FLOW_OUTCOME_SPOOF_DETECTED: display.reason = u8"疑似非真人"; break;
            case HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT: display.reason = u8"等待人脸超时"; break;
            case HIFACE_FLOW_OUTCOME_FACE_LOST: display.reason = u8"目标人脸已离开画面"; break;
            case HIFACE_FLOW_OUTCOME_MULTIPLE_FACES: display.reason = u8"画面中出现多张人脸"; break;
            case HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT: display.reason = u8"指定动作超时"; break;
            case HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT: display.reason = u8"最终采样未完成，请保持正脸并重试"; break;
            case HIFACE_FLOW_OUTCOME_NOT_MATCHED: display.title = u8"验证未通过"; display.reason = u8"不是同一个人"; break;
            default: break;
        }
    }
    if ((result.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) && std::isfinite(result.liveness_score))
        display.liveness = score(result.liveness_score, 4);
    return display;
}

bool searchFaceAccepted(const Update& update, const HiFaceSearchCameraFaceV1& face) {
    return update.searching && update.matched && update.end_reason == HIFACE_SEARCH_END_MATCH_FOUND
        && face.has_similarity && face.threshold_passed && face.face_id[0];
}
std::string searchFaceText(const Update& update, const HiFaceSearchCameraFaceV1& face, bool multi_search) {
    if (multi_search && update.end_reason == HIFACE_SEARCH_END_NONE && (!face.has_similarity || face.threshold_passed))
        return {};
    std::ostringstream text;
    if (update.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) text << u8"活体未通过 · 不确认身份";
    else if (searchFaceAccepted(update, face)) {
        text.imbue(std::locale::classic());
        text << std::string(face.face_id, std::find(std::begin(face.face_id), std::end(face.face_id), '\0'))
             << '=' << std::fixed << std::setprecision(2) << face.similarity;
        if (update.has_liveness && std::isfinite(update.liveness_score))
            text << ", Liveness=" << update.liveness_score;
        return text.str();
    }
    else if (face.has_similarity) text << u8"未匹配 · 请录入人脸或更换清晰正脸";
    else text << u8"等待有效人脸 / 搜索结果";
    if (face.has_similarity) text << std::fixed << std::setprecision(3) << u8" · 相似度 " << face.similarity;
    return text.str();
}
std::string bestSearchMatchCaption(const Update& update, bool include_liveness) {
    if (update.paused) return {};
    const HiFaceSearchCameraFaceV1* best = nullptr;
    for (const auto& face : update.faces) {
        if (!searchFaceAccepted(update, face) || !std::isfinite(face.similarity)) continue;
        if (!best || face.similarity > best->similarity) best = &face;
    }
    if (!best) return {};
    // Format: 1001=0.92, Liveness=0.97; keep both scores on the selected result row.
    //
    // 五平台统一格式；结果第二行不能混用不同人脸的身份和分数。
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::string(best->face_id, std::find(std::begin(best->face_id), std::end(best->face_id), '\0'))
         << "=" << std::fixed << std::setprecision(2) << best->similarity;
    if (include_liveness && update.has_liveness && std::isfinite(update.liveness_score))
        text << ", Liveness=" << update.liveness_score;
    return text.str();
}
std::string searchStatusText(const Update& update, bool multi_search) {
    if (update.paused) return u8"搜索已暂停，恢复后重新识别";
    if (update.search_progress == HIFACE_SEARCH_STAGE_EMPTY_GALLERY) return u8"当前搜索范围没有人员，请先录入或检查分组、标签";
    if (update.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) return u8"活体未通过，本轮不确认身份";
    if (update.matched) {
        size_t matched = 0;
        for (const auto& face : update.faces) if (searchFaceAccepted(update, face)) ++matched;
        return u8"已识别 " + std::to_string(matched) + u8" / " + std::to_string(update.faces.size()) + u8" 张人脸";
    }
    if (update.search_progress == HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL)
        return multi_search ? "" : u8"成功间隔中，稍后开始下一轮识别";
    if (update.search_progress == HIFACE_SEARCH_STAGE_FACE_TOO_SMALL) return u8"人脸太小，请靠近摄像头";
    if (update.end_reason == HIFACE_SEARCH_END_TIMEOUT) return u8"本轮未找到匹配人员，继续搜索";
    if (update.faces.empty()) return u8"请正对镜头";
    return multi_search ? "" : u8"正在搜索，尚未确认身份";
}
std::string bestSearchScoreCaption(const Update& update, bool include_liveness, bool chinese) {
    const auto matched = bestSearchMatchCaption(update, include_liveness);
    if (!matched.empty()) return matched;
    if (!update.searching || update.paused || update.end_reason == HIFACE_SEARCH_END_NONE ||
            update.end_reason == HIFACE_SEARCH_END_NO_FACE) return {};
    const HiFaceSearchCameraFaceV1* best = nullptr;
    for (const auto& face : update.faces) {
        if (!face.has_similarity || !std::isfinite(face.similarity)) continue;
        if (!best || face.similarity > best->similarity) best = &face;
    }
    if (!best) return {};
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << (chinese ? u8"最相似" : "MaxSim") << '=' << std::fixed << std::setprecision(2) << best->similarity;
    if (include_liveness && update.has_liveness && std::isfinite(update.liveness_score))
        text << ", Liveness=" << update.liveness_score;
    return text.str();
}
CaptureResult DemoService::captureEnrollmentImage(const Image& image) {
    auto faces = client_.captureFaces(image, 2);
    EnrollmentDraft::requireSingleFace(faces.size());
    check(faces.front().status, u8"图片录入采集失败，请选择清晰、足够大的正脸照片");
    if (!faces.front().capture) throw std::runtime_error(u8"未取得录入预览，请重新选择图片");
    return std::move(*faces.front().capture);
}
DemoService::DemoService(const std::filesystem::path& database)
    : client_(database), database_(database) {}
void DemoService::startFlow(const FlowOptions& options) {
    client_.beginFlow(options);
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
    if (update.cancelled) { update.message = u8"已取消"; return update; }
    if (update.skipped) return update;
    if (update.result) {
        const auto& result = *update.result;
        update.message = flowOutcomeText(result.metadata.outcome);
        if (result.metadata.flags & HIFACE_FLOW_RESULT_HAS_LIVENESS) update.message += u8" | 活体=" + std::to_string(result.metadata.liveness_score);
        if (result.metadata.flags & HIFACE_FLOW_RESULT_HAS_SIMILARITY) update.message += u8" | 相似度=" + std::to_string(result.metadata.similarity);
    } else if (update.flow_active) {
        progress_.observe(update.event, frame_at_ms);
        update.message = progressText(progress_.last, flow_kind_);
        update.action_deadline_ms = progress_.deadline_ms;
    } else if (update.paused) update.message = u8"搜索已暂停";
    else if (!update.searching) update.message = u8"检测到 " + std::to_string(update.faces.size()) + u8" 张人脸";
    else {
        update.message = searchStatusText(update, multi_search);
        if (update.has_liveness) update.message += u8" | 活体=" + std::to_string(update.liveness_score);
    }
    return update;
}
Update DemoService::detectDetailed(const Image& image, uint32_t maximum, bool detailed) {
    Update update; static_cast<hiface::FrameUpdate&>(update) = client_.detectDetailed(image, maximum, detailed);
    update.message = u8"图片检测: " + std::to_string(update.faces.size()) + u8" 张人脸"; return update;
}
}
