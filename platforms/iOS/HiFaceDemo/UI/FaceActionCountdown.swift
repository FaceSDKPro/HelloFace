import Foundation

/// UI-only action-sequence countdown driven by caller-supplied time. Retain one deadline across action
/// changes and brief face loss; SDK decides the actual timeout/outcome.
///
/// 由调用方时间驱动、仅用于 UI 的动作序列倒计时；换动作或短暂丢脸保留同一截止时间，真实超时/终态仍由 SDK 判定。
struct FaceActionCountdown {
    private(set) var deadline: TimeInterval?
    private(set) var duration: TimeInterval = 0

    mutating func startIfNeeded(actionTimeoutMilliseconds: Int64, stepCount: Int, now: TimeInterval) {
        guard deadline == nil, actionTimeoutMilliseconds > 0, stepCount > 0 else { return }
        duration = Double(actionTimeoutMilliseconds) / 1_000 * Double(stepCount)
        deadline = now + duration
    }

    func progress(at now: TimeInterval) -> Double {
        guard let deadline, duration > 0 else { return 1 }
        return min(1, max(0, (deadline - now) / duration))
    }

    mutating func reset() {
        deadline = nil
        duration = 0
    }
}
