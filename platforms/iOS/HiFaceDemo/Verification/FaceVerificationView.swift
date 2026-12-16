import SwiftUI

/// Compose shared camera guidance with reference-ID selection for 1:1 verification. Selecting an ID
/// delegates to CameraDemoModel for validation/startup; thresholds, action/liveness evaluation, and
/// terminal decisions remain in the SDK flow.
///
/// 组合共用相机引导及 1:1 参考 ID 选择；选中 ID 后交由 CameraDemoModel 校验和启动，阈值、动作/活体评估及终态判定仍由 SDK 流程负责。
@MainActor
struct FaceVerificationView: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void

    var body: some View {
        ZStack {
            FaceCaptureCameraView(model: model, onClose: onClose)
                .allowsHitTesting(model.phase != .selectingReference)
                .accessibilityHidden(model.phase == .selectingReference)
            if model.phase == .selectingReference { referenceSelection }
        }
    }

    private var referenceSelection: some View {
        CameraDialog {
            CameraDialogTitle(
                title: DemoL10n.text("选择参考人脸"),
                subtitle: DemoL10n.text("选择已录入的 Face ID，开始身份验证。"),
                symbol: "person.crop.circle"
            )
            ForEach(model.referenceFaceIDs, id: \.self) { faceID in
                Button {
                    if model.selectReference(faceID) { model.beginVerification() }
                } label: {
                    HStack {
                        Text(faceID)
                            .font(.body.weight(.medium))
                            .multilineTextAlignment(.leading)
                            .fixedSize(horizontal: false, vertical: true)
                        Spacer()
                        Image(systemName: "chevron.right")
                            .font(.caption.weight(.semibold))
                            .foregroundStyle(.secondary)
                            .accessibilityHidden(true)
                    }
                    .padding(.horizontal, 14)
                    .padding(.vertical, 12)
                    .frame(maxWidth: .infinity, minHeight: 50)
                    .background(Color(uiColor: .secondarySystemBackground), in: RoundedRectangle(cornerRadius: 12))
                    .contentShape(RoundedRectangle(cornerRadius: 12))
                }
                .buttonStyle(.plain)
                .accessibilityLabel(DemoL10n.text("验证 {0}", [String(describing: faceID)]))
            }
            if model.status == DemoL10n.text("选择参考身份失败") {
                Text(model.detail ?? model.status).font(.footnote).foregroundStyle(.red)
            }
            Button(DemoL10n.text("取消"), role: .cancel) { onClose() }
                .buttonStyle(.bordered)
                .controlSize(.large)
                .frame(maxWidth: .infinity, alignment: .trailing)
        }
    }
}
