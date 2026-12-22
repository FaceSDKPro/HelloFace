import CoreGraphics
import SwiftUI

/// Shared detection/search display-box rules preserve original SDK face coordinates.
///
/// 检测和搜索 Overlay 共用的显示框规则，不修改 SDK 返回的原始人脸坐标。
enum FaceOverlayLayout {
    /// Fit the SDK image into the view. A negative horizontal scale mirrors it around the view's center.
    ///
    /// 将 SDK 图像等比居中显示，水平缩放取负值时沿视图中线镜像。
    static func imageToView(_ image: CGSize, in view: CGSize, mirrored: Bool = false) -> CGAffineTransform {
        let scale = min(view.width / image.width, view.height / image.height)
        let scaleX = mirrored ? -scale : scale
        return CGAffineTransform(a: scaleX, b: 0, c: 0, d: scale,
                                 tx: (view.width - image.width * scaleX) / 2,
                                 ty: (view.height - image.height * scale) / 2)
    }

    /// Match Android Demo: add 10% of original width on each side for total display width 1.2 times the
    /// original.
    ///
    /// 与 Android Demo 一致：左右各增加原框宽度的 10%，总显示宽度为 1.2 倍。
    static let horizontalExpansion: CGFloat = 0.10

    static func expandedFaceRect(_ rect: CGRect) -> CGRect {
        rect.insetBy(dx: -rect.width * horizontalExpansion, dy: 0)
    }

    static func detectionConfidenceLabel(_ confidence: Float) -> String {
        String(format: "%.0f%%", (confidence * 100).rounded())
    }

    static func detectionPoseLabel(pitch: Float, yaw: Float, roll: Float) -> String {
        guard let p = Int(exactly: pitch.rounded()),
              let y = Int(exactly: yaw.rounded()),
              let r = Int(exactly: roll.rounded()) else { return "" }
        return "  P \(p)°  Y \(y)°  R \(r)°"
    }
}

/// SwiftUI Canvas has no text-stroke mode; draw nearby dark-gray glyphs around central white text to
/// create a stable rounded outline.
///
/// SwiftUI Canvas 没有文字描边模式；围绕中心白字绘制紧邻深灰字形，得到稳定的圆角描边。
enum OutlinedOverlayText {
    private static let outlineColor = Color(
        red: 24.0 / 255.0,
        green: 24.0 / 255.0,
        blue: 24.0 / 255.0,
        opacity: 0.92
    )
    private static let outlineOffsets: [CGSize] = [
        CGSize(width: -1.25, height: 0),
        CGSize(width: 1.25, height: 0),
        CGSize(width: 0, height: -1.25),
        CGSize(width: 0, height: 1.25),
        CGSize(width: -0.9, height: -0.9),
        CGSize(width: 0.9, height: -0.9),
        CGSize(width: -0.9, height: 0.9),
        CGSize(width: 0.9, height: 0.9)
    ]

    static func draw(
        _ value: String,
        font: Font,
        context: inout GraphicsContext,
        at point: CGPoint,
        anchor: UnitPoint = .bottomLeading
    ) {
        guard !value.isEmpty else { return }
        draw(context.resolve(Text(verbatim: value).font(font)), context: &context, at: point, anchor: anchor)
    }

    // Reuse the measured glyphs for the outline and fill within this Canvas pass.
    static func draw(
        _ text: GraphicsContext.ResolvedText,
        context: inout GraphicsContext,
        at point: CGPoint,
        anchor: UnitPoint = .bottomLeading
    ) {
        var label = text
        label.shading = .color(outlineColor)
        for offset in outlineOffsets {
            context.draw(
                label,
                at: CGPoint(x: point.x + offset.width, y: point.y + offset.height),
                anchor: anchor
            )
        }
        label.shading = .color(.white)
        context.draw(label, at: point, anchor: anchor)
    }
}
