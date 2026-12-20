#pragma once
#include "capture_pipeline.h"
#include "search_session.h"

namespace hiface_linux_demo::rgbir {
// Select explicit settings rotations or the CLI environment-rotation policy.
//
// 选择明确设置旋转或 CLI 环境变量旋转策略。
enum class CameraRotation { settings, environment };

// Preview, lighting and interruptions execute on capture. Sample and interruption callbacks are
// serialized. Copy display data before retaining it past a callback.
//
// 预览、灯控及中断通知在采集线程执行，样本与中断回调串行。跨回调保留展示数据前须复制。
struct SearchCallbacks {
    std::function<void(const std::string&, const std::string&)> opened;
    Capture::Preview preview;
    // Applied on the capture thread, which switches it off when capture exits.
    Capture::Lighting lighting;
    // With lighting configured, idle describes sustained face absence in both cameras.
    std::function<void(const Sample&, bool idle)> sample;
    std::function<void()> interrupted;
    // Checked even when neither camera is delivering usable pairs.
    std::function<bool()> camera_service_paused;
    // A display can wait longer before clearing the view without changing frame admission.
    int64_t interruption_grace_ms = max_age_ms;
};

void runSearch(const std::string& database, const RgbIrSettings& settings, CameraRotation rotation,
               const std::atomic<bool>& stopping, bool diagnostics, const SearchCallbacks& callbacks);
}
