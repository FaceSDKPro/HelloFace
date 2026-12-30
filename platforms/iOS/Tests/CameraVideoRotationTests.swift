import Foundation

// Test connections for the macOS host only. The iOS target imports the real AVFoundation types.
//
// 仅供 macOS 主机测试使用的相机连接。iOS 目标使用真实的 AVFoundation 类型。
enum AVCaptureVideoOrientation { case portrait, portraitUpsideDown, landscapeLeft, landscapeRight }
final class AVCaptureVideoPreviewLayer {
    weak var coordinator: AVCaptureDevice.RotationCoordinator?
}

struct AVCaptureDevice {
    let captureAngle: CGFloat
    let previewAngle: CGFloat

    final class RotationCoordinator: NSObject {
        let videoRotationAngleForHorizonLevelCapture: CGFloat
        @objc dynamic var videoRotationAngleForHorizonLevelPreview: CGFloat
        init(device: AVCaptureDevice, previewLayer: AVCaptureVideoPreviewLayer?) {
            videoRotationAngleForHorizonLevelCapture = device.captureAngle
            videoRotationAngleForHorizonLevelPreview = device.previewAngle
            super.init()
            previewLayer?.coordinator = self
        }
    }
}

final class AVCaptureDeviceInput {
    let device: AVCaptureDevice
    init(capture: CGFloat, preview: CGFloat) {
        device = AVCaptureDevice(captureAngle: capture, previewAngle: preview)
    }
}

final class AVCaptureConnection {
    struct Port { let input: AnyObject }
    var inputPorts: [Port]
    var writes = 0
    var videoRotationAngle: CGFloat = 90 { didSet { writes += 1 } }
    var videoOrientation: AVCaptureVideoOrientation = .landscapeRight
    let isVideoOrientationSupported = true
    let isVideoMirroringSupported = true
    var automaticallyAdjustsVideoMirroring = true
    var isVideoMirrored = true
    init(_ input: AVCaptureDeviceInput) { inputPorts = [Port(input: input)] }
    func isVideoRotationAngleSupported(_ angle: CGFloat) -> Bool { [0, 90, 180, 270].contains(angle) }
}

@main
struct CameraVideoRotationTests {
    @MainActor static func main() async {
        // The portrait-locked layer and physical device can disagree.
        //
        // 界面锁定竖屏时，预览角度可能与按重力计算的采集角度不同。
        let front = AVCaptureDeviceInput(capture: 270, preview: 0)
        let layer = AVCaptureVideoPreviewLayer()
        var changes = 0
        var monitor: PreviewRotationMonitor? = PreviewRotationMonitor(input: front, layer: layer) { changes += 1 }
        let preview = AVCaptureConnection(front)
        let data = AVCaptureConnection(front)
        let initial = monitor!.read()
        precondition(initial.angle == 0)
        for _ in 0..<2 {
            preview.configureVideo(orientation: .portrait, rotation: initial, mirrored: true)
            data.configureVideo(orientation: .portrait, rotation: initial, mirrored: false)
        }
        precondition(preview.videoRotationAngle == 0 && data.videoRotationAngle == 0)
        precondition(preview.writes == 1 && data.writes == 1)
        precondition(preview.isVideoMirrored && !data.isVideoMirrored)
        precondition(!preview.automaticallyAdjustsVideoMirroring && !data.automaticallyAdjustsVideoMirroring)

        for (orientation, angle) in [(AVCaptureVideoOrientation.portraitUpsideDown, 180.0),
                                     (.landscapeLeft, 90.0), (.landscapeRight, 270.0)] {
            layer.coordinator!.videoRotationAngleForHorizonLevelPreview = angle
            let current = monitor!.read()
            preview.configureVideo(orientation: orientation, rotation: current, mirrored: true)
            data.configureVideo(orientation: orientation, rotation: current, mirrored: false)
            precondition(preview.videoRotationAngle == angle && data.videoRotationAngle == angle)
        }
        for _ in 0..<100 where changes < 3 { await Task.yield() }
        precondition(changes == 3)
        monitor = nil
        precondition(layer.coordinator == nil)

        let rear = AVCaptureDeviceInput(capture: 90, preview: 90)
        data.inputPorts = [.init(input: rear)]
        data.configureVideo(orientation: .portrait, rotation: initial, mirrored: false)
        precondition(data.videoRotationAngle == 90, "Ignore the previous input after switching lenses")
        data.inputPorts = [.init(input: front)]
        data.configureVideo(orientation: .portrait, rotation: nil, mirrored: false)
        precondition(data.videoRotationAngle == 270, "Support camera sessions without a preview")
        let unsupported = CameraVideoRotation(inputID: ObjectIdentifier(front), angle: 45)
        data.configureVideo(orientation: .portrait, rotation: unsupported, mirrored: false)
        precondition(data.videoRotationAngle == 270 && data.videoOrientation == .portrait)
        print("PASS camera rotation, mirroring, lens switches and observer teardown (test connections)")
    }
}
