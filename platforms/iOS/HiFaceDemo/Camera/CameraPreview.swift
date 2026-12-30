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
    private var rotationMonitor: PreviewRotationMonitor?
    private weak var model: CameraDemoModel?

    func attach(_ model: CameraDemoModel) {
        self.model = model
        model.previewView = self
        previewLayer.session = model.pipeline.captureSession
        // Camera startup and lens switches can create a connection after the SwiftUI update.
        //
        // 相机启动和切换镜头时，新的预览连接可能晚于 SwiftUI 更新才就绪。
        previewObservation = previewLayer.observe(\.isPreviewing, options: [.new]) { [weak self] _, change in
            guard change.newValue == true else { return }
            Task { @MainActor [weak self] in self?.model?.refreshVideoRotation() }
        }
    }

    override func didMoveToWindow() {
        super.didMoveToWindow()
        rotationMonitor = nil
        guard window != nil else { return }
        Task { @MainActor [weak self] in self?.model?.refreshVideoRotation() }
    }

    func stopObserving() {
        previewObservation = nil
        rotationMonitor = nil
        if model?.previewView === self { model?.previewView = nil }
        model = nil
    }

    @discardableResult
    func update(orientation: AVCaptureVideoOrientation, mirrored: Bool) -> CameraVideoRotation? {
        #if DEBUG
        if isAccessibilityElement { accessibilityValue = String(orientation.rawValue) }
        #endif
        guard window != nil, let connection = previewLayer.connection else { return nil }
        if #available(iOS 17.0, *) {
            guard let input = connection.cameraInput else { return nil }
            if rotationMonitor?.input !== input {
                rotationMonitor = PreviewRotationMonitor(input: input, layer: previewLayer) { [weak self] in
                    self?.model?.refreshVideoRotation()
                }
            }
        }
        let rotation = rotationMonitor?.read()
        connection.configureVideo(orientation: orientation, rotation: rotation, mirrored: mirrored)
        return rotation
    }
}

/// SwiftUI bridge attaching an existing capture session to its preview layer and applying display
/// mirroring. It never submits SDK analysis frames.
///
/// 将既有采集会话连接到预览层并应用显示镜像的 SwiftUI 桥接；不提交 SDK 分析帧。
@MainActor
struct CameraPreview: UIViewRepresentable {
    private let model: CameraDemoModel
    private let mirrored: Bool
    private let orientation: AVCaptureVideoOrientation

    init(_ model: CameraDemoModel) {
        self.model = model
        mirrored = model.previewMirrored
        orientation = model.videoOrientation
    }

    func makeCoordinator() -> CameraPipeline { model.pipeline }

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
        view.attach(model)
        view.previewLayer.videoGravity = .resizeAspect
        return view
    }

    func updateUIView(_ view: CameraPreviewView, context: Context) {
        view.update(orientation: orientation, mirrored: mirrored)
    }

    static func dismantleUIView(_ view: CameraPreviewView, coordinator: CameraPipeline) {
        view.stopObserving()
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
