import Combine
import SwiftUI

/// SwiftUI application entry creating the Demo home scene. Feature models own SDK instances for their own
/// lifetimes.
///
/// 创建 Demo 首页场景的 SwiftUI 应用入口，各能力模型按自身生命周期持有 SDK 实例。
@main
@MainActor
struct HiFaceDemoApp: App {
    @UIApplicationDelegateAdaptor(DemoAppDelegate.self) private var appDelegate

    var body: some Scene {
        WindowGroup { DemoHomeView() }
    }
}

final class DemoAppDelegate: NSObject, UIApplicationDelegate {
    func application(_ application: UIApplication, configurationForConnecting session: UISceneSession,
                     options: UIScene.ConnectionOptions) -> UISceneConfiguration {
        let configuration = UISceneConfiguration(name: nil, sessionRole: session.role)
        if session.role == .windowApplication { configuration.delegateClass = DemoCameraScene.self }
        return configuration
    }
}

/// UIKit reports the orientation of this window even on a 180° turn or in a narrow iPad window.
///
/// UIKit 在旋转 180° 或使用 iPad 窄窗口时也会提供当前窗口的实际界面方向。
final class DemoCameraScene: NSObject, UIWindowSceneDelegate, ObservableObject {
    @Published private(set) var orientation: UIInterfaceOrientation = .portrait
    private var orientationUpdates: AnyCancellable?

    func scene(_ scene: UIScene, willConnectTo session: UISceneSession, options: UIScene.ConnectionOptions) {
        guard let windowScene = scene as? UIWindowScene, windowScene.traitCollection.userInterfaceIdiom == .pad else { return }
        if #available(iOS 16.0, *) {
            orientationUpdates = windowScene.publisher(for: \.effectiveGeometry, options: [.new])
                .receive(on: RunLoop.main)
                .sink { [weak self, weak windowScene] _ in self?.updateOrientation(windowScene) }
        } else {
            // iOS 15 has no observable scene geometry. Re-read the window on a turn and after its transition.
            //
            // iOS 15 没有可观察的场景几何信息，设备转动时及界面旋转完成后重新读取窗口方向。
            UIDevice.current.beginGeneratingDeviceOrientationNotifications()
            orientationUpdates = NotificationCenter.default.publisher(for: UIDevice.orientationDidChangeNotification)
                .handleEvents(receiveCancel: { UIDevice.current.endGeneratingDeviceOrientationNotifications() })
                .receive(on: RunLoop.main)
                .sink { [weak self, weak windowScene] _ in
                    guard let windowScene else { return }
                    self?.updateOrientation(windowScene)
                    windowScene.keyWindow?.rootViewController?.transitionCoordinator?.animate(alongsideTransition: nil) { _ in
                        self?.updateOrientation(windowScene)
                    }
                }
        }
        updateOrientation(windowScene)
    }

    func sceneDidDisconnect(_ scene: UIScene) {
        orientationUpdates = nil
    }

    func sceneDidBecomeActive(_ scene: UIScene) {
        updateOrientation(scene)
    }

    func windowScene(_ windowScene: UIWindowScene, didUpdate previousCoordinateSpace: UICoordinateSpace,
                     interfaceOrientation previousInterfaceOrientation: UIInterfaceOrientation,
                     traitCollection previousTraitCollection: UITraitCollection) {
        updateOrientation(windowScene)
    }

    private func updateOrientation(_ scene: UIScene?) {
        guard let current = (scene as? UIWindowScene)?.interfaceOrientation,
              current != .unknown, current != orientation else { return }
        orientation = current
    }
}
