import Foundation
import HiFace
import SwiftUI

/// Search overlay displays only currently valid scores; text and box colors follow Android Demo rules.
///
/// 搜索专用 Overlay；框上只显示当前有效评分，文字与框色遵循 Android Demo 的规则。
struct FaceSearchOverlayView: View {
    @ObservedObject var display: FaceSearchOverlayDisplay
    let mirrored: Bool
    private static let labelFont = Font.system(size: 14, weight: .semibold, design: .monospaced)

    var body: some View {
        let overlay = display.state
        if let frame = overlay.frame, !frame.faces.isEmpty, frame.imageWidth > 0, frame.imageHeight > 0 {
            Canvas { context, size in
                let imageSize = CGSize(width: frame.imageWidth, height: frame.imageHeight)
                let transform = FaceOverlayLayout.imageToView(imageSize, in: size, mirrored: mirrored)
                let viewport = CGRect(origin: .zero, size: size)

                for (index, face) in frame.faces.enumerated() {
                    let bounds = CGRect(x: CGFloat(face.bounds.x), y: CGFloat(face.bounds.y),
                                        width: CGFloat(face.bounds.width), height: CGFloat(face.bounds.height))
                    let rect = FaceOverlayLayout.expandedFaceRect(bounds.applying(transform))
                    guard viewport.intersects(rect) else { continue }
                    let box = overlay.box(at: index)
                    let color = Self.color(box.color)
                    context.stroke(
                        Path(rect),
                        with: .color(color),
                        lineWidth: 2
                    )
                    guard let title = Self.fitted(box.caption ?? box.title, width: size.width - 12,
                                                  context: context) else { continue }
                    let details = box.caption == nil
                        ? Self.fitted(box.details, width: size.width - 12, context: context) : nil
                    let labelWidth = max(title.width, details?.width ?? 0)
                    let labelX = max(6, min(rect.minX, size.width - labelWidth - 6))
                    let labelY = max(details == nil ? 16 : 34, min(rect.minY - 6, size.height - 6))
                    OutlinedOverlayText.draw(
                        title.text,
                        context: &context,
                        at: CGPoint(x: labelX, y: labelY - (details == nil ? 0 : 18)),
                        anchor: .bottomLeading
                    )
                    if let details {
                        OutlinedOverlayText.draw(
                            details.text,
                            context: &context,
                            at: CGPoint(x: labelX, y: labelY),
                            anchor: .bottomLeading
                        )
                    }
                }
            }
            .allowsHitTesting(false)
        }
    }

    private static func color(_ value: FaceSearchOverlayState.BoxColor) -> Color {
        switch value {
        case .pending: Color(red: 164 / 255, green: 180 / 255, blue: 201 / 255)
        case .unmatched: Color(red: 1, green: 60 / 255, blue: 60 / 255)
        case .matched: Color(red: 40 / 255, green: 220 / 255, blue: 100 / 255)
        }
    }

    private typealias Label = (text: GraphicsContext.ResolvedText, width: CGFloat)

    private static func fitted(_ value: String, width available: CGFloat, context: GraphicsContext) -> Label? {
        guard !value.isEmpty, available > 0 else { return nil }
        func measure(_ string: String) -> Label {
            let text = context.resolve(Text(verbatim: string).font(labelFont))
            return (text, text.measure(in: CGSize(width: 10_000, height: 100)).width)
        }
        let full = measure(value)
        if full.width <= available { return full }
        let characters = Array(value)
        var best: Label?
        var lower = 0
        var upper = characters.count - 1
        while lower <= upper {
            let middle = (lower + upper) / 2
            let candidate = measure(String(characters.prefix(middle)) + "…")
            if candidate.width <= available {
                best = candidate
                lower = middle + 1
            } else {
                upper = middle - 1
            }
        }
        return best
    }
}
