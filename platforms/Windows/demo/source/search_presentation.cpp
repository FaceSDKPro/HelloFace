#include "demo_service.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace hiface_demo {
bool searchFaceAccepted(const Update& update, const HiFaceSearchCameraFaceV1& face) {
    return update.searching && update.matched && update.end_reason == HIFACE_SEARCH_END_MATCH_FOUND
        && face.has_similarity && face.threshold_passed && face.face_id[0];
}
std::string searchFaceText(const Update& update, const HiFaceSearchCameraFaceV1& face, bool multi_search) {
    if (multi_search && update.end_reason == HIFACE_SEARCH_END_NONE && (!face.has_similarity || face.threshold_passed))
        return {};
    std::ostringstream text;
    if (update.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) return uiText(u8"活体未通过 · 不确认身份");
    if (searchFaceAccepted(update, face)) {
        text.imbue(std::locale::classic());
        text << std::string(face.face_id, std::find(std::begin(face.face_id), std::end(face.face_id), '\0'))
             << '=' << std::fixed << std::setprecision(2) << face.similarity;
        if (update.has_liveness && std::isfinite(update.liveness_score))
            text << ", Liveness=" << update.liveness_score;
        return text.str();
    }
    else if (face.has_similarity) text << uiText(u8"未匹配 · 请录入人脸或更换清晰正脸");
    else text << uiText(u8"等待有效人脸 / 搜索结果");
    if (face.has_similarity) text << std::fixed << std::setprecision(3) << uiText(u8" · 相似度 ") << face.similarity;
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
    if (update.paused) return uiText(u8"搜索已暂停，恢复后重新识别");
    if (update.search_progress == HIFACE_SEARCH_STAGE_EMPTY_GALLERY) return uiText(u8"当前搜索范围没有人员，请先录入或检查分组、标签");
    if (update.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) return uiText(u8"活体未通过，本轮不确认身份");
    if (update.matched) {
        size_t matched = 0;
        for (const auto& face : update.faces) if (searchFaceAccepted(update, face)) ++matched;
        return uiText(u8"已识别 ") + std::to_string(matched) + u8" / " + std::to_string(update.faces.size()) + uiText(u8" 张人脸");
    }
    if (update.search_progress == HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL)
        return multi_search ? "" : uiText(u8"成功间隔中，稍后开始下一轮识别");
    if (update.search_progress == HIFACE_SEARCH_STAGE_FACE_TOO_LARGE) return uiText(u8"人脸太大，请离摄像头远一点");
    if (update.search_progress == HIFACE_SEARCH_STAGE_FACE_TOO_SMALL) return uiText(u8"人脸太小，请靠近摄像头");
    if (update.end_reason == HIFACE_SEARCH_END_TIMEOUT) return uiText(u8"本轮未找到匹配人员，继续搜索");
    if (update.faces.empty()) return uiText(u8"请正对镜头");
    return multi_search ? "" : uiText(u8"正在搜索，尚未确认身份");
}
std::string bestSearchScoreCaption(const Update& update, bool include_liveness, bool chinese) {
    const auto matched = bestSearchMatchCaption(update, include_liveness);
    if (!matched.empty()) return matched;
    if (!update.searching || update.paused || update.end_reason == HIFACE_SEARCH_END_NONE ||
            update.end_reason == HIFACE_SEARCH_END_NO_FACE) return {};
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << (chinese ? uiText(u8"最相似") : "MaxSim") << '=' << std::fixed << std::setprecision(2);
    if (update.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) {
        if (!include_liveness || !update.has_liveness || !std::isfinite(update.liveness_score)) return {};
        text << u8"—, Liveness=" << update.liveness_score;
        return text.str();
    }
    const HiFaceSearchCameraFaceV1* best = nullptr;
    for (const auto& face : update.faces) {
        if (!face.has_similarity || !std::isfinite(face.similarity)) continue;
        if (!best || face.similarity > best->similarity) best = &face;
    }
    if (!best) return {};
    text << best->similarity;
    if (include_liveness && update.has_liveness && std::isfinite(update.liveness_score))
        text << ", Liveness=" << update.liveness_score;
    return text.str();
}
}
