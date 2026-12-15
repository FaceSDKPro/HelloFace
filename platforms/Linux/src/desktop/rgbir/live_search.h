#pragma once
#include "capture_pipeline.h"
#include "search_session.h"

namespace hiface_linux_demo::rgbir {
// Select explicit settings rotations or the CLI environment-rotation policy.
//
// 选择明确设置旋转或 CLI 环境变量旋转策略。
enum class CameraRotation { settings, environment };

// Borrowed search-run notifications: preview/lighting execute on capture, while other callbacks execute
// on the runSearch caller thread. Copy display data before retaining it past a callback.
//
// 借用的搜索通知；预览/灯控在采集线程执行，其余回调在 runSearch 调用线程执行，跨回调保留展示数据前须复制。
struct SearchCallbacks {
    // Preview runs on the capture thread. Other callbacks run on the thread
    // that calls runSearch. The callback arguments are borrowed.
    std::function<void(const std::string&, const std::string&)> opened;
    Capture::Preview preview;
    // Applied on the capture thread, which switches it off when capture exits.
    Capture::Lighting lighting;
    // With lighting configured, idle describes sustained face absence in both cameras.
    std::function<void(const Sample&, bool idle)> sample;
    std::function<void()> interrupted;
    // A display can wait longer before clearing the view without changing frame admission.
    int64_t interruption_grace_ms = max_age_ms;
    // Count completed analysis even when no face/result is published.
    std::function<void()> analyzed;
};

void runSearch(const std::string& database, const RgbIrSettings& settings, CameraRotation rotation,
               const std::atomic<bool>& stopping, bool diagnostics, const SearchCallbacks& callbacks);
}
