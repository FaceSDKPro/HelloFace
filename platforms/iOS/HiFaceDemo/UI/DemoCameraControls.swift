import SwiftUI

/// Open this app's system settings when camera permission needs user action.
///
/// 相机权限需要用户处理时，打开当前应用的系统设置。
struct CameraSettingsLink: View {
    var body: some View {
        if let url = URL(string: UIApplication.openSettingsURLString) {
            Link(DemoL10n.text("打开设置"), destination: url).buttonStyle(.borderedProminent)
        }
    }
}

/// Shared camera toolbar dispatching close, lens switch, and optional search-settings actions while
/// displaying model-reported camera metadata.
///
/// 共用相机工具栏，分派退出、切镜头及可选搜索设置操作，并展示模型报告的相机资料。
struct DemoCameraControls: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void
    var onDark = true
    var backIconScale: CGFloat = 1
    var showsResolution = true
    var onSwitchCamera: (() -> Void)?
    var onSearchSettings: (() -> Void)?

    var body: some View {
        HStack(spacing: 8) {
            DemoCameraButton(icon: "chevron.backward", label: DemoL10n.text("返回"), onDark: onDark,
                             iconScale: backIconScale, action: onClose)
            Spacer()
            if showsResolution && model.phase != .failed {
                Text(model.cameraDisplayMetrics)
                    .font(.caption.monospacedDigit())
                    .foregroundStyle(onDark ? Color.white : Color.secondary)
                    .multilineTextAlignment(.center)
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(onDark ? Color.black.opacity(0.55) : Color.clear, in: Capsule())
                    .accessibilityLabel(DemoL10n.text("当前相机参数：{0}", [String(describing: model.cameraDisplayMetrics)]))
                Spacer()
            }
            if let onSearchSettings {
                DemoCameraButton(icon: "slider.horizontal.3", label: DemoL10n.text("搜索设置"), onDark: onDark,
                                 action: onSearchSettings)
                    .disabled(model.isSwitchingCamera)
            }
            if let onSwitchCamera {
                DemoCameraButton(icon: "camera.rotate", label: DemoL10n.text("切换摄像头"), onDark: onDark,
                                 action: onSwitchCamera)
                    .disabled(model.isSwitchingCamera || !model.cameraReady)
            }
        }
        .padding(12)
    }
}
