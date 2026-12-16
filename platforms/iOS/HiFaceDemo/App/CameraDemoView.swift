import SwiftUI
import UIKit
import HiFace

/// Shared SwiftUI camera-page host. Own the model with StateObject, compose the selected feature view, and
/// connect visibility/scene transitions to camera cleanup and brightness/keep-awake restoration.
///
/// A supplied result callback returns liveness/verification text and optional media to the recognition
/// menu before cleanup clears the model copy. SDK configuration and outcome decisions remain in the model
/// and SDK.
///
/// 共用的 SwiftUI 相机页面宿主；以 StateObject 持有模型，组合所选能力 View，并将可见性/前后台变化连接到相机清理、亮度及防锁屏恢复。
///
/// 提供结果回调时，在清理模型副本前将活体/验证文案及可选媒体返回识别主页；SDK 配置与终态判断仍由模型和 SDK 负责。
@MainActor
struct CameraDemoView: View {
    private static let activeBrightness: CGFloat = 0.90
    private static let idleBrightness: CGFloat = 0.10

    let mode: CameraDemoMode
    private let onFaceFlowResult: (@MainActor (FaceFlowInlineResult, Data?) -> Void)?
    @StateObject private var model: CameraDemoModel
    @State private var previousDisplay: (brightness: CGFloat, idleTimerDisabled: Bool)?
    @State private var searchIdle = false
    @EnvironmentObject private var cameraScene: DemoCameraScene
    @Environment(\.scenePhase) private var scenePhase
    @Environment(\.dismiss) private var dismiss
    @State private var isVisible = false
    @State private var showsReferenceCapture = false
    @State private var presentsResultAlert = false
    @Environment(\.openURL) private var openURL

    init(mode: CameraDemoMode, enrollsInSearchLibrary: Bool = false,
         flowActions: [FaceAction]? = nil, flowSilentLiveness: Bool = true,
         flowRecordVideo: Bool = false, verificationReferenceID: String? = nil,
         onFaceFlowResult: (@MainActor (FaceFlowInlineResult, Data?) -> Void)? = nil) {
        self.mode = mode
        self.onFaceFlowResult = onFaceFlowResult
        _model = StateObject(wrappedValue: CameraDemoModel(mode: mode, enrollsInSearchLibrary: enrollsInSearchLibrary,
            flowActions: flowActions, flowSilentLiveness: flowSilentLiveness,
            flowRecordVideo: flowRecordVideo, verificationReferenceID: verificationReferenceID))
    }

    private var isGuidedFlow: Bool { mode != .detection && mode != .search }

