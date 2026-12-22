import SwiftUI

/// The preview and overlay share the same aspect fit. Each shot replaces the in-memory thumbnail.
/// Face occlusion detection is in beta testing.
///
/// 预览和检测框按同一比例显示。拍照后继续预览，只更新页面内的缩略图，不写入相册。
/// 人脸遮挡检测Beta验证中。
struct FaceDetectionView: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void

    var body: some View {
        let enabled = model.canTakePhoto
        VStack(spacing: 0) {
            DemoCameraControls(model: model, onClose: onClose, backIconScale: 0.85,
                               onSwitchCamera: model.switchCamera)
            CameraPreview.viewfinder(for: model) {
                FaceDetectionOverlayView(result: model.detection, mirrored: model.overlayMirrored)
            }
            VStack {
                if let notice = model.cameraNotice {
                    Text(notice).font(.caption).multilineTextAlignment(.center).padding(16)
                }
                if model.phase == .failed {
                    VStack(spacing: 10) {
                        Text(model.status).font(.headline)
                        Text(model.detail ?? "").font(.caption)
                        if model.needsCameraSettings {
                            CameraSettingsLink()
                        } else if model.failureAllowsRetry {
                            Button(DemoL10n.text("重试")) { model.restartFlow() }
                                .buttonStyle(.borderedProminent)
                        }
                    }
                    .padding(20)
                    .background(DemoTheme.searchSurface, in: RoundedRectangle(cornerRadius: 14))
                    .padding()
                }
            }
            Button(action: model.takePhoto) {
                ZStack {
                    Circle().strokeBorder(lineWidth: 3)
                    Circle().padding(7)
                }.frame(width: 68, height: 68)
            }
            .buttonStyle(.plain)
            .foregroundStyle(enabled ? Color.white : Color.gray)
            .disabled(!enabled)
            .accessibilityLabel(DemoL10n.text("拍照"))
            .frame(maxWidth: .infinity)
            .overlay(alignment: .leading) {
                if let photo = model.detectionPhoto {
                    Image(decorative: photo, scale: 1)
                        .resizable().scaledToFill().frame(width: 56, height: 56)
                        .clipShape(RoundedRectangle(cornerRadius: 12))
                }
            }
            .padding(.horizontal, 20)
            .padding(.vertical, 12)
        }
        .foregroundStyle(.white)
        .background(DemoTheme.search.ignoresSafeArea())
    }
}
