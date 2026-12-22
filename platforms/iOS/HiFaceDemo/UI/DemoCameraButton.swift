import SwiftUI

/// Shared icon-only camera action with accessible label, disabled feedback, and a touch target that
/// scales with text size.
///
/// 共用的图标相机操作按钮，提供无障碍标签、禁用反馈及随文字大小调整的触摸区域。
struct DemoCameraButton: View {
    let icon: String
    let label: String
    var onDark = false
    var iconScale: CGFloat = 1
    let action: () -> Void
    @Environment(\.isEnabled) private var isEnabled
    @ScaledMetric(relativeTo: .body) private var symbolSize = 20

    var body: some View {
        Button(action: action) {
            Image(systemName: icon)
                .font(.system(size: symbolSize * iconScale, weight: .semibold))
                .symbolRenderingMode(.hierarchical)
                .frame(width: max(44, symbolSize + 24), height: max(44, symbolSize + 24))
                .foregroundStyle(onDark ? Color.white : Color.primary)
                .background(.thinMaterial, in: Circle())
                .overlay {
                    Circle().stroke(
                        onDark ? Color.white.opacity(0.2) : Color.black.opacity(0.08),
                        lineWidth: 0.5
                    )
                }
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .opacity(isEnabled ? 1 : 0.42)
        .accessibilityLabel(label)
    }
}
