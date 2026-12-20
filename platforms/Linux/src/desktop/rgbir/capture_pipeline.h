#pragma once
#include "camera.h"
#include "search_power.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace hiface_linux_demo::rgbir {
// Monotonic milliseconds for pairing skew, admissible age, stream-gap detection, and transport timeout.
constexpr int64_t max_skew_ms = 50, max_age_ms = 150, pair_gap_ms = 500, pair_timeout_ms = 5000;

// Camera-stream failure category used to distinguish reopen/reconnect handling from SDK or
// data-operation errors.
//
// 相机流失败类别，用于将重开/重连处理与 SDK、数据操作错误区分。
struct CameraStreamError : DemoError {
    using DemoError::DemoError;
};

int64_t nowMs();

// V4L2 monotonic timestamp in milliseconds paired with a local sequence; sequence zero means no usable
// sample.
//
// 与本地序号配对的 V4L2 单调毫秒时间，序号为零表示无可用采样。
struct Stamp {
    // Sequence zero means no usable frame; time is the V4L2 CLOCK_MONOTONIC timestamp in milliseconds.
    uint64_t sequence = 0;
    int64_t time = 0;
};
// One RGB/IR stamp pair with a unique pair ID; age uses the older sample and skew measures timestamp
// separation.
//
// 具有唯一配对 ID 的 RGB/IR 时间标记对；时效取较旧采样，偏差表示时间间隔。
struct Pair {
    uint64_t id = 0;
    Stamp rgb, ir;
    int64_t captureTime() const { return std::min(rgb.time, ir.time); }
    int64_t age(int64_t now) const { return now - captureTime(); }
    int64_t skew() const { return std::abs(rgb.time - ir.time); }
};
// Owned raw frame with one consumable pending stamp and the last accepted timestamp retained across
// consumption.
//
// 持有原始帧、一次可消费待配对标记及跨消费保留的最近接纳时间。
struct Slot {
    RawCameraFrame frame;
    // pending is eligible for one pair; last remembers the latest accepted timestamp across consumption.
    Stamp pending, last;
    void received(int64_t now);
};

// Latest-stamp pairing policy consuming eligible RGB/IR stamps together while expiring old unmatched
// input independently.
//
// 同时消费符合条件 RGB/IR 标记、并独立淘汰过旧未匹配输入的最新时间配对策略。
class Pairing {
public:
    Slot rgb, ir;
    // Consume a currently admissible pair once, checking age/skew against the shared monotonic clock.
    // Expire unmatched stale stamps without turning an old sample into a new pair.
    //
    // 按共用单调时钟检查时效/偏差，并仅消费一次当前有效配对；过旧未匹配标记会过期，不把旧采样复用成新配对。
    std::optional<Pair> take(int64_t now);
private:
    static void expire(Stamp& stamp, int64_t now);
    uint64_t pair_id_ = 0;
};

// Owned RGB/IR raw payloads and their shared pairing metadata, safe beyond driver-buffer requeue.
//
// 独立持有的 RGB/IR 原始负载及共用配对资料，驱动缓冲归还后仍有效。
struct CapturedPair {
    Pair stamp;
    RawCameraFrame rgb, ir;
};
// Numeric stream/pair freshness and produced/replaced/expired pair counts for capture health and
// diagnostics.
//
// 用于采集健康与诊断的流/配对时效及生成、替换、过期配对数。
struct CaptureProgress {
    int64_t last_pair_at;
    // Produced pairs, overwritten unconsumed pairs, and pairs rejected as stale by the consumer.
    uint64_t paired = 0, replaced = 0, expired = 0;
    Stamp rgb{}, ir{};
};

// Raw pairs can keep arriving even when decoding fails or the SDK stops completing detections.
// Track both deadlines so a live preview cannot retain an old identity or keep the white light on.
class SearchFreshness {
public:
    explicit SearchFreshness(int64_t grace_ms) : grace_ms_(grace_ms) {}
    bool poll(int64_t now, int64_t pair_time) {
        const bool gap = last_pair_ && now - last_pair_ >= grace_ms_;
        const bool expired = result_time_ && now - result_time_ >= kSearchLightFreshnessMs;
        // Treat either deadline as one interruption. In-flight work from before the
        // interruption cannot restore a cleared match, even if raw capture stayed live.
        if (gap || expired) last_pair_ = result_time_ = 0;
        if (pair_time) {
            if (!last_pair_) stream_start_ = pair_time;
            last_pair_ = now;
        }
        return gap || expired;
    }
    bool accept(int64_t frame_time, int64_t now) {
        if (!last_pair_ || frame_time < stream_start_ || now - last_pair_ > max_age_ms ||
                now < frame_time || now - frame_time >= kSearchLightFreshnessMs) return false;
        result_time_ = frame_time;
        return true;
    }
private:
    int64_t grace_ms_, last_pair_ = 0, stream_start_ = 0, result_time_ = 0;
};

// Single producer, single consumer. One slot can be read by inference while capture replaces the
// other. Preview and inference can read the same published slot concurrently.
//
// 单生产者、单消费者。推理读取一个槽时采集只改写另一个槽。预览和推理可同时读取同一已发布帧对。
class LatestPair {
public:
    explicit LatestPair(int64_t start) : progress_{start} {}
    void observe(Stamp rgb, Stamp ir);
    // The producer's preview borrows this slot until its next publish.
    const CapturedPair& publish(const Pair& stamp, RawCameraFrame& rgb, RawCameraFrame& ir, int64_t now);
    void fail(std::exception_ptr error);
    // The consumer borrows the latest admissible pair until its next successful take.
    const CapturedPair* waitTake(int64_t due);
    CaptureProgress progress();
private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::exception_ptr error_;
    CapturedPair slots_[2];
    unsigned writable_ = 0;
    CaptureProgress progress_;
    bool ready_ = false;
};

// Capture-thread lifetime borrowing two opened cameras and a latest-pair exchange. Join on destruction
// before reusing them; IR remains active for this capture lifetime even when preview/search cadence
// idles.
//
// 借用两路已打开相机及最新配对交换区的采集线程生命周期；析构等待后才可复用，预览/搜索节奏待机时 IR 仍在该采集生命周期保持开启。
class Capture {
public:
    using Preview = std::function<void(const RawCameraFrame&, const RawCameraFrame&)>;
    using Lighting = std::function<void(bool infrared_on, bool white_on)>;
    // A zero pair_time means no pair this poll. Return true on an interruption to wake preview.
    using Poll = std::function<bool(int64_t now, int64_t pair_time)>;
    Capture(Camera& rgb, Camera& ir, LatestPair& latest, Preview preview, Lighting lighting, Poll poll = {});
    ~Capture();
    // The RGB policy controls white illumination. Infrared stays on throughout capture.
    void setSearchState(const SearchPowerPolicy& power) {
        state_.store({power.idle(), power.lightOn()}, std::memory_order_relaxed);
    }
private:
    struct SearchState { bool idle, white_on; };
    std::atomic<bool> stop_{false};
    std::atomic<SearchState> state_{{false, false}};
    std::thread worker_;
};
}
