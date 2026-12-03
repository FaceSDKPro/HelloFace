#pragma once
#include "camera.h"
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
    int64_t stream_started_at = 0;
    // Produced pairs, overwritten unconsumed pairs, and pairs rejected as stale by the consumer.
    uint64_t paired = 0, replaced = 0, expired = 0;
    Stamp rgb{}, ir{};
};

// One complete pending pair exchanged by swaps, isolating inference-owned raw buffers from capture. The
// capture thread never waits for a Core call.
//
// 通过交换传递的一份完整待消费配对，将推理持有的原始缓冲与采集隔离，采集线程不等待 Core 调用。
class LatestPair {
public:
    explicit LatestPair(int64_t start) : progress_{start} {}
    void observe(Stamp rgb, Stamp ir);
    void publish(const Pair& stamp, RawCameraFrame& rgb, RawCameraFrame& ir, int64_t now);
    void fail(std::exception_ptr error);
    // Wait for the next analysis deadline in monotonic milliseconds and exchange only the latest
    // admissible owned pair. Stale pairs are discarded; capture-thread failures propagate to the
    // consumer.
    //
    // 按单调毫秒分析截止时间等待，仅交换最新有效且独立持有的配对；丢弃过期配对，并向消费者传播采集线程错误。
    bool waitTake(int64_t due, CapturedPair& output);
    CaptureProgress progress();
private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::exception_ptr error_;
    CapturedPair pair_;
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
    using Lighting = std::function<void(bool)>;
    Capture(Camera& rgb, Camera& ir, LatestPair& latest, Preview preview, Lighting lighting);
    ~Capture();
    // Preview may idle; infrared stays on for this capture worker's lifetime.
    void setSearchState(bool idle) {
        idle_.store(idle, std::memory_order_relaxed);
    }
private:
    std::atomic<bool> stop_{false};
    std::atomic<bool> idle_{false}; // Written by search, read by capture.
    std::thread worker_;
};
}
