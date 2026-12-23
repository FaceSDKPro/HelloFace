import Foundation
import HiFace

/// Localized stage, action, and business-outcome text for capture, liveness, and verification. Map SDK
/// values for presentation without duplicating acceptance logic.
///
/// 采集、活体及验证共用的阶段、动作和业务终态本地化文案，仅映射 SDK 值供展示，不重复实现通过逻辑。
enum FaceFlowPresentation {
    private static var usesChinesePunctuation: Bool {
        DemoL10n.language(for: nil) == "zh-Hans"
    }

    static func guidance(for progress: FaceFlowProgress, capture: Bool) -> (title: String, speech: String?) {
        let title: String
        switch progress.stage {
        case .waitingForFace: title = DemoL10n.text("请将人脸移入圆框")
        case .multipleFaces: title = DemoL10n.text("请确保画面中只有一人")
        case .faceTooBlurry: title = DemoL10n.text("人脸模糊，请保持稳定")
        case .faceTooLarge: title = DemoL10n.text("请后退一点")
        case .faceTooSmall: title = DemoL10n.text("请靠近一点")
        case .faceNotFrontal, .faceForward: title = DemoL10n.text("请正对镜头")
        case .holdStill, .faceUnstable:
            title = DemoL10n.text(capture ? "请保持不动" : "请正对镜头")
        case .performAction:
            let labels = progress.action.map(actionLabels)
            let step = "\(progress.stepNumber)/\(progress.stepCount)"
            let suffix = progress.stepCount > 0 ? (usesChinesePunctuation ? "（\(step)）" : " (\(step))") : ""
            let actionTitle = DemoL10n.text(labels?.title ?? "请完成动作{0}", [suffix])
            return (actionTitle, capture ? nil : labels.map { DemoL10n.text($0.name) })
        @unknown default: return (DemoL10n.text("正在处理，请稍候"), nil)
        }
        return (title, capture ? nil : title)
    }

    static func outcomeText(_ outcome: FaceFlowOutcome) -> String {
        switch outcome {
        case .passed: DemoL10n.text("通过")
        case .notMatched: DemoL10n.text("人脸不匹配")
        case .spoofDetected: DemoL10n.text("活体检测未通过")
        case .noFaceTimeout: DemoL10n.text("等待人脸超时")
        case .faceLost: DemoL10n.text("人脸离开画面时间过长")
        case .multipleFaces: DemoL10n.text("画面中存在多张人脸")
        case .actionTimeout: DemoL10n.text("动作挑战超时")
        case .finalCaptureTimeout: DemoL10n.text("最终采样超时")
        @unknown default: DemoL10n.text("未知流程结果")
        }
    }

    /// Generate distinct actions each Demo round; production applications may replace this with server-
    /// issued challenges.
    ///
    /// Demo 每轮生成互不重复的动作；生产业务可以替换为服务端挑战策略。
    static func randomChallenge(count: Int) -> [FaceAction] {
        Array(FaceAction.allCases.shuffled().prefix(count))
    }

    static func actionList(_ actions: [FaceAction]) -> String {
        actions.map { DemoL10n.text(actionLabels($0).name) }
            .joined(separator: usesChinesePunctuation ? "、" : ", ")
    }

    static func verificationSummary(_ configuration: FaceVerificationConfiguration) -> String {
        [
            actionList(configuration.actions),
            configuration.requiresSilentLiveness ? DemoL10n.text("静默活体") : "",
            String(format: DemoL10n.text("相似度阈值 %.2f"), configuration.threshold)
        ].filter { !$0.isEmpty }.joined(separator: " · ")
    }

    private static func actionLabels(_ action: FaceAction) -> (name: String, title: String) {
        switch action {
        case .shakeHead: ("摇头", "请摇头{0}")
        case .nodHead: ("点头", "请点头{0}")
        case .blink: ("眨眼", "请眨眼{0}")
        case .openMouth: ("张嘴", "请张嘴{0}")
        @unknown default: ("其他动作", "请完成动作{0}")
        }
    }
}
