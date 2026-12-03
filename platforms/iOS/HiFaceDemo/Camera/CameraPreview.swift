import AVFoundation
import Foundation
import SwiftUI
import UIKit

/// All camera screens and overlays share aspect-fit rules to avoid inconsistent cropping or zoom
/// between screens.
///
/// 所有相机页面与 Overlay 共用完整等比显示规则，避免页面间裁剪放大不一致。
enum CameraPreviewLayout {
    static let gravity: AVLayerVideoGravity = .resizeAspect

    static func scale(view: CGSize, image: CGSize) -> CGFloat {
        min(view.width / image.width, view.height / image.height)
    }
}

/// UIKit view backed by AVCaptureVideoPreviewLayer, exposing the layer while leaving session ownership in
/// CameraPipeline.
///
/// 以 AVCaptureVideoPreviewLayer 为底层的 UIKit 视图，仅暴露图层，会话由 CameraPipeline 持有。
final class CameraPreviewView: UIView {
    override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
    var previewLayer: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
}

/// SwiftUI bridge attaching an existing capture session to its preview layer and applying display
/// mirroring. It never submits SDK analysis frames.
///
/// 将既有采集会话连接到预览层并应用显示镜像的 SwiftUI 桥接；不提交 SDK 分析帧。
struct CameraPreview: UIViewRepresentable {
    let session: AVCaptureSession
    let mirrored: Bool

    func makeUIView(context: Context) -> CameraPreviewView {
        let view = CameraPreviewView()
        view.backgroundColor = .black
        // VoiceOver needs only screen status and action buttons; the raw camera layer has no actionable
        // semantics.
        //
        // VoiceOver 读取页面状态和操作按钮即可；原始相机图层本身没有可操作语义。
        view.isAccessibilityElement = false
        view.accessibilityElementsHidden = true
        view.previewLayer.session = session
        view.previewLayer.videoGravity = CameraPreviewLayout.gravity
        return view
    }

    func updateUIView(_ view: CameraPreviewView, context: Context) {
        guard let connection = view.previewLayer.connection else { return }
        // SwiftUI updates this view for each result; configure the connection only when a value changes.
        //
        // SwiftUI 会随检测结果更新此视图；仅在值改变时配置连接，避免逐帧重复设置。
        if connection.isVideoOrientationSupported, connection.videoOrientation != .portrait {
            connection.videoOrientation = .portrait
        }
        if connection.isVideoMirroringSupported {
            if connection.automaticallyAdjustsVideoMirroring {
                connection.automaticallyAdjustsVideoMirroring = false
            }
            if connection.isVideoMirrored != mirrored { connection.isVideoMirrored = mirrored }
        }
    }

    static func dismantleUIView(_ view: CameraPreviewView, coordinator: ()) {
        // Detach this preview; the screen model owns stopping the shared capture session.
        //
        // 这里只解除预览绑定；共享采集会话由页面模型负责停止。
        view.previewLayer.session = nil
    }
}

/// Fit a preview and caller-supplied overlay into one clipped frame using shared geometry, preserving
/// coordinate agreement.
///
/// 使用共用几何将预览与调用方叠加层适配到同一裁剪区域，保持坐标一致。
struct LiveCameraViewfinder<Overlay: View>: View {
    let session: AVCaptureSession
    let mirrored: Bool
    let frameSize: CGSize
    @ViewBuilder var overlay: () -> Overlay

    var body: some View {
        GeometryReader { geometry in
            let available = CGSize(width: max(1, geometry.size.width - 24), height: max(1, geometry.size.height - 16))
            let scale = CameraPreviewLayout.scale(view: available, image: frameSize)
            let shape = RoundedRectangle(cornerRadius: 18)
            ZStack {
                CameraPreview(session: session, mirrored: mirrored)
                overlay()
            }
            .frame(width: frameSize.width * scale, height: frameSize.height * scale)
            .clipShape(shape)
            .overlay { shape.strokeBorder(.white.opacity(0.18)).allowsHitTesting(false) }
            .position(x: geometry.size.width / 2, y: geometry.size.height / 2)
        }
    }
}
