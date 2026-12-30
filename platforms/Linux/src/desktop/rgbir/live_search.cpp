#include "live_search.h"
#include "ir_diagnostics.h"
#include "search_power.h"
#include <cstdio>
#include <sstream>

namespace hiface_linux_demo::rgbir {
namespace {
constexpr int64_t active_interval_ms = 100; // Dual-camera processing budget.
constexpr int64_t report_interval_ms = 2000;

// Bounded numeric latency ring computing a percentile from a copy without retaining camera samples.
//
// 通过副本计算分位数的有界数值耗时环，不保留相机采样。
struct TimingWindow {
    std::array<int64_t, 120> values{};
    size_t samples = 0, cursor = 0;
    void add(int64_t value) {
        values[cursor] = value;
        cursor = (cursor + 1) % values.size();
        samples = std::min(samples + 1, values.size());
    }
    std::string p95() const {
        if (!samples) return "-";
        auto sorted = values;
        std::sort(sorted.begin(), sorted.begin() + samples);
        return std::to_string(sorted[(samples * 95 + 99) / 100 - 1]);
    }
};
// Per-run numeric RGB/IR admission, freshness, decode, SDK, and scoring diagnostics; do not retain
// image/feature history here.
//
// 单轮 RGB/IR 接纳、时效、解码、SDK 及评分数值诊断，不在此保留图像/特征历史。
struct SearchStats {
    uint64_t accepted = 0, skipped = 0, decode_errors = 0, stale_after_decode = 0;
    uint64_t ir_passed = 0, ir_rejected = 0, ir_stale = 0;
    uint64_t rgb_faces = 0, ir_only_faces = 0, stale_results = 0;
    TimingWindow skew, age, decode, sdk, result_age;
    void report(const CaptureProgress& capture, bool idle, int64_t now) const {
        std::ostringstream line;
        line << "[RGB/IR] idle=" << idle << " paired=" << capture.paired << " replaced=" << capture.replaced
            << " expired=" << capture.expired << " accepted=" << accepted << " skipped=" << skipped
            << " decode_errors=" << decode_errors << " stale_after_decode=" << stale_after_decode
            << " stale_results=" << stale_results
            << " ir_passed=" << ir_passed << " ir_rejected=" << ir_rejected << " ir_stale=" << ir_stale
            << " rgb_faces=" << rgb_faces << " ir_only_faces=" << ir_only_faces
            << " rgb_frames=" << capture.rgb.sequence << " ir_frames=" << capture.ir.sequence
            << " rgb_gap_ms=" << (capture.rgb.time ? now - capture.rgb.time : -1)
            << " ir_gap_ms=" << (capture.ir.time ? now - capture.ir.time : -1)
            << " monotonic_ms=" << now
            << " | P95 ms skew=" << skew.p95() << " age=" << age.p95()
            << " decode=" << decode.p95() << " SDK=" << sdk.p95() << " result_age=" << result_age.p95() << '\n';
        std::fputs(line.str().c_str(), stderr);
    }
};

void openCamera(Camera& camera, const std::string& path, RgbIrCameraRole role, int rotation) {
    try {
        camera.openRgbIr(path, role, rotation);
    } catch (const DemoError& error) {
        throw CameraStreamError{std::string(role == RgbIrCameraRole::rgb ? "RGB camera: " : "IR camera: ") + error.message};
    }
}
}

void runSearch(const std::string& database, const RgbIrSettings& settings, CameraRotation rotation,
               const std::atomic<bool>& stopping, bool diagnostics, const SearchCallbacks& callbacks) {
    try {
        verifyRgbIrDevices(settings);
    } catch (const DemoError& error) {
        throw CameraStreamError{error.message};
    }
    Database gallery(database.c_str());
    SearchSession search(gallery, settings);
    Camera rgb, ir;
    const bool saved_rotation = rotation == CameraRotation::settings;
    openCamera(rgb, settings.rgb_device, RgbIrCameraRole::rgb, saved_rotation ? settings.rgb_rotation : -1);
    openCamera(ir, settings.ir_device, RgbIrCameraRole::infrared, saved_rotation ? settings.ir_rotation : -1);
    Camera::verifyDistinct(rgb, ir);
    if (callbacks.opened) callbacks.opened(rgb.description(), ir.description());
    const char* ir_diagnostics = std::getenv("HIFACE_IR_DIAGNOSTICS");
    const bool report_ir = ir_diagnostics && std::string_view(ir_diagnostics) == "1";
    if (report_ir) std::fputs("[IR-DIAG] enabled for this dual-camera search\n", stderr);
    const auto start = nowMs();
    LatestPair latest(start);
    SearchPowerPolicy power;
    SearchFreshness freshness(callbacks.interruption_grace_ms);
    std::mutex feedback_mutex;
    // Check both deadlines on the capture thread, even during slow inference. Never hold this
    // lock across decoding, SDK calls or preview conversion.
    Capture capture(rgb, ir, latest, callbacks.preview, callbacks.lighting, [&](int64_t now, int64_t pair_time) {
        if (callbacks.camera_service_paused && callbacks.camera_service_paused())
            throw CameraStreamError{"3A service restarting"};
        std::lock_guard<std::mutex> lock(feedback_mutex);
        if (!freshness.poll(now, pair_time)) return false;
        power.reset();
        if (callbacks.interrupted) callbacks.interrupted();
        return true;
    });
    CameraFrame rgb_frame, ir_frame;
    SearchStats stats;
    const auto idle = [&] {
        std::lock_guard<std::mutex> lock(feedback_mutex);
        return power.idle();
    };
    auto due = start, last_usable = start, next_report = start + report_interval_ms;
    int64_t interval = active_interval_ms;
    while (!stopping.load(std::memory_order_relaxed)) {
        const auto* available = latest.waitTake(due);
        const auto progress = latest.progress();
        const auto now = nowMs();
        if (stopping.load(std::memory_order_relaxed)) break;
        if (diagnostics && now >= next_report) {
            stats.report(progress, idle(), now);
            next_report = now + report_interval_ms;
        }
        if (now - progress.last_pair_at > pair_timeout_ms) {
            stats.report(progress, idle(), now);
            throw CameraStreamError{"No usable RGB/IR pair for 5 seconds"};
        }
        if (!available) {
            if (now - last_usable > pair_timeout_ms)
                throw CameraStreamError{"RGB/IR pairs expired before analysis"};
            continue;
        }
        const auto& pair = *available;
        try {
            Camera::decodeAnalysis(pair.rgb, rgb_frame);
            Camera::decodeAnalysis(pair.ir, ir_frame);
        } catch (const DemoError& error) {
            // A damaged frame is recoverable. Persistent decode failure is a
            // camera error and must never be displayed as an IR rejection.
            ++stats.decode_errors;
            if (nowMs() - last_usable > pair_timeout_ms)
                throw CameraStreamError{"Repeated RGB/IR decode failure: " + error.message};
            due = nowMs() + active_interval_ms;
            continue;
        }
        const auto submitted = nowMs();
        stats.decode.add(submitted - now);
        // A fresh pair can expire during decoding. Keep the original camera timestamps.
        const auto age = pair.stamp.age(submitted);
        if (age > max_age_ms) {
            ++stats.stale_after_decode;
            if (submitted - last_usable > pair_timeout_ms)
                throw CameraStreamError{"RGB/IR pairs keep expiring during frame preparation"};
            // Nothing reached the SDK. Take the next fresh pair without adding a throttle interval.
            continue;
        }
        last_usable = submitted;
        stats.age.add(age);
        stats.skew.add(pair.stamp.skew());
        auto sample = search.process(rgb_frame, ir_frame, pair.stamp, submitted);
        bool has_face = false;
        bool ir_only_face = false;
        if (sample) {
            if (diagnostics && stats.accepted == 0)
                std::fprintf(stderr, "[RGB/IR] SDK input: RGB=%dx%d IR=%dx%d\n",
                    rgb_frame.width, rgb_frame.height, ir_frame.width, ir_frame.height);
            ++stats.accepted;
            const auto& live = sample->live();
            const auto ir_status = live.infrared.input_status;
            stats.ir_passed += ir_status == HIFACE_SEARCH_IR_PASSED;
            stats.ir_rejected += ir_status == HIFACE_SEARCH_IR_REJECTED;
            stats.ir_stale += ir_status == HIFACE_SEARCH_IR_STALE_PAIR;
            const bool rgb_face = (callbacks.lighting ? live.search.detected_count : live.search.face_count) != 0;
            // The search may skip IR detection when RGB has no face. Probe to keep processing awake when only IR sees a face.
            ir_only_face = callbacks.lighting && !rgb_face &&
                (live.infrared.ir_detected_count != 0 || search.detectInfraredPresence(ir_frame));
            sample->ir_only_face = ir_only_face;
            has_face = rgb_face || ir_only_face;
            interval = has_face ? active_interval_ms : HIFACE_IDLE_FRAME_INTERVAL_MS;
        } else ++stats.skipped;
        stats.sdk.add(nowMs() - submitted);
        due = submitted + interval;
        if (!sample || stopping.load(std::memory_order_relaxed)) continue;
        latest.progress(); // Propagate capture failures before publishing a result.
        const auto frame_time = pair.stamp.captureTime();
        {
            std::lock_guard<std::mutex> lock(feedback_mutex);
            const auto completed_at = nowMs();
            if (!freshness.accept(frame_time, completed_at)) {
                ++stats.stale_results;
                continue;
            }
            stats.result_age.add(completed_at - frame_time);
            stats.rgb_faces += sample->live().search.detected_count != 0;
            stats.ir_only_faces += ir_only_face;
            power.observe(frame_time, has_face);
            capture.setSearchState(power);
            if (callbacks.sample) callbacks.sample(*sample, power.idle());
        }
        if (report_ir && (sample->live().infrared.has_score || sample->search.end_reason != HIFACE_SEARCH_END_NONE))
            reportIrDiagnostic(stderr, pair.ir, ir_frame, sample->live().infrared, sample->search.end_reason,
                settings.ir_threshold);
    }
    if (diagnostics) stats.report(latest.progress(), idle(), nowMs());
}
}
