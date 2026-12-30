#include "demo_service.h"
#include "data_exchange.h"
#include "enrollment_draft.h"
#include "workflow_state.h"
#include "search_overlay.h"
#ifdef _WIN32
#include "win_util.h"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <fstream>
#include <limits>

namespace hiface_demo {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
// Own only this self-test's isolated temporary directory and remove its tree when the test scope ends.
//
// 仅持有本次自测的隔离临时目录，并在测试作用域结束时清理目录树。
struct TemporaryDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path()
        / std::filesystem::u8path("HiFace Windows 测试 " + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TemporaryDirectory() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};
}
void runSelfTest() {
    {
        HiFaceFlowResultV1 result{};
        result.outcome = HIFACE_FLOW_OUTCOME_PASSED;
        result.flags = HIFACE_FLOW_RESULT_HAS_SIMILARITY | HIFACE_FLOW_RESULT_HAS_LIVENESS;
        result.similarity = .875f;
        auto summary = recognitionResultText(result, true, "person-001");
        require(summary.title == u8"验证通过" && summary.reference_id == "person-001" &&
                summary.similarity == "87.50%" && summary.liveness == "0.0000",
            "Use Android verification fields and preserve real zero liveness scores");
        result.outcome = HIFACE_FLOW_OUTCOME_NOT_MATCHED;
        result.flags = 0;
        summary = recognitionResultText(result, true, "person-001");
        require(summary.title == u8"验证未通过" && summary.similarity == u8"—" && summary.liveness.empty(),
            "An absent Android verification similarity uses a dash; absent liveness has no row");
        result.outcome = HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT;
        result.flags = HIFACE_FLOW_RESULT_HAS_SIMILARITY;
        summary = recognitionResultText(result, false, "person-001");
        require(summary.reason.find(u8"最终采样未完成") != std::string::npos && summary.reference_id.empty() &&
                summary.similarity.empty() && summary.liveness.empty(),
            "Standalone liveness must show the terminal reason without identity fields or invented scores");
        for (const auto outcome : {HIFACE_FLOW_OUTCOME_SPOOF_DETECTED, HIFACE_FLOW_OUTCOME_NO_FACE_TIMEOUT,
                HIFACE_FLOW_OUTCOME_FACE_LOST, HIFACE_FLOW_OUTCOME_MULTIPLE_FACES, HIFACE_FLOW_OUTCOME_ACTION_TIMEOUT,
                HIFACE_FLOW_OUTCOME_FINAL_CAPTURE_TIMEOUT}) {
            result.outcome = outcome;
            const auto verification = recognitionResultText(result,true,"reference");
            require(verification.title==u8"验证未通过" && !verification.reason.empty() && verification.reference_id=="reference",
                "Every verification rejection must retain its mode, Face ID and specific reason");
        }
        HiFaceFaceV1 face{}; face.confidence=.91f;
        require(detectionLabel(face)=="91%","Detection without a valid pose must not invent zero angles");
        require(!isFrontal(face), "A missing pose disables the shutter");
        face.pose_valid=1; face.confidence=.985f; face.pitch=19.9f; face.yaw=-12.5f; face.roll=-.2f;
        require(detectionLabel(face)=="99%, P: 20, Y: -13, R: 0" && isFrontal(face),
                "Rounded overlay values must not change the shutter decision");
        face.confidence=.91f; face.pitch=12.2f; face.yaw=-23.1f; face.roll=4.7f;
        require(detectionLabel(face)=="91%, P: 12, Y: -23, R: 5","Detection must display the SDK's unmirrored pose angles");
        require(!isFrontal(face), "Yaw outside the limit disables the shutter");
        face.yaw=-19.9f;
        require(isFrontal(face), "All angles strictly within 20 degrees enable the shutter");
        face.roll=20;
        require(!isFrontal(face), "The limit is exclusive");
        face.roll=0; face.pitch=-20;
        require(!isFrontal(face), "The negative limit is exclusive");
        face.pitch=std::numeric_limits<float>::quiet_NaN();
        require(!isFrontal(face), "Invalid pose disables the shutter");
        require(detectionLabel(face)=="91%","Invalid pose coordinates must not reach the UI");
    }
    {
        Update update; update.searching = true;
        HiFaceSearchCameraFaceV1 face{};
        face.has_similarity = face.threshold_passed = 1; face.similarity = .9f;
        std::copy_n("person-001", 11, face.face_id);
        update.faces = {face};
        update.search_progress = HIFACE_SEARCH_STAGE_SEARCHING;
        require(searchStatusText(update, true).empty() && !searchStatusText(update).empty() &&
                searchFaceText(update, face, true).empty(),
            "M:N must suppress transient progress in both the result caption and the face overlay");
        update.search_progress = HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL;
        require(searchStatusText(update, true) == u8"搜索成功" && searchFaceText(update, face, true).empty(),
            "Interval guidance must not label individual M:N candidates");
        require(!searchFaceAccepted(update, face), "A candidate must not be presented as a confirmed identity");
        require(bestSearchMatchCaption(update, true).empty(), "Pending samples must not enter the result caption");
        require(bestSearchScoreCaption(update, true).empty(), "Pending samples must not enter diagnostic captions");
        update.matched = true; update.end_reason = HIFACE_SEARCH_END_MATCH_FOUND;
        require(searchFaceAccepted(update, face) && searchFaceText(update, face, true).find("person-001") != std::string::npos,
            "A completed match must identify the accepted person");
        update.faces.push_back(face); update.faces.back().threshold_passed = 0;
        require(!searchFaceAccepted(update, update.faces.back()) && searchStatusText(update).find("1 / 2") != std::string::npos,
            "M:N must report per-face acceptance, not mark every detected face matched");
        auto best = face;
        std::fill(std::begin(best.face_id), std::end(best.face_id), '\0');
        std::copy_n("best-person", 11, best.face_id); best.similarity = .95f;
        update.faces.push_back(best); update.has_liveness = true; update.liveness_score = .98f;
        require(bestSearchMatchCaption(update, true) == "best-person=0.95, Liveness=0.98",
            "Caption must select the highest confirmed match and keep both scores together");
        SearchOverlay overlay;overlay.observe(update,1,100,640,480);
        require(overlay.caption(true,true)=="best-person=0.95, Liveness=0.98",
            "Retained caption must use one confirmed person's own scores");
        overlay.expire(1100);
        require(overlay.caption(true,true).empty(),"Expired display scores must disappear from the copyable caption too");
        require(bestSearchMatchCaption(update, false) == "best-person=0.95",
            "Disabled liveness must not appear in the result caption");
        update.liveness_score = 0;
        require(bestSearchMatchCaption(update, true) == "best-person=0.95, Liveness=0.00",
            "A real zero liveness score must not disappear");
        update.end_reason = HIFACE_SEARCH_END_SPOOF_DETECTED;
        require(bestSearchMatchCaption(update, true).empty(), "Spoof rejection must not display a matched caption");
        require(bestSearchScoreCaption(update, true) == u8"MaxSim=—, Liveness=0.00" &&
                bestSearchScoreCaption(update, true, true) == u8"最相似=—, Liveness=0.00",
            "Rejected scores must use the localized diagnostic label without a candidate ID");
        require(!searchFaceAccepted(update, face) && searchFaceText(update, face).find(u8"不确认身份") != std::string::npos,
            "Liveness rejection must suppress identity confirmation despite a high similarity");
        update.faces.resize(1);
        update.faces[0].has_similarity = update.faces[0].threshold_passed = 0;
        update.faces[0].face_id[0] = 0;
        overlay.observe(update,2,1200,640,480);
        require(overlay.caption(true,false)==u8"MaxSim=—, Liveness=0.00" && overlay.caption(false,false).empty(),
            "Liveness rejection without a lookup must retain the live score alone");
        update = {}; update.searching = true; update.search_progress = HIFACE_SEARCH_STAGE_EMPTY_GALLERY;
        require(searchStatusText(update).find(u8"范围") != std::string::npos, "Empty scoped gallery must explain the active range");
        update.search_progress = HIFACE_SEARCH_STAGE_FACE_TOO_LARGE;
        require(searchStatusText(update).find(u8"远一点") != std::string::npos, "Large faces must prompt a step back");
        update.search_progress = HIFACE_SEARCH_STAGE_FACE_TOO_SMALL;
        require(searchStatusText(update, true).find(u8"靠近") != std::string::npos, "Small-face progress must give actionable guidance");
        update.paused = true;
        require(bestSearchScoreCaption(update, true).empty(), "Paused search must clear diagnostic captions");
        require(searchStatusText(update).find(u8"暂停") != std::string::npos, "Paused search must not claim continued recognition");
        const auto capture = flowConfig(FlowOptions{});
        require(capture.capture.output == HIFACE_CAPTURE_BOTH && capture.capture.min_sharpness == 2,
                "Default enrollment must check sharpness and request both outputs");
    }
    TemporaryDirectory temporary;
    const auto database = temporary.path / std::filesystem::u8path("人脸库.db");
    Feature feature{};
    {
        DemoService sdk(database);
        sdk.loadAllModels();
        require(sdk.count() == 0, "Expected empty new gallery");
        Image blank{112, 112, std::vector<uint8_t>(112 * 112 * 4, 128)};
        require(sdk.detect(blank).empty(), "Expected no face in blank image");
        const auto image_search = sdk.searchImage(blank);
        require(image_search && image_search->faces.empty() && image_search->matched == 0 && image_search->empty_library,
            "Empty image search must not fabricate faces or matches");
        require(!sdk.searchImage(blank, [] { return false; }), "Cancelled image search must not return a stale result");
        sdk.releaseMemory();
        require(sdk.searchImage(blank)->faces.empty(), "Released image search cache must rebuild without closing models");
        bool no_face = false;
        try { sdk.capture(blank); }
        catch (const SdkError& error) { no_face = error.status == HIFACE_STATUS_IMAGE_NO_FACE; }
        require(no_face, "Blank capture must report IMAGE_NO_FACE");
        no_face = false;
        try { sdk.captureEnrollmentImage(blank); }
        catch (const SdkError& error) { no_face = error.status == HIFACE_STATUS_IMAGE_NO_FACE; }
        require(no_face && sdk.count() == 0, "Photo enrollment must reject no-face images without creating a person");
        std::vector<uint8_t> pixels(112 * 112 * 3);
        uint32_t state = 17;
        for (auto& value : pixels) { state = state * 1664525u + 1013904223u; value = state >> 24; }
        const float points[] = {38.2946f, 51.6963f, 73.5318f, 51.5014f,
            56.0252f, 71.7366f, 41.5493f, 92.3655f, 70.7299f, 92.2041f};
        check(hiface_session_extract_feature_v1(sdk.nativeHandle(), pixels.data(), pixels.size(),
            112, 112, HIFACE_IMAGE_RGB, points, 10, feature.data(), feature.size()), "extract synthetic feature");
        double norm = 0;
        for (float value : feature) { require(std::isfinite(value), "Nonfinite feature"); norm += double(value) * value; }
        require(std::abs(norm - 1) < 1e-5, "Feature must be normalized");
#ifdef _WIN32
        // GUI import/export and CLI share the same bounded reader and atomic writer.
        const auto file = temporary.path / std::filesystem::u8path("参考 文件.hf1");
        const auto raw = encodeFeature(feature);
        writeFeatureFile(file, raw);
        require(readFeatureFile(file) == raw, "HF1 file roundtrip failed");
        bool rejected = false;
        try { writeFeatureFile(file, "invalid"); } catch (const std::exception&) { rejected = true; }
        require(rejected && readFeatureFile(file) == raw, "Rejected export must retain the original HF1 file");
        { std::ofstream output(file, std::ios::binary); output << "\xef\xbb\xbf" << raw << " \r\n"; }
        require(readFeatureFile(file) == raw, "HF1 reader must accept BOM and trailing whitespace");
        { std::ofstream output(file, std::ios::binary); output << std::string(HIFACE_FEATURE_TEXT_LENGTH + 17, 'x'); }
        rejected = false;
        try { (void)readFeatureFile(file); } catch (const std::exception&) { rejected = true; }
        require(rejected, "Oversized HF1 input must be rejected");
#endif
        sdk.saveFeature(u8"测试人员_001", feature);
        sdk.saveFeature(u8"测试人员_001", feature);
        require(sdk.count() == 1, "Saving the same ID twice must keep one record");
        CameraFrame camera{112, 112, HIFACE_YUV_RANGE_VIDEO, HIFACE_YUV_MATRIX_BT601,
            std::vector<uint8_t>(112 * 112 * 3 / 2, 128)};
        require(sdk.process(camera).faces.empty(), "Expected no face in synthetic NV12");
        sdk.startFlow(FlowOptions{});
        require(sdk.flowActive(), "Guided enrollment did not start");
        require(sdk.process(camera).flow_active, "No-face frame should keep guided capture active");
        sdk.cancelFlow(); sdk.cancelFlow();
        require(!sdk.flowActive() && sdk.count() == 1, "Cancellation must not insert a person");
        sdk.startFlow(FlowOptions{});
        require(!sdk.process(camera, [] { return false; }).flow_active && sdk.count() == 1,
            "Closed request must release enrollment admission without writing a person");
        sdk.setLiveness(true); sdk.process(camera); sdk.setLiveness(false);
        auto capture_config = flowConfig(FlowOptions{});
        FlowOptions one_second_capture;
        one_second_capture.frontal_hold_ms = kCaptureHoldMs;
        require(flowConfig(one_second_capture).frontal_hold_ms == 1000,
            "Demo capture must be able to require a full one-second stable hold");
        one_second_capture.frontal_hold_ms = -1;
        bool negative_hold = false;
        try { (void)flowConfig(one_second_capture); } catch (const std::exception&) { negative_hold = true; }
        require(negative_hold, "Negative explicit capture holds must fail before starting a flow");
        require(capture_config.frontal_hold_ms == HIFACE_CAPTURE_FRONTAL_HOLD_MS && capture_config.final_capture_timeout_ms == 0
            && capture_config.face_acquisition_timeout_ms == 0 && capture_config.action_count == 0, "Capture defaults drifted from Android");
        FlowOptions flow; flow.kind = FlowKind::Liveness;
        require(flowConfig(flow).mode == HIFACE_FLOW_ACTION_LIVENESS && flowConfig(flow).final_capture_timeout_ms == 4000,
            "Zero-action liveness must retain the Core silent-liveness final stage");
        sdk.useSearch(false); sdk.configureDetection(10, true);
        sdk.startFlow(flow); require(sdk.process(camera).flow_active, "Silent liveness must accept camera frames"); sdk.cancelFlow();
        flow.actions = {HIFACE_ACTION_BLINK, HIFACE_ACTION_BLINK, HIFACE_ACTION_NOD_HEAD, HIFACE_ACTION_MOUTH_OPEN};
        sdk.startFlow(flow); sdk.process(camera); sdk.cancelFlow();
        flow.kind = FlowKind::Verification; flow.reference = encodeFeature(feature);
        const auto authentication = flowConfig(flow, &feature);
        require(authentication.mode == HIFACE_FLOW_FACE_AUTHENTICATION && authentication.final_capture_timeout_ms == 4000,
            "Verification with passive liveness must use the four-second window");
        sdk.startFlow(flow); sdk.process(camera); sdk.cancelFlow();
        flow.silent_liveness = false;
        const auto verification = flowConfig(flow, &feature);
        require(verification.mode == HIFACE_FLOW_FACE_VERIFICATION && verification.final_capture_timeout_ms == 4000,
            "Verification without passive liveness must use the four-second window");
        sdk.startFlow(flow); require(!sdk.process(camera, [] { return false; }).flow_active, "Cancelled verification stayed active");
        bool invalid = false;
        flow.actions.push_back(HIFACE_ACTION_BLINK);
        try { sdk.startFlow(flow); } catch (const std::exception&) { invalid = true; }
        require(invalid && !sdk.flowActive(), "More than four actions must fail before acquiring the flow slot");
        SearchOptions search; search.multi_face = true;
        invalid = false; try { sdk.configureSearch(search); } catch (const std::exception&) { invalid = true; }
        require(invalid, "M:N with liveness must be rejected");
        search.liveness = false; search.max_faces = 5;
        sdk.configureSearch(search); sdk.useSearch(true); sdk.pauseSearch(true); sdk.process(camera);
        sdk.pauseSearch(false); sdk.process(camera);
        require(sdk.count() == 1, "Flow switches and pause/resume changed gallery records");
    }
    // Open a new Session/connection against the on-disk, Unicode path. This
    // exercises the persistence contract used by the camera Demo after restart.
    //
    // 对磁盘上的 Unicode 路径重新打开 Session 和连接，验证相机 Demo 重启后使用的持久化契约。
    {
        DemoService reopened(database);
        const auto matches = reopened.query(feature);
        require(reopened.count() == 1 && matches.size() == 1 && matches[0].first == u8"测试人员_001"
            && matches[0].second > .999f, "Persisted HF1 self-match failed");
    }
    {
        const auto path = temporary.path / "references.db";
        const auto raw = encodeFeature(feature);
        Gallery(path).save({{"alice", "", "", raw, 1}, {"bob", "", "", raw, 2}});
        CapturedReferences references(path);
        references.save("zach", raw);
        references.save("alice", raw);
        require(references.ids() == std::vector<std::string>{"zach", "bob", "alice"},
            "New references must appear first and replacements must keep their position");
    }
    {
        Gallery gallery(temporary.path / std::filesystem::u8path("管理库.db"));
        const auto raw = encodeFeature(feature);
        require(compareFeatureText(raw, raw) > .999f, "HF1 comparison must use the shared Q7 decoder and cosine");
        gallery.save({{u8"人员😀", "group_A", "tag", raw, 100}});
        require(gallery.get(u8"人员😀").feature == raw, "Gallery must return the original HF1 text");
        gallery.save({{u8"人员😀", "first", "", raw, 200}, {u8"人员😀", "last", "tag", raw, 100}});
        require(gallery.count() == 1 && gallery.get(u8"人员😀").group == "last", "Last matching input must win");
        gallery.updateMetadata(u8"人员😀", "group_B", "");
        require(gallery.count("group_A") == 0 && gallery.count("group_B") == 1 && gallery.get(u8"人员😀").tag.empty(), "Metadata filter/clear mismatch");
        const auto interchange = temporary.path / std::filesystem::u8path("Android 互通.json");
        require(exportDataset(gallery, interchange) == 1, "Feature export count mismatch");
        Gallery imported(temporary.path / "imported.db");
        const auto imported_result = importDataset(imported, interchange);
        require(imported_result.saved == 1 && imported.get(u8"人员😀").feature == raw, "JSON roundtrip must preserve raw HF1");
        const auto fixture = temporary.path / "fixture.json";
        auto write = [&](const std::string& body) { std::ofstream file(fixture, std::ios::binary); file << body; };
        const std::string prefix = std::string("{\"schemaVersion\":1,\"featureFormat\":\"HF1\",\"featureSpaceId\":\"") + HIFACE_FEATURE_SPACE_ID + "\",\"entryCount\":";
        write(prefix + "1,\"entries\":[{\"faceId\":\"\\u6d4b\\u8bd5\\ud83d\\ude00\",\"feature\":\"" + raw + "\",\"group\":\"quoted\\\"group\",\"updateTimeMillis\":200}]}");
        const auto escaped_result = importDataset(imported, fixture);
        require(escaped_result.saved == 1 && escaped_result.failed == 0 && imported.get(u8"测试😀").group == "quoted\"group", "Escaped Unicode import failed");
        require(imported.list(1, 1).size() == 1 && imported.list(0, 1, "", "", false, true)[0].id == u8"人员😀", "Pagination/recent order mismatch");
        write("{\"schemaVersion\":1,\"featureFormat\":\"HF1\",\"featureSpaceId\":\"wrong-space\",\"entryCount\":0,\"entries\":[]}");
        bool rejected = false; try { importDataset(imported, fixture); } catch (const std::exception&) { rejected = true; }
        require(rejected && imported.count() == 2, "Wrong feature space must fail without changing records");
        write("{\"schemaVersion\":1,\"schemaVersion\":1}");
        rejected = false; try { importDataset(imported, fixture); } catch (const std::exception&) { rejected = true; }
        require(rejected && imported.count() == 2, "Duplicate JSON keys must be rejected");
        std::ofstream large(fixture, std::ios::binary); large << prefix << "1002,\"entries\":[";
        for (int i = 0; i < 1002; ++i) {
            if (i) large << ',';
            large << "{\"faceId\":\"batch-" << i << "\",\"feature\":\"" << raw << "\"}";
        }
        large << "]}"; large.close();
        const auto stopped = importDataset(imported, fixture, [](const ImportProgress& progress) { return progress.processed < 1001; });
        require(stopped.stopped && stopped.saved == 1001 && imported.count() == 1003, "Stopped import must preserve completed rows across batch boundaries");
        require(imported.remove(u8"人员😀") == 1 && imported.remove(u8"人员😀") == 0, "Idempotent deletion mismatch");
        imported.releaseMemory(); require(imported.get(u8"测试😀").feature == raw, "Cache release changed persisted feature");
    }
    {
        Gallery gallery(temporary.path / "confirmed-enrollment.db");
        EnrollmentDraft draft;
        FlowResult result; result.feature = encodeFeature(feature);
        result.preview = {2, 2, std::vector<uint8_t>(16, 128)};
        result.metadata.outcome = HIFACE_FLOW_OUTCOME_SPOOF_DETECTED;
        bool rejected = false; try { draft.stage(result); } catch (const std::exception&) { rejected = true; }
        require(rejected && !draft.pending() && gallery.count() == 0, "Rejected capture must not admit enrollment");
        result.metadata.outcome = HIFACE_FLOW_OUTCOME_PASSED; draft.stage(result);
        require(draft.pending() && gallery.count() == 0, "A capture must wait for explicit confirmation");
        rejected = false; try { draft.save(gallery, " ", "", ""); } catch (const std::exception&) { rejected = true; }
        require(rejected && draft.pending() && gallery.count() == 0, "Invalid ID must retain the draft without writing");
        for (const auto& id : {std::string(1025, 'x'), std::string("bad\0id", 6)}) {
            rejected = false; try { draft.save(gallery, id, "", ""); } catch (const std::exception&) { rejected = true; }
            require(rejected && draft.pending() && gallery.count() == 0, "Invalid metadata must preserve the editable capture and not write");
        }
        draft.save(gallery, "confirmed", "group", "tag");
        require(!draft.pending() && gallery.count() == 1 && gallery.get("confirmed").group == "group", "Confirmation must save exactly once");
        draft.stage(result);
        draft.save(gallery, "confirmed", "other", "");
        require(!draft.pending() && gallery.count() == 1 && gallery.get("confirmed").group == "other",
            "Saving the same ID must update the person and consume the draft");
        draft.stage(result);
        draft.save(gallery, u8"修正后的人员", u8"中文分组", u8"标签");
        require(!draft.pending() && gallery.count() == 2 && gallery.get(u8"修正后的人员").tag == u8"标签",
            "Saving a new Unicode ID must preserve its tag");
        draft.stage(result);
        draft.clear(); require(!draft.pending() && gallery.count() == 2, "Cancel or leave must discard the unsaved capture");
        rejected = false; try { draft.save(gallery, "never-captured", "", ""); } catch (const std::exception&) { rejected = true; }
        require(rejected && gallery.count() == 2, "An empty draft must never be committed");
        CaptureResult photo; photo.text = result.feature; photo.preview = result.preview;
        draft.stage(photo); require(draft.pending() && gallery.count() == 2, "Photo enrollment must also wait for confirmation");
        draft.clear();
    }
    std::cout << "Self-test passed: explicit enrollment confirmation/cancel/same-ID updates, five real CPU models, RGBA/NV12, guided-capture cancellation, "
        "four-action/silent liveness and verification modes, M:N settings/pause/resume, HF1, duplicate rollback, "
        "Unicode gallery persistence, gallery CRUD/filter/page and Android JSON interchange/cancel. Synthetic pixels only.\n";
}
void runDatasetSelfTest(const std::filesystem::path& dataset) {
    TemporaryDirectory temporary;
    Gallery gallery(temporary.path / "android-dataset.db");
    const auto result = importDataset(gallery, dataset);
    require(result.saved == 10000 && result.failed == 0 && gallery.count() == 10000, "Android 10000-entry feature import failed");
    const auto first = gallery.get("0");
    require(first.group == "group_test", "Android dataset metadata differs");
    const auto exported = temporary.path / "roundtrip.json";
    require(exportDataset(gallery, exported) == 10000, "Android dataset export count differs");
    Gallery reopened(temporary.path / "roundtrip.db");
    require(importDataset(reopened, exported).saved == 10000 && reopened.get("0").feature == first.feature,
        "Android dataset raw HF1 roundtrip failed");
    std::cout << "Android dataset self-test passed: 10000 HF1 entries, metadata and raw-text roundtrip.\n";
}
}
