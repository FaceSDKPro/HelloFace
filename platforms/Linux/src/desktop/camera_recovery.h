#ifndef HIFACE_DEMO_CAMERA_RECOVERY_H
#define HIFACE_DEMO_CAMERA_RECOVERY_H
#include <cstdint>

namespace hiface_linux_demo {
// Measure consecutive missed display buffers on the capture thread. A single
// good preview cancels the gap, even if the camera is pointed at a dark scene.
class PreviewGap {
public:
    void reset() { start_ = -1; hidden_ = false; }
    int64_t miss(int64_t now) {
        if (start_ < 0) start_ = now;
        return now - start_;
    }
    bool hideOnce() {
        if (hidden_) return false;
        hidden_ = true;
        return true;
    }
private:
    int64_t start_ = -1;
    bool hidden_ = false;
};

// Camera reopen schedule with 2/4/8-second retries and a one-minute cooldown. Determine health from real
// fresh frames rather than image brightness.
//
// 采用 2/4/8 秒重试及一分钟冷却的相机重开计划；根据真实新帧判断健康状态，不根据图像亮暗判断。
class CameraRecovery {
public:
    void reset() { attempts_ = 0; next_ = healthy_since_ = -1; cooldown_ = 0; }
    // Evaluate a monotonic-millisecond recovery schedule and return true only when one reopen attempt is
    // due. Supply health from fresh capture frames; sustained health clears accumulated retries.
    //
    // 评估单调毫秒恢复计划，仅到达一次重开尝试时返回 true；健康状态须来自新采集帧，持续健康会清除累计重试。
    bool retry(int64_t now, bool healthy) {
        if (healthy) {
            if (healthy_since_ < 0) healthy_since_ = now;
            if (now - healthy_since_ >= 30000) { attempts_ = 0; cooldown_ = 0; }
            next_ = -1;
            return false;
        }
        healthy_since_ = -1;
        if (next_ < 0) next_ = now + 2000;
        if (now < next_ || now < cooldown_) return false;
        if (attempts_ == 3) attempts_ = 0;
        ++attempts_;
        next_ = now + (2000LL << attempts_);
        if (attempts_ == 3) cooldown_ = now + 60000;
        return true;
    }
    unsigned attempt() const { return attempts_; }
private:
    unsigned attempts_ = 0;
    int64_t next_ = -1, healthy_since_ = -1, cooldown_ = 0;
};
}
#endif
