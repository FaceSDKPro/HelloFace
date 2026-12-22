import Foundation

/// Camera capability selection plus localized navigation labels/icons; this enum does not represent a
/// running SDK result.
///
/// 相机能力选择及本地化导航文案/图标，不表示运行中的 SDK 结果。
enum CameraDemoMode: String, CaseIterable, Identifiable {
    case detection = "实时人脸检测"
    case capture = "人脸采集"
    case verification = "1:1 人脸验证"
    case liveness = "活体检测"
    case search = "人脸搜索识别"

    var id: String { rawValue }
    var title: String { DemoL10n.text(rawValue) }

    var subtitle: String {
        switch self {
        case .detection: DemoL10n.text("实时检测人脸多个关键点、轮廓和头部姿态，人脸遮挡检测Beta中")
        case .capture: DemoL10n.text("采集正脸并保存特征")
        case .verification: DemoL10n.text("选择已录入的 Face ID，开始身份验证。")
        case .liveness: DemoL10n.text("随机动作挑战与双模型静默检测")
        case .search: DemoL10n.text("RGB相机搜索识别，1:N搜索活体也用RGB相机")
        }
    }

    var icon: String {
        switch self {
        case .detection: "faceid"
        case .capture: "person.crop.square"
        case .verification: "checkmark.shield"
        case .liveness: "eye"
        case .search: "person.3.fill"
        }
    }
}
