import AVFoundation

/// Bind each preview angle to its input. A lens switch can change the sensor's native orientation.
///
/// 预览角度只适用于产生它的相机输入，切换镜头后传感器的安装方向可能不同。
struct CameraVideoRotation: Equatable, Sendable {
    let inputID: ObjectIdentifier
    let angle: CGFloat
}

/// Observe the angle for this window, including iPad turns that keep the same aspect ratio.
///
/// 观察此窗口对应的预览角度，包含 iPad 宽高比不变的 180° 转屏。
@MainActor
final class PreviewRotationMonitor {
    let input: AVCaptureDeviceInput
    let read: () -> CameraVideoRotation
    private let observation: NSKeyValueObservation

    @available(iOS 17.0, *)
    init(input: AVCaptureDeviceInput, layer: AVCaptureVideoPreviewLayer,
         changed: @escaping @MainActor @Sendable () -> Void) {
        self.input = input
        let coordinator = AVCaptureDevice.RotationCoordinator(device: input.device, previewLayer: layer)
        let inputID = ObjectIdentifier(input)
        read = { CameraVideoRotation(inputID: inputID, angle: coordinator.videoRotationAngleForHorizonLevelPreview) }
        observation = coordinator.observe(\.videoRotationAngleForHorizonLevelPreview, options: [.new]) { _, _ in
            // Re-read the current input instead of forwarding a queued angle from a previous lens.
            //
            // 重新读取当前输入，防止旧镜头排队中的角度覆盖新镜头。
            Task { @MainActor in changed() }
        }
    }
}

extension AVCaptureConnection {
    var cameraInput: AVCaptureDeviceInput? {
        inputPorts.first?.input as? AVCaptureDeviceInput
    }

    /// Video data output rotates NV12 pixels. Match the preview and mirror only the front preview.
    ///
    /// 视频输出会实际旋转 NV12 像素。分析帧与预览方向一致，仅前置预览做镜像。
    func configureVideo(orientation: AVCaptureVideoOrientation, rotation: CameraVideoRotation?, mirrored: Bool) {
        if #available(iOS 17.0, *), let input = cameraInput {
            let angle: CGFloat
            if let rotation, rotation.inputID == ObjectIdentifier(input) {
                angle = rotation.angle
            } else {
                // Before a preview attaches, or in a camera-only test, ask the active device.
                //
                // 预览尚未挂载或仅运行相机测试时，先使用当前镜头提供的采集角度。
                let coordinator = AVCaptureDevice.RotationCoordinator(device: input.device, previewLayer: nil)
                angle = coordinator.videoRotationAngleForHorizonLevelCapture
            }
            if isVideoRotationAngleSupported(angle) {
                if videoRotationAngle != angle { videoRotationAngle = angle }
            } else if isVideoOrientationSupported {
                videoOrientation = orientation
            }
        } else if isVideoOrientationSupported, videoOrientation != orientation {
            videoOrientation = orientation
        }
        if isVideoMirroringSupported {
            if automaticallyAdjustsVideoMirroring { automaticallyAdjustsVideoMirroring = false }
            if isVideoMirrored != mirrored { isVideoMirrored = mirrored }
        }
    }
}
