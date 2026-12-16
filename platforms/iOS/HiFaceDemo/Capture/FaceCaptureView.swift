import SwiftUI

/// Compose camera guidance and confirmation for a 1:1 reference or search-library capture. A staged feature
/// switches the UI to CaptureConfirmation; CameraDemoModel owns extraction, retry, and explicit save while
/// this view owns presentation.
///
/// 组合 1:1 基准或搜索库采集的相机引导与确认界面；出现待确认特征时切换到 CaptureConfirmation，CameraDemoModel 负责提取、重试及明确保存，本 View 负责展示。
struct FaceCaptureView: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void
    var body: some View {
        ZStack {
            FaceCaptureCameraView(model: model, onClose: onClose)
                // The keyboard adjusts only the confirmation card; keep the camera fullscreen so retaking does not
                // resize it during keyboard dismissal.
                //
                // 键盘只调整确认框；底层相机始终保持全屏尺寸，避免重新拍摄时随键盘退场缩放。
                .ignoresSafeArea(.keyboard, edges: .bottom)
                .allowsHitTesting(model.pendingReferenceFeature == nil)
                .accessibilityHidden(model.pendingReferenceFeature != nil)
            if model.pendingReferenceFeature != nil {
                CaptureConfirmation(model: model, onRetry: model.restartFlow, onClose: onClose)
            }
        }
        .onChange(of: model.enrollmentCompleted) { completed in
            if completed { onClose() }
        }
    }
}

/// Edit Face ID/group for the currently staged sample and invoke the model's explicit save path. Search
/// enrollment may require overwrite confirmation; a 1:1 save closes only after the feature store reports
/// success.
///
/// 编辑当前待确认样本的 Face ID/分组，并调用模型的明确保存路径；搜索录入可能需确认覆盖，1:1 保存仅在特征库成功后关闭。
@MainActor
struct CaptureConfirmation: View {
    @ObservedObject var model: CameraDemoModel
    let onRetry: () -> Void
    let onClose: () -> Void
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @FocusState private var focusedField: InputField?
    private let capturedFacePreviewSize: CGFloat = 144 * 1.1

    /// Confirmation-form focus targets used to scroll Face ID/group inputs clear of the keyboard.
    ///
    /// 确认表单的焦点目标，用于将 Face ID/分组输入滚动到键盘上方。
    private enum InputField: String, Hashable { case faceID, group }

    var body: some View {
        CameraDialog(horizontalMargin: model.enrollsInSearchLibrary ? 17 : 12,
                     scrollTarget: focusedField?.rawValue) {
            CameraDialogTitle(
                title: model.enrollsInSearchLibrary ? DemoL10n.text("确认录入信息") : DemoL10n.text("确认人脸照片"),
                subtitle: model.enrollsInSearchLibrary
                    ? ""
                    : DemoL10n.text("请确认正脸清晰、无遮挡"),
                symbol: "person.crop.square",
                symbolPlacement: .leading,
                symbolScale: 0.75,
                textScale: 0.9
            )
            if let image = model.alignedFace {
                Image(image, scale: 1, label: Text(DemoL10n.text("本次采集的人脸预览")))
                    .resizable().scaledToFit()
                    .frame(width: focusedField == nil ? capturedFacePreviewSize : 104,
                           height: focusedField == nil ? capturedFacePreviewSize : 104)
                    .clipShape(RoundedRectangle(cornerRadius: 12))
                    .scaleEffect(x: model.previewMirrored ? -1 : 1, y: 1)
            }
            VStack(alignment: .leading, spacing: 6) {
                Text("Face ID").font(.subheadline.weight(.medium))
                TextField(DemoL10n.text("输入唯一的人脸 ID"), text: $model.enrollmentFaceID)
                    .demoTextInputStyle()
                    .accessibilityLabel("Face ID")
                    .focused($focusedField, equals: .faceID)
                    .submitLabel(model.enrollsInSearchLibrary ? .next : .done)
                    .onSubmit { focusedField = model.enrollsInSearchLibrary ? .group : nil }
            }
            .id(InputField.faceID.rawValue)
            if model.enrollsInSearchLibrary {
                VStack(alignment: .leading, spacing: 6) {
                    Text(DemoL10n.text("分组（选填）")).font(.subheadline.weight(.medium))
                    TextField(DemoL10n.text("输入分组名称"), text: $model.enrollmentGroup)
                        .demoTextInputStyle()
                        .accessibilityLabel(DemoL10n.text("分组，选填"))
                        .focused($focusedField, equals: .group)
                        .submitLabel(.done)
                        .onSubmit { focusedField = nil }
                }
                .id(InputField.group.rawValue)
            }
            if let detail = model.detail, detail.hasPrefix(DemoL10n.text("保存失败")) || model.status == DemoL10n.text("保存失败") {
                Text(detail).font(.footnote).foregroundStyle(.red)
                    .fixedSize(horizontal: false, vertical: true)
            }
        } actions: {
            dialogActions.controlSize(.large)
        }
        .disabled(model.isSavingCapture)
        .toolbar {
            ToolbarItemGroup(placement: .keyboard) {
                Spacer()
                Button(DemoL10n.text("完成")) { focusedField = nil }
            }
        }
    }

    @ViewBuilder private var dialogActions: some View {
        if dynamicTypeSize.isAccessibilitySize {
            VStack(spacing: 10) { buttons }
        } else {
            HStack(spacing: 10) { buttons }
        }
    }

    @ViewBuilder private var buttons: some View {
        if model.enrollsInSearchLibrary {
            retryButton.buttonStyle(.bordered)
            saveButton.buttonStyle(.borderedProminent)
        } else {
            // Keep the 1:1 confirmation compact. Larger text can still grow the buttons.
            Group {
                retryButton
                saveButton
            }
            .buttonStyle(DemoDialogButtonStyle(minimumHeight: 42))
        }
    }

    private var retryButton: some View {
        Button(role: model.enrollsInSearchLibrary ? nil : .cancel) {
            var transaction = Transaction(animation: nil)
            transaction.disablesAnimations = true
            withTransaction(transaction) {
                focusedField = nil
                onRetry()
            }
        } label: {
            Text(model.enrollsInSearchLibrary ? DemoL10n.text("重拍") : DemoL10n.text("重试"))
                .frame(maxWidth: .infinity)
        }
    }

    private var saveButton: some View {
        Button {
            focusedField = nil
            if model.enrollsInSearchLibrary {
                model.saveSearchCapture()
            } else if model.saveCapturedReference() {
                onClose()
            }
        } label: {
            HStack(spacing: 7) {
                if model.isSavingCapture { ProgressView().controlSize(.small).tint(.white) }
                Text(model.isSavingCapture ? DemoL10n.text("正在保存…") : saveButtonTitle)
            }
            .frame(maxWidth: .infinity)
        }
        .foregroundStyle(.white)
        .disabled(!model.canSaveCapturedReference)
    }

    private var saveButtonTitle: String {
        model.enrollsInSearchLibrary ? DemoL10n.text("保存") : DemoL10n.text("完成")
    }
}
