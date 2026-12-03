#pragma once
#include <cstdint>

namespace hiface_linux_demo {
inline constexpr int64_t kSearchLightFreshnessMs = 1500;
// Visible-light feedback policy: wait for a face, retain illumination through brief misses, and turn off
// on sustained search idle. Dedicated IR capture lighting has a separate lifetime.
//
// 可见补光反馈策略：等有人脸后亮灯，短暂漏检时保持，持续搜索待机后关闭；专用 IR 采集灯使用独立生命周期。
class SearchLightPolicy {
public:
    void observe(bool has_face, bool idle) { on_ = !idle && (on_ || has_face); }
    void reset() { on_ = false; }
    bool on() const { return on_; }
private:
    bool on_ = false;
};
}
