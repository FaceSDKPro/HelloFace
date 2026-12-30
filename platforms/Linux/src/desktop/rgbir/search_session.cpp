#include "search_session.h"
#include "capture_pipeline.h"
#include <cmath>
#include <cstring>
#include <memory>

namespace hiface_linux_demo::rgbir {
SearchSession::SearchSession(Database& database, const RgbIrSettings& settings) : database_(database) {
    loadModels(session, HIFACE_LINUX_LOAD_FEATURE);
    HiFaceModelLoadReportV1 report{};
    report.struct_size = sizeof(report);
    check(hiface_linux_load_infrared_model_v1(session.handle, &report), "load infrared model");
    // The identity score must meet its threshold (0.80 by default), and the IR liveness check must pass.
    HiFaceSearchCameraConfigV1 config{sizeof(config), 0, 0, 1, settings.similarity,
        settings.interval_ms, settings.timeout_ms, settings.group.c_str(), nullptr, 0, settings.return_frame_jpeg, 0};
    return_frame_jpeg_ = settings.return_frame_jpeg;
    // The board starts with identity alignment in normalized coordinates.
    // Rigs with different fields of view may need their own calibration.
    HiFaceSearchInfraredConfigV1 infrared{sizeof(infrared), settings.ir_threshold, max_skew_ms, max_age_ms,
        {1, 0, 0, 0, 1, 0, 0, 0, 1}, .25f, 80};
    check(hiface_session_search_start_rgbir_v1(session.handle, &config, &infrared), "start RGB/IR search");
}

std::optional<Sample> SearchSession::process(const CameraFrame& rgb_frame, const CameraFrame& ir, const Pair& pair, int64_t now) {
    const auto rgb = rgb_frame.view();
    // The caller owns both inputs. Core may retain a bounded copy for a requested scene.
    constexpr uint64_t source_id = 1; // A SearchSession is bound to one opened pair of streams.
    HiFaceSearchInfraredFrameV1 infrared{sizeof(infrared), ir.gray.data(), ir.gray.size(),
        ir.width, ir.height, ir.width, source_id, pair.id, pair.rgb.sequence, pair.ir.sequence, pair.rgb.time, pair.ir.time};
    HiFaceSearchBatchHandle raw = nullptr;
    const auto status = hiface_session_search_prepare_rgbir_v1(session.handle, database_.handle,
        &rgb, &infrared, now, &raw);
    if (status == HIFACE_STATUS_FRAME_SKIPPED) return std::nullopt;
    check(status, "prepare RGB/IR search");
    std::unique_ptr<HiFaceSearchBatchOpaque, decltype(&hiface_search_batch_destroy_v1)>
        batch(raw, hiface_search_batch_destroy_v1);
    Sample preview;
    preview.search.struct_size = sizeof(preview.search);
    preview.infrared.struct_size = sizeof(preview.infrared);
    check(hiface_search_batch_read_v1(raw, &preview.search), "read RGB preview");
    check(hiface_search_batch_read_infrared_v1(raw, &preview.infrared), "read IR preview");
    require(preview.infrared.source_id == source_id && preview.infrared.pair_id == pair.id,
        "Core returned an IR preview for a different frame pair");
    check(hiface_search_batch_resolve_v1(raw, database_.handle), "resolve RGB/IR search");
    check(hiface_session_search_complete_v1(session.handle, raw), "complete RGB/IR search");
    Sample sample;
    sample.search.struct_size = sizeof(sample.search);
    sample.infrared.struct_size = sizeof(sample.infrared);
    check(hiface_search_batch_read_v1(raw, &sample.search), "read identity result");
    check(hiface_search_batch_read_infrared_v1(raw, &sample.infrared), "read infrared result");
    if (return_frame_jpeg_ && sample.search.end_reason != HIFACE_SEARCH_END_NONE)
        sample.frame_image = copySearchFrameImage(session.handle, raw, sample.search.frame_id);
    if (sample.search.frame_id != preview.search.frame_id) {
        require(sample.search.end_reason == HIFACE_SEARCH_END_TIMEOUT &&
            sample.search.frame_id < preview.search.frame_id && sample.infrared.source_id == source_id &&
            sample.infrared.pair_id > 0 && sample.infrared.pair_id < pair.id &&
            sample.infrared.input_status == HIFACE_SEARCH_IR_PASSED && sample.infrared.has_score,
            "Invalid timeout frame pair");
        sample.preview = std::make_shared<Sample>(std::move(preview));
    } else {
        require(sample.infrared.source_id == source_id && sample.infrared.pair_id == pair.id,
            "Core returned an IR result for a different frame pair");
    }
    return sample;
}

bool SearchSession::detectInfraredPresence(CameraFrame& ir) {
    // Static detection uses an isolated Core pipeline. Its result only drives lighting and standby.
    ir.expandInfraredRgba();
    const HiFaceDetectionRequestV1 request{sizeof(request), HIFACE_C_API_VERSION_V1, 1, 0};
    HiFaceFaceV1 face{};
    HiFaceFrameResultV1 result{sizeof(result), &face, 1, 0, 0, 0, 0};
    check(hiface_session_process_rgba_v1(session.handle, ir.rgba.data(), ir.rgba.size(),
        ir.width, ir.height, &request, &result), "detect IR face for illumination");
    return result.count != 0;
}

SearchFeedback searchFeedback(const Sample& sample) {
    const auto& result = sample.search;
    const auto& ir = sample.infrared;
    SearchFeedback feedback;
    auto& scores = feedback.scores;
    const bool passed = ir.input_status == HIFACE_SEARCH_IR_PASSED;
    const bool rejected = ir.input_status == HIFACE_SEARCH_IR_REJECTED;
    if ((passed || rejected) && ir.has_score && std::isfinite(ir.real_score) &&
            ir.real_score >= 0 && ir.real_score <= 1) scores.liveness = ir.real_score;
    if (rejected || result.end_reason == HIFACE_SEARCH_END_SPOOF_DETECTED) {
        feedback.rejected = true;
        feedback.guidance = "No match";
        return feedback;
    }
    // Never let an identity candidate or a generic match message outlive its paired IR verdict.
    if (passed && scores.liveness && result.face_count == 1 &&
            result.detected_count == 1 && ir.ir_detected_count == 1 && !sample.ir_only_face) {
        const auto& face = result.faces[0];
        if (face.has_similarity && std::isfinite(face.similarity) &&
                face.similarity >= 0 && face.similarity <= 1) {
            scores.similarity = face.similarity;
            if (face.threshold_passed && result.end_reason == HIFACE_SEARCH_END_MATCH_FOUND && face.face_id[0]) {
                scores.face_id.assign(face.face_id, strnlen(face.face_id, sizeof(face.face_id)));
            }
        }
    }
    if (result.end_reason && (result.end_reason != HIFACE_SEARCH_END_MATCH_FOUND || !scores.face_id.empty())) {
        feedback.guidance = cameraSearchStatus(result);
        return feedback;
    }
    switch (ir.input_status) {
        case HIFACE_SEARCH_IR_MULTIPLE_FACES: feedback.guidance = "One person at a time"; break;
        case HIFACE_SEARCH_IR_NO_FACE: feedback.guidance = "No face in IR view"; break;
        case HIFACE_SEARCH_IR_FACE_MISMATCH: feedback.guidance = "Move to the center"; break;
        case HIFACE_SEARCH_IR_FACE_TOO_SMALL: feedback.guidance = "Move closer"; break;
        case HIFACE_SEARCH_IR_WAITING_PAIR:
        case HIFACE_SEARCH_IR_STALE_PAIR: feedback.guidance = "Waiting for RGB/IR frames"; break;
        default:
            if (!result.end_reason && (result.progress != HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL ||
                    (ir.input_status == HIFACE_SEARCH_IR_NOT_EVALUATED && !ir.has_score && !sample.ir_only_face)))
                feedback.guidance = cameraSearchStatus(result);
            break;
    }
    return feedback;
}
}
