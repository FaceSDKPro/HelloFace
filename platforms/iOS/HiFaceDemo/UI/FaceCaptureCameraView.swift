import SwiftUI

/// Capture, liveness, and dynamic 1:1 share camera background, circular guidance, and navigation;
/// screens choose only available actions.
///
/// 采集、活体和动态 1:1 共用相机底图、圆形引导与导航，页面只决定可用操作。
struct FaceCaptureCameraView: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void
    var onSwitchCamera: (() -> Void)?
    @ScaledMetric(relativeTo: .headline) private var statusFontSize = FaceCaptureLayout.statusFontSize

    var body: some View {
        GeometryReader { geometry in
            // Reserve space above the opening using the same Dynamic Type size as the overlay.
            //
            // 圆框上方按提示文字实际使用的动态字号预留空间。
            let statusHeight = max(28, statusFontSize * 2.4)
            VStack {
                DemoCameraControls(model: model, onClose: onClose, onDark: false,
                                   showsResolution: false,
                                   onSwitchCamera: onSwitchCamera)
                Spacer()
                VStack(spacing: 8) {
                    if let notice = model.cameraNotice {
                        Text(notice).font(.footnote).multilineTextAlignment(.center)
                    }
                    Text(model.cameraDisplayMetrics)
                        .font(.caption.monospacedDigit())
                        .accessibilityLabel(DemoL10n.text("当前相机参数：{0}", [String(describing: model.cameraDisplayMetrics)]))
                }
                .foregroundStyle(.secondary)
                .padding(.horizontal, 24)
                .padding(.bottom, 16)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background {
                GeometryReader { canvas in
                    let circle = FaceCaptureLayout.circleBounds(
                        in: canvas.size, statusHeight: statusHeight,
                        topInset: geometry.safeAreaInsets.top, bottomInset: geometry.safeAreaInsets.bottom
                    )
                    let preview = FaceCaptureLayout.previewBounds(in: canvas.size, frame: model.previewFrameSize, circle: circle)
                    ZStack(alignment: .topLeading) {
                        CameraPreview(model)
                            .frame(width: preview.width, height: preview.height)
                            .position(x: preview.midX, y: preview.midY)
                        FaceCaptureOverlayView(
                            status: model.status,
                            countdownProgress: model.phase == .completed || model.phase == .failed ? 0 : model.actionCountdownProgress,
                            circle: circle, statusHeight: statusHeight, statusFontSize: statusFontSize
                        )
                    }
                    .frame(width: canvas.size.width, height: canvas.size.height)
                    .clipped()
                }
                .ignoresSafeArea()
            }
        }
        .background(.white)
    }
}
