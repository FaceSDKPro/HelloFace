import Foundation

@main
struct FaceCaptureLayoutTests {
    static func main() {
        let phone = CGSize(width: 375, height: 812)
        let circle = FaceCaptureLayout.circleBounds(
            in: phone,
            statusHeight: 46,
            topInset: 47,
            bottomInset: 34
        )
        precondition(circle.width == 300)
        let portrait = FaceCaptureLayout.previewBounds(in: phone, frame: CGSize(width: 480, height: 640), circle: circle)
        precondition(abs(portrait.width - 315) < 0.001)
        for (viewport, frame, status) in [
            (phone, CGSize(width: 640, height: 360), 92.0),
            (CGSize(width: 812, height: 375), CGSize(width: 480, height: 640), 46.0),
            (CGSize(width: 812, height: 375), CGSize(width: 640, height: 480), 46.0),
            (CGSize(width: 1133, height: 744), CGSize(width: 1280, height: 720), 68.0),
            (CGSize(width: 744, height: 1133), CGSize(width: 720, height: 1280), 68.0)
        ] {
            let guide = FaceCaptureLayout.circleBounds(in: viewport, statusHeight: status, topInset: 0, bottomInset: 21)
            let preview = FaceCaptureLayout.previewBounds(in: viewport, frame: frame, circle: guide)
            precondition(guide.width > 0 && CGRect(origin: .zero, size: viewport).contains(guide))
            precondition(preview.contains(guide.insetBy(dx: -1.9, dy: -1.9)))
            precondition(abs(preview.midX - guide.midX) < 0.001 && abs(preview.midY - guide.midY) < 0.001)
            precondition(abs(preview.width / preview.height - frame.width / frame.height) < 0.001)
        }
        print("Guided preview covers the opening at the camera aspect ratio")
    }
}
