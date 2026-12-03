package com.hiface.sdk.demo.search;

/**
 * Coalesce UI checks for cached search-overlay expiry. Extending a deadline keeps an earlier scheduled
 * check; an earlier expiry or cleared frame replaces it.
 *
 * 合并搜索叠加层缓存过期的 UI 检查；延长截止时间保留已安排的较早检查，提前过期或清空画面时替换。
 */
final class FaceSearchOverlayExpirySchedule {
    private long deadline;

    boolean update(long value) {
        if (deadline == value || (deadline != 0 && value >= deadline)) {
            return false;
        }
        deadline = value;
        return true;
    }

    void reset() {
        deadline = 0;
    }
}
