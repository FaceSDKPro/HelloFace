import SwiftUI

/// Present standalone liveness through the shared capture-guidance view with lens switching enabled. The
/// injected CameraDemoModel owns the SDK request and lifecycle, so this view does not create another SDK or
/// require an identity reference.
///
/// 通过共用采集引导 View 展示独立活体，并开启镜头切换；注入的 CameraDemoModel 持有 SDK 请求及生命周期，本 View 不另建 SDK，也不要求身份基准。
struct FaceLivenessView: View {
    @ObservedObject var model: CameraDemoModel
    let onClose: () -> Void

    var body: some View {
        FaceCaptureCameraView(model: model, onClose: onClose, onSwitchCamera: model.switchCamera)
    }
}
