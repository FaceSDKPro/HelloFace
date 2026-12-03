import SwiftUI

/// SwiftUI application entry creating the Demo home scene. Feature models own SDK instances for their own
/// lifetimes.
///
/// 创建 Demo 首页场景的 SwiftUI 应用入口，各能力模型按自身生命周期持有 SDK 实例。
@main
struct HiFaceDemoApp: App {
    var body: some Scene {
        WindowGroup { DemoHomeView() }
    }
}