    var body: some View {
        Group {
            switch mode {
            case .detection: FaceDetectionView(model: model, onClose: closePage)
            case .capture: FaceCaptureView(model: model, onClose: closePage)
            case .verification: FaceVerificationView(model: model, onClose: closePage)
            case .liveness: FaceLivenessView(model: model, onClose: closePage)
            case .search: FaceSearchView(model: model, onClose: closePage, onIdleChange: setSearchIdle)
            }
        }
        .navigationBarHidden(true)
        .overlay(alignment: .bottomLeading) {
            #if DEBUG
            if ProcessInfo.processInfo.arguments.contains("--camera-lifecycle-test") {
                VStack(alignment: .leading) {
                    Text("Camera frame")
                        .accessibilityIdentifier("camera.liveFrame")
                        .accessibilityValue(String(model.cameraTestFrameTimestamp))
                    Text("Camera phase")
                        .accessibilityIdentifier("camera.phase")
                        .accessibilityValue(String(describing: model.phase))
                }
                .font(.caption2)
                .allowsHitTesting(false)
            }
            #endif
        }
        .preferredColorScheme(isGuidedFlow ? .light : .dark)
        .background(
            NavigationLink(isActive: $showsReferenceCapture) {
                LazyDestination { CameraDemoView(mode: .capture) }
            } label: { EmptyView() }
        )
        .onAppear {
            presentsResultAlert = false
            isVisible = true
            model.setInterfaceOrientation(cameraScene.orientation)
            activateCameraPage(for: scenePhase)
        }
        .onChange(of: cameraScene.orientation) { orientation in
            if isVisible { model.setInterfaceOrientation(orientation) }
        }
        .onDisappear(perform: leavePage)
        .onChange(of: scenePhase) { phase in
            guard isVisible else { return }
            if phase == .active {
                activateCameraPage(for: phase)
            } else {
                // Preserve the search session across interruptions.
                model.suspend()
                restoreDisplay()
            }
        }
        .onChange(of: shouldPresentResult) { ready in
            guard ready else { presentsResultAlert = false; return }
            if let onFaceFlowResult {
                let completed = model.phase == .completed
                // The inline result keeps only the still image. Hand the MP4 directly to the save task.
                let message = [model.status, model.detail ?? ""].filter { !$0.isEmpty }.joined(separator: "\n")
                onFaceFlowResult(FaceFlowInlineResult(message: message,
                    outcome: completed ? (model.completedPassed ? .passed : .rejected) : .error,
                    frameJPEG: completed ? model.completedFrameJPEG : nil), completed ? model.completedVideoMP4 : nil)
                closePage()
            } else { presentsResultAlert = true }
        }
        .demoDialog(isPresented: presentsResultAlert, onDismiss: closePage) {
            CameraDialogTitle(
                title: model.phase == .needsReference ? DemoL10n.text("请先完成人脸采集") : model.status,
                subtitle: model.detail ?? "",
                symbol: model.phase == .completed ? "checkmark.circle" : "exclamationmark.circle"
            )
            if model.needsCameraSettings, let url = URL(string: UIApplication.openSettingsURLString) {
                Button(DemoL10n.text("打开设置")) {
                    presentsResultAlert = false
                    openURL(url)
                }
            } else if model.phase == .needsReference {
                Button(DemoL10n.text("录入参考人脸")) {
                    presentsResultAlert = false
                    showsReferenceCapture = true
                }
            } else if model.failureAllowsRetry {
                Button(DemoL10n.text("再试一次"), action: retryFlow)
            }
            Button(DemoL10n.text("关闭"), role: .cancel, action: closePage)
        }
        .demoDialog(isPresented: model.confirmsSearchOverwrite,
                    onDismiss: { model.confirmsSearchOverwrite = false }) {
            CameraDialogTitle(
                title: DemoL10n.text("该 ID 已存在"),
                subtitle: DemoL10n.text("确认覆盖 {0} 的人脸特征和分组？", [String(describing: model.enrollmentFaceID)]),
                symbol: "exclamationmark.triangle"
            )
            Button(DemoL10n.text("确认覆盖"), role: .destructive) {
                model.confirmsSearchOverwrite = false
                model.saveSearchCapture(replace: true)
            }
            Button(DemoL10n.text("取消"), role: .cancel) { model.confirmsSearchOverwrite = false }
        }
    }

    private var shouldPresentResult: Bool {
        guard isVisible, !showsReferenceCapture, isGuidedFlow,
              model.pendingReferenceFeature == nil else { return false }
        return model.phase == .completed || model.phase == .failed || model.phase == .needsReference
    }

    // Use the event phase because onChange can capture the previous scenePhase.
    private func activateCameraPage(for phase: ScenePhase) {
        guard isVisible, phase == .active, previousDisplay == nil else { return }
        previousDisplay = (UIScreen.main.brightness, UIApplication.shared.isIdleTimerDisabled)
        UIScreen.main.brightness = Self.activeBrightness
        if mode == .search { UIApplication.shared.isIdleTimerDisabled = true }
        model.start()
    }

    private func setSearchIdle(_ idle: Bool) {
        guard previousDisplay != nil, searchIdle != idle else { return }
        searchIdle = idle
        UIScreen.main.brightness = idle ? Self.idleBrightness : Self.activeBrightness
        model.pipeline.setSearchIdle(idle)
    }

    private func restoreDisplay() {
        guard let previousDisplay else { return }
        self.previousDisplay = nil
        if mode == .search {
            searchIdle = false
            model.pipeline.setSearchIdle(false)
            UIApplication.shared.isIdleTimerDisabled = previousDisplay.idleTimerDisabled
        }
        UIScreen.main.brightness = previousDisplay.brightness
    }

    // Stop once, before the pop animation or when navigating to another screen.
    private func leavePage() {
        guard isVisible else { return }
        isVisible = false
        presentsResultAlert = false
        model.stop()
        restoreDisplay()
    }

    private func closePage() {
        guard isVisible else { return }
        leavePage()
        dismiss()
    }

    /// Dismiss the previous result and retry through the appropriate model entry point. A ready
    /// verification page can reuse its selected reference; other cases rebuild through camera readiness.
    ///
    /// 关闭上次结果后经对应模型入口重试；已就绪的验证页可沿用选中基准，其他情况经相机就绪流程重建。
    private func retryFlow() {
        presentsResultAlert = false
        if mode == .verification, model.cameraReady, model.selectedReferenceID != nil {
            model.beginVerification()
        } else {
            // Use a full restart if the camera has not resumed, avoiding a dismissed dialog with the page still
            // completed/failed.
            //
            // 相机尚未恢复时走完整重启，避免弹框已关闭但页面仍停在 completed/failed。
            model.restartFlow()
        }
    }
}
