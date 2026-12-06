import SwiftUI

/// Fit the live preview around the same circle used by capture, verification, and liveness.
///
/// 采集、验证和活体页面根据同一圆框布局实时预览。
enum FaceCaptureLayout {
    static let statusFontSize: CGFloat = 23

    static func circleBounds(
        in size: CGSize,
        statusHeight: CGFloat,
        topInset: CGFloat,
        bottomInset: CGFloat
    ) -> CGRect {
        let portrait = size.height >= size.width
        let desiredDiameter = min(size.width, size.height) * (portrait ? 0.8 : 0.7)
        let top = topInset + 72 + statusHeight + 12
        let bottom = max(top, size.height - bottomInset - 60)
        let diameter = min(desiredDiameter, max(0, bottom - top))
        let radius = diameter / 2
        let centerY = min(max(size.height * (portrait ? 0.43 : 0.5), top + radius), bottom - radius)
        return CGRect(x: (size.width - diameter) / 2, y: centerY - radius,
                      width: diameter, height: diameter)
    }

    /// Center the display on the guide at 84% of aspect fit (8% per edge). Keep at least 2 pt
    /// beyond the circle on each side, including when safe-area or text size constrains the guide.
    ///
    /// 预览以圆心对齐，宽高取等比适配尺寸的 84%（每边内收 8%）。即使安全区或字号限制了圆框，
    /// 预览短边仍在圆框两侧至少各留 2 pt。
    static func previewBounds(in viewport: CGSize, frame: CGSize, circle: CGRect) -> CGRect {
        guard min(viewport.width, viewport.height, frame.width, frame.height) > 0 else { return .zero }
        let fit = min(viewport.width / frame.width, viewport.height / frame.height)
        let scale = max(fit * 0.84, (circle.width + 4) / min(frame.width, frame.height))
        let width = frame.width * scale, height = frame.height * scale
        return CGRect(x: circle.midX - width / 2, y: circle.midY - height / 2, width: width, height: height)
    }
}

/// Counterpart of Android ui/FaceCaptureOverlayView: white circular-opening mask, status above, and
/// remaining-countdown ring. Draw guidance only without copying, cropping, or scaling SDK camera
/// frames.
///
/// 对应 Android ui/FaceCaptureOverlayView：白色圆孔遮罩、上方状态和剩余倒计时圆环。
/// 只绘制引导层，不复制、裁剪或缩放送入 SDK 的相机帧。
struct FaceCaptureOverlayView: View {
    let status: String
    var countdownProgress: Double = 1
    let circle: CGRect
    let statusHeight: CGFloat
    let statusFontSize: CGFloat

    var body: some View {
        GeometryReader { geometry in
            let progress = countdownProgress.isFinite ? min(1, max(0, countdownProgress)) : 0
            ZStack(alignment: .topLeading) {
                Path { path in
                    path.addRect(CGRect(origin: .zero, size: geometry.size))
                    path.addEllipse(in: circle)
                }
                .fill(.white, style: FillStyle(eoFill: true))
                ZStack {
                    Circle().stroke(.white.opacity(0.4), lineWidth: 1.95)
                    Circle()
                        .trim(from: 0, to: progress)
                        .stroke(Color(white: 0.97), style: StrokeStyle(lineWidth: 2.4, lineCap: .round))
                        .rotationEffect(.degrees(-90))
                }
                .frame(width: max(0, circle.width - 6), height: max(0, circle.height - 6))
                .position(x: circle.midX, y: circle.midY)
                Text(status)
                    .font(.system(size: statusFontSize, weight: .bold))
                    .foregroundStyle(DemoTheme.primary)
                    .multilineTextAlignment(.center)
                    .lineLimit(2)
                    .minimumScaleFactor(0.75)
                    .frame(width: max(0, geometry.size.width - 48), height: statusHeight, alignment: .bottom)
                    .position(x: circle.midX, y: circle.minY - 12 - statusHeight / 2)
            }
        }
        .allowsHitTesting(false)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(status)
        .accessibilityAddTraits(.updatesFrequently)
    }

}
