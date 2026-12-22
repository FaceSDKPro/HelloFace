import AVFoundation
import SwiftUI
import UIKit

/// UIKit view backed by AVCaptureVideoPreviewLayer, exposing the layer while leaving session ownership in
/// CameraPipeline.
///
/// 以 AVCaptureVideoPreviewLayer 为底层的 UIKit 视图，仅暴露图层，会话由 CameraPipeline 持有。
final class CameraPreviewView: UIView {
    override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
    var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
    private var previewObservation: NSKeyValueObservation?
    private var orientation: AVCaptureVideoOrientation = .portrait
    private var mirrored = false

    func attach(_ session: AVCaptureSession) {
        previewLayer.session = session
        // Camera startup and lens switches can create a connection after the SwiftUI update.
        //
        // 相机启动和切换镜头时，新的预览连接可能晚于 SwiftUI 更新才就绪。
        previewObservation = previewLayer.observe(\.isPreviewing, options: [.new]) { [weak self] _, change in
            guard change.newValue == true else { return }
            Task { @MainActor [weak self] in self?.applyConnectionSettings() }
        }
    }

    func update(orientation: AVCaptureVideoOrientation, mirrored: Bool) {
        self.orientation = orientation
        self.mirrored = mirrored
        #if DEBUG
        if isAccessibilityElement { accessibilityValue = String(orientation.rawValue) }
        #endif
        applyConnectionSettings()
    }

    private func applyConnectionSettings() {
        previewLayer.connection?.configureVideo(orientation: orientation, mirrored: mirrored)
    }
}

/// SwiftUI bridge attaching an existing capture session to its preview layer and applying display
/// mirroring. It never submits SDK analysis frames.
///
/// 将既有采集会话连接到预览层并应用显示镜像的 SwiftUI 桥接；不提交 SDK 分析帧。
@MainActor
struct CameraPreview: UIViewRepresentable {
    private let pipeline: CameraPipeline
    private let mirrored: Bool
    private let orientation: AVCaptureVideoOrientation

    init(_ model: CameraDemoModel) {
        pipeline = model.pipeline
        mirrored = model.previewMirrored
        orientation = model.videoOrientation
    }

    func makeCoordinator() -> CameraPipeline { pipeline }

    func makeUIView(context: Context) -> CameraPreviewView {
        let view = CameraPreviewView()
        view.backgroundColor = .black
        // VoiceOver needs only screen status and action buttons; the raw camera layer has no actionable
        // semantics.
        //
        // VoiceOver 读取页面状态和操作按钮即可；原始相机图层本身没有可操作语义。
        view.isAccessibilityElement = false
        view.accessibilityElementsHidden = true
        #if DEBUG
        if ProcessInfo.processInfo.arguments.contains("--camera-lifecycle-test") {
            view.isAccessibilityElement = true
            view.accessibilityElementsHidden = false
            view.accessibilityIdentifier = "camera.preview"
        }
        #endif
        view.attach(pipeline.captureSession)
        view.previewLayer.videoGravity = .resizeAspect
        return view
    }

    func updateUIView(_ view: CameraPreviewView, context: Context) {
        view.update(orientation: orientation, mirrored: mirrored)
    }

    static func dismantleUIView(_ view: CameraPreviewView, coordinator: CameraPipeline) {
        // Detaching during stopRunning() can block the main thread after the home screen appears.
        //
        // 等相机队列完成停机后再解绑预览，避免首页已显示却无法响应点击。
        coordinator.afterSessionUpdates {
            view.previewLayer.session = nil
        }
    }

    /// The overlay takes the exact bounds of the aspect-fitted preview.
    ///
    /// 叠加层与等比显示后的预览使用同一组边界。
    static func viewfinder<Overlay: View>(for model: CameraDemoModel, @ViewBuilder overlay: () -> Overlay) -> some View {
        let shape = RoundedRectangle(cornerRadius: 18)
        return CameraPreview(model)
            .aspectRatio(model.previewFrameSize, contentMode: .fit)
            .overlay(content: overlay)
            .clipShape(shape)
            .overlay { shape.strokeBorder(.white.opacity(0.18)).allowsHitTesting(false) }
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}
