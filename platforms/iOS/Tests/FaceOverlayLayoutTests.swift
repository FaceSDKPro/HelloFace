import CoreGraphics

@main
struct FaceOverlayLayoutTests {
    static func main() {
        precondition(FaceOverlayLayout.detectionConfidenceLabel(0) == "0%")
        precondition(FaceOverlayLayout.detectionConfidenceLabel(0.984) == "98%")
        precondition(FaceOverlayLayout.detectionConfidenceLabel(0.985) == "99%")
        precondition(FaceOverlayLayout.detectionConfidenceLabel(0.999) == "100%")
        precondition(FaceOverlayLayout.detectionConfidenceLabel(1) == "100%")
        precondition(FaceOverlayLayout.detectionPoseLabel(pitch: 19.9, yaw: -12.5, roll: -0.2)
                     == "  P 20°  Y -13°  R 0°")
        precondition(FaceOverlayLayout.detectionPoseLabel(pitch: .nan, yaw: 0, roll: 0).isEmpty)

        let source = CGRect(x: 40, y: 25, width: 100, height: 160)
        let expanded = FaceOverlayLayout.expandedFaceRect(source)
        precondition(expanded == CGRect(x: 30, y: 25, width: 120, height: 160))
        precondition(expanded.midX == source.midX)
        precondition(expanded.minY == source.minY && expanded.height == source.height)

        let empty = FaceOverlayLayout.expandedFaceRect(.zero)
        precondition(empty == .zero)

        let view = CGSize(width: 300, height: 300)
        for (image, origin) in [(CGSize(width: 400, height: 200), CGPoint(x: 0, y: 75)),
                                (CGSize(width: 200, height: 400), CGPoint(x: 75, y: 0))] {
            let fit = FaceOverlayLayout.imageToView(image, in: view)
            let mirrored = FaceOverlayLayout.imageToView(image, in: view, mirrored: true)
            let rect = source.applying(fit)
            precondition(CGPoint.zero.applying(fit) == origin)
            precondition(rect == CGRect(x: origin.x + 30, y: origin.y + 18.75, width: 75, height: 120))
            precondition(source.applying(mirrored) == CGRect(x: view.width - rect.maxX, y: rect.minY,
                                                            width: rect.width, height: rect.height))
            precondition(source.origin.applying(mirrored) == CGPoint(x: view.width - rect.minX, y: rect.minY))
        }
        print("Face overlays: aspect fit, mirrored boxes and landmarks, and display expansion passed")
    }
}
