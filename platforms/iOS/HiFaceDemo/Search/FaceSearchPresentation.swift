import Foundation
import HiFace

/// Counterpart of Android FaceSearchStatusUi: show stage guidance on screen and individual results on
/// face boxes.
///
/// 对应 Android `FaceSearchStatusUi`：页面显示阶段引导，逐脸结果留在人脸框上。
enum FaceSearchPresentation {
    /// Match Android: resume only valid sessions with transient failures; startup rejection requires
    /// reentry.
    ///
    /// 与 Android 一致：仅恢复暂时失败的有效会话，启动拒绝需重新进入。
    static func canResumeSearch(_ error: HiFaceError) -> Bool {
        switch error.code {
        case .notReady, .processingFailed, .databaseError: true
        default: false
        }
    }

    // Only an explicit change to search without liveness warrants a new access check.
    static func shouldRetryWithoutLiveness(
        _ error: HiFaceError?, from current: FaceSearchSessionConfiguration, to next: FaceSearchSessionConfiguration
    ) -> Bool {
        error?.code == .licenseUnavailable && current.needsLiveness && !next.needsLiveness
    }

    static func options(for configuration: FaceSearchSessionConfiguration) -> String {
        if configuration.mode == .multipleFaces { return DemoL10n.text("M:N · 不检测姿态与活体") }
        return "1:N · " + (configuration.needsLiveness ? DemoL10n.text("活体已开启") : DemoL10n.text("活体未开启"))
    }

    static func guidance(for progress: FaceSearchProgress, multi: Bool) -> (title: String, hint: String?) {
        switch progress.stage {
        case .waitingForFace: (DemoL10n.text("请正对镜头"), nil)
        case .faceTooLarge: (DemoL10n.text("请后退一点"), DemoL10n.text("人脸太大，请离摄像头远一点"))
        case .faceTooSmall: (DemoL10n.text("请靠近一点"), DemoL10n.text("人脸太小，请靠近一些"))
        case .successInterval where !multi && progress.detectedCount > 1: (DemoL10n.text("请确保仅一人入镜"), nil)
        case .successInterval: (DemoL10n.text("搜索成功"), nil)
        case .searching: (DemoL10n.text("正在搜索"), nil)
        case .emptyGallery: (DemoL10n.text("当前范围内暂无已录入人脸"), DemoL10n.text("请录入人脸或调整搜索设置"))
        @unknown default: (DemoL10n.text("正在处理"), DemoL10n.text("请稍候"))
        }
    }

    static func configurationText(_ value: FaceSearchSessionConfiguration) -> String {
        var values = [
            value.mode == .singleFace ? DemoL10n.text("单人 1:N") : DemoL10n.text("多人 M:N"),
            String(format: DemoL10n.text("门限 %.2f"), value.threshold)
        ]
        if value.needsLiveness { values.append(DemoL10n.text("单帧活体")) }
        if let group = value.group { values.append("Group \(group)") }
        if let tag = value.tag { values.append("Tag \(tag)") }
        return values.joined(separator: " · ")
    }

}
