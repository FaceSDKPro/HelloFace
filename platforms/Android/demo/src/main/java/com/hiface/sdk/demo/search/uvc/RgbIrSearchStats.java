package com.hiface.sdk.demo.search.uvc;

import com.hiface.sdk.search.InfraredSearchInfo;
import java.util.Arrays;

/**
 * Bounded numeric RGB/IR statistics: UVC-pairs records delivery, and main-thread processing adds IR
 * results and reads snapshots. No camera image history is retained.
 *
 * 有界 RGB/IR 数值统计；UVC-pairs 记录交付，主线程补充 IR 结果并读取快照，不保存相机图像历史。
 */
final class RgbIrSearchStats {
    /**
     * Input-admission outcome used for diagnostic counters, distinct from SDK identity or liveness
     * outcomes.
     *
     * 用于诊断计数的输入接纳结果，与 SDK 身份或活体终态不同。
     */
    enum Outcome {ACCEPTED, SKIPPED, ERROR, IDLE_SKIPPED}

    static final int WINDOW = 120;
    private final Samples skew = new Samples(), age = new Samples(), sdkDuration = new Samples();
    private long epoch, startedNanos, pairs, accepted, skipped, errors, idleSkipped;
    private long scored, unavailable;
    private boolean active;
    private InfraredSearchInfo latest;

    synchronized void start(long epoch, long nowNanos) {
        this.epoch = epoch;
        startedNanos = nowNanos;
        active = true;
        pairs = accepted = skipped = errors = idleSkipped = scored = unavailable = 0;
        latest = null;
        skew.clear();
        age.clear();
        sdkDuration.clear();
    }

    synchronized void stop(long epoch) {
        if (this.epoch == epoch) {
            active = false;
        }
    }

    // Called only while holding this monitor; old sessions cannot update new statistics.
    private boolean accepts(long epoch) {
        return active && this.epoch == epoch;
    }

    synchronized void pair(long epoch, long rgbNanos, long irNanos, long nowNanos, long durationNanos,
            Outcome outcome) {
        if (!accepts(epoch)) {
            return;
        }
        ++pairs;
        // Arrival/submission share a monotonic clock; exclude invalid timestamps from latency statistics.
        if (rgbNanos >= 0 && irNanos >= 0 && nowNanos >= rgbNanos && nowNanos >= irNanos) {
            skew.add(Math.abs(rgbNanos - irNanos) / 1e6);
            age.add((nowNanos - Math.min(rgbNanos, irNanos)) / 1e6);
        }
        if (durationNanos >= 0) {
            sdkDuration.add(durationNanos / 1e6);
        }
        switch (outcome) {
            case ACCEPTED:
                ++accepted;
                break;
            case SKIPPED:
                ++skipped;
                break;
            case ERROR:
                ++errors;
                break;
            case IDLE_SKIPPED:
                ++idleSkipped;
                break;
        }
    }

    synchronized void core(long epoch, InfraredSearchInfo info) {
        if (!accepts(epoch) || info == null) {
            return;
        }
        // onFrame/onResult can describe the same pair; count once and retain its final timings.
        boolean sameSource = latest != null && latest.getSourceId() == info.getSourceId();
        if (sameSource && info.getPairId() < latest.getPairId()) {
            return;
        }
        if (!sameSource || info.getPairId() != latest.getPairId()) {
            if (info.getRealScore() != null) {
                ++scored;
            } else if (info.getStatus() != InfraredSearchInfo.Status.NOT_EVALUATED) {
                ++unavailable;
            }
        }
        latest = info;
    }

    synchronized Snapshot snapshot(long nowNanos) {
        return new Snapshot(pairs, accepted, skipped, errors, idleSkipped, scored, unavailable,
                nowNanos > startedNanos ? pairs * 1e9 / (nowNanos - startedNanos) : 0,
                skew.snapshot(), age.snapshot(), sdkDuration.snapshot(), latest);
    }

    /**
     * Owned counter/rate/timing summaries and the latest IR information for one diagnostic refresh.
     *
     * 一次诊断刷新独立持有的计数、速率、耗时汇总及最新 IR 信息。
     */
    static final class Snapshot {
        final long pairs, accepted, skipped, errors, idleSkipped, scored, unavailable;
        final double pairsPerSecond;
        final Summary skew, age, sdk;
        final InfraredSearchInfo latest;

        Snapshot(long pairs, long accepted, long skipped, long errors, long idleSkipped, long scored, long unavailable,
                double rate, Summary skew, Summary age, Summary sdk, InfraredSearchInfo latest) {
            this.pairs = pairs;
            this.accepted = accepted;
            this.skipped = skipped;
            this.errors = errors;
            this.idleSkipped = idleSkipped;
            this.scored = scored;
            this.unavailable = unavailable;
            pairsPerSecond = rate;
            this.skew = skew;
            this.age = age;
            this.sdk = sdk;
            this.latest = latest;
        }
    }

    /**
     * Count, mean, 95th percentile, and maximum of a timing sample window.
     *
     * 耗时样本窗口的数量、均值、95 分位和最大值。
     */
    static final class Summary {
        final int count;
        final double mean, p95, max;

        Summary(int count, double mean, double p95, double max) {
            this.count = count;
            this.mean = mean;
            this.p95 = p95;
            this.max = max;
        }
    }

    /**
     * Bounded timing ring; calculate summaries from a sorted copy without changing the running sample
     * order.
     *
     * 有界耗时环形缓冲，通过排序副本计算汇总，不改变运行中的采样顺序。
     */
    private static final class Samples {
        private final double[] values = new double[WINDOW];
        private int count, next;

        void clear() {
            count = next = 0;
        }

        void add(double value) {
            values[next] = value;
            next = (next + 1) % WINDOW;
            count = Math.min(WINDOW, count + 1);
        }

        Summary snapshot() {
            if (count == 0) {
                return new Summary(0, 0, 0, 0);
            }
            // Sort a copy so snapshot reads preserve the sampling ring.
            double[] sorted = Arrays.copyOf(values, count);
            Arrays.sort(sorted);
            double sum = 0;
            for (double value : sorted) {
                sum += value;
            }
            return new Summary(count, sum / count, sorted[(int) Math.ceil(count * .95) - 1], sorted[count - 1]);
        }
    }
}
