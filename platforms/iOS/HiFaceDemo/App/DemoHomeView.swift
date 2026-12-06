import SwiftUI
import UIKit
import Darwin
import os

/// Feature-navigation home composing independently owned Demo screens and version/support links. Camera
/// and SDK lifetimes belong to the selected feature models.
///
/// 组合独立 Demo 功能页及版本/支持链接的导航首页，相机和 SDK 生命周期归属所选能力模型。
@MainActor
struct DemoHomeView: View {
    @Environment(\.openURL) private var openURL
    @Environment(\.horizontalSizeClass) private var horizontalSizeClass
    @Environment(\.dynamicTypeSize) private var dynamicTypeSize
    @State private var websiteToast: UUID?
    private let website = URL(string: "https://helloface.pages.dev/")!

    private var aboutTitle: String {
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "—"
        return DemoL10n.text("关于 HelloFace SDK {0}", [version])
    }

    private var websiteMessage: String {
        DemoL10n.text("更多：{0}", [website.absoluteString])
    }

    var body: some View {
        NavigationView {
            ScrollView {
                VStack(alignment: .leading, spacing: 0) {
                    HStack {
                        VStack(alignment: .leading, spacing: 2) {
                            Text("HiFace SDK").font(.title2.weight(.bold))
                            Text(DemoL10n.text("离线｜数据安全｜高效"))
                                .font(.caption)
                                .foregroundStyle(DemoTheme.secondaryTextOnDark)
                        }
                        Spacer()
                        Button { openWebsite() } label: {
                            Image(systemName: "info.circle")
                                .font(.title3)
                                .frame(width: 44, height: 44)
                                .background(DemoTheme.homeSurface, in: Circle())
                        }
                        .accessibilityLabel(aboutTitle)
                    }
                    Text(DemoDeviceInfo.copyText)
                        .font(.caption)
                        .foregroundStyle(DemoTheme.secondaryTextOnDark)
                        .multilineTextAlignment(.trailing)
                        .frame(maxWidth: .infinity, alignment: .trailing)
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.trailing, 4)
                        .padding(.top, 11)
                        .padding(.bottom, 12)
                        .contentShape(Rectangle())
                        .onLongPressGesture(minimumDuration: 0.5) { copyDeviceInfo() }
                        .accessibilityAction(named: Text(DemoL10n.text("复制设备信息"))) {
                            copyDeviceInfo()
                        }
                    let twoColumns = horizontalSizeClass == .regular && !dynamicTypeSize.isAccessibilitySize
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 12), count: twoColumns ? 2 : 1), spacing: 11) {
                        NavigationLink(destination: LazyDestination { CameraDemoView(mode: .detection) }) {
                            DemoCard(title: CameraDemoMode.detection.title, subtitle: CameraDemoMode.detection.subtitle, icon: CameraDemoMode.detection.icon)
                                .accessibilityIdentifier("demo.feature.\(CameraDemoMode.detection.id)")
                        }
                        NavigationLink(destination: FaceRecognitionView()) {
                            DemoCard(title: DemoL10n.text("人脸识别"), subtitle: DemoL10n.text("通过相机进行 1:1 人脸识别与活体检测"), icon: "checkmark.shield")
                                .accessibilityIdentifier("demo.feature.recognition")
                        }
                        NavigationLink(destination: LazyDestination { CameraDemoView(mode: .search) }) {
                            DemoCard(title: CameraDemoMode.search.title, subtitle: CameraDemoMode.search.subtitle, icon: CameraDemoMode.search.icon)
                                .accessibilityIdentifier("demo.feature.\(CameraDemoMode.search.id)")
                        }
                        NavigationLink(destination: LazyDestination { StaticFaceComparisonView() }) {
                            DemoCard(title: DemoL10n.text("静态人脸 1:1 对比"), subtitle: DemoL10n.text("比对两张图片中的人脸"), icon: "photo.on.rectangle.angled")
                        }
                        NavigationLink(destination: LazyDestination { FaceImageSearchView() }) {
                            DemoCard(title: DemoL10n.text("图片人脸搜索识别"), subtitle: DemoL10n.text("检测图片中的多个人脸并搜索人脸库"), icon: "person.crop.rectangle.stack")
                        }
                        NavigationLink(destination: LazyDestination { CameraSettingsView() }) {
                            DemoCard(title: DemoL10n.text("SDK参数设置"), subtitle: DemoL10n.text("设置分析分辨率与坐标镜像"), icon: "slider.horizontal.3")
                        }
                    }
                    .buttonStyle(.plain)
                    Button(aboutTitle) { openWebsite() }
                        .font(.caption)
                        .foregroundStyle(DemoTheme.secondaryTextOnDark)
                        .frame(maxWidth: .infinity, minHeight: 44)
                        .padding(.top, 14)
                }
                .padding(.horizontal, 20)
                .padding(.top, 16)
                .padding(.bottom, 20)
            }
            .background(DemoTheme.homeBackground.ignoresSafeArea())
            .foregroundStyle(DemoTheme.homeText)
            .buttonStyle(.plain)
            .navigationBarHidden(true)
            .overlay(alignment: .bottom) {
                if websiteToast != nil {
                    Text(websiteMessage)
                        .font(.footnote)
                        .multilineTextAlignment(.center)
                        .padding(12)
                        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 12))
                        .padding(16)
                        .allowsHitTesting(false)
                }
            }
            .task(id: websiteToast) {
                guard websiteToast != nil else { return }
                try? await Task.sleep(nanoseconds: 3_000_000_000)
                if !Task.isCancelled { websiteToast = nil }
            }
            .preferredColorScheme(.dark)
        }
        .navigationViewStyle(.stack)
    }

    private func openWebsite() {
        websiteToast = nil
        openURL(website) { accepted in
            if !accepted {
                websiteToast = UUID()
            }
        }
    }

    private func copyDeviceInfo() {
        let value = DemoDeviceInfo.copyText
        DemoDeviceInfo.logger.info("\(value, privacy: .public)")
        UIPasteboard.general.string = value
        UINotificationFeedbackGenerator().notificationOccurred(.success)
    }
}

/// Device diagnostics are for the Demo home screen only; hardware model approximates Android's Board
/// field.
///
/// 设备诊断信息仅用于 Demo 主页；硬件型号是 Android Board 的近似字段。
@MainActor
private enum DemoDeviceInfo {
    static let values: [String] = {
        #if targetEnvironment(simulator)
        let model = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"]
            ?? hardwareValue("hw.machine", fallback: UIDevice.current.model)
        #else
        let model = hardwareValue("hw.machine", fallback: UIDevice.current.model)
        #endif
        return [
            UIDevice.current.systemVersion, model, hardwareValue("hw.model", fallback: "-")
        ]
    }()
    static let copyText = values.joined(separator: "/")
    static let logger = Logger(subsystem: Bundle.main.bundleIdentifier ?? "com.hiface.demo", category: "DeviceInfo")

    private static func hardwareValue(_ name: String, fallback: String) -> String {
        var size = 0
        guard sysctlbyname(name, nil, &size, nil, 0) == 0, size > 0 else { return fallback }
        var buffer = [CChar](repeating: 0, count: size)
        let result = buffer.withUnsafeMutableBufferPointer {
            sysctlbyname(name, $0.baseAddress, &size, nil, 0)
        }
        guard result == 0, let end = buffer.firstIndex(of: 0) else { return fallback }
        let value = String(decoding: buffer[..<end].map { UInt8(bitPattern: $0) }, as: UTF8.self)
        return value.isEmpty ? fallback : value
    }
}

/// Avoid creating cameras or Native Sessions when iOS 15 constructs destination screens early.
///
/// 避免 iOS 15 提前构造目标页面时创建相机或 Native Session。
struct LazyDestination<Content: View>: View {
    private let content: () -> Content

    init(@ViewBuilder content: @escaping () -> Content) { self.content = content }
    var body: some View { content() }
}

/// Accessible feature-navigation card sharing the home theme, icon sizing, and localized title/subtitle
/// layout.
///
/// 共用首页主题、图标尺寸及本地化标题/副标题布局的无障碍功能导航卡片。
private struct DemoCard: View {
    let title: String
    let subtitle: String
    let icon: String
    @ScaledMetric(relativeTo: .body) private var iconSize = 36

    var body: some View {
        HStack(spacing: 11) {
            Image(systemName: icon)
                .font(.title3.weight(.medium))
                .symbolRenderingMode(.monochrome)
                .frame(width: iconSize, height: iconSize)
                .foregroundStyle(DemoTheme.homeText)
                .background(DemoTheme.homeSurface, in: RoundedRectangle(cornerRadius: 12))
                .overlay(RoundedRectangle(cornerRadius: 12).stroke(DemoTheme.homeBorder))
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.callout.weight(.semibold))
                    .fixedSize(horizontal: false, vertical: true)
                Text(subtitle)
                    .font(.footnote)
                    .foregroundStyle(DemoTheme.secondaryTextOnDark)
                    .multilineTextAlignment(.leading)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            Image(systemName: "chevron.right")
                .font(.caption.weight(.semibold))
                .foregroundStyle(DemoTheme.homeArrow)
                .frame(width: 28, height: 28)
                .background(DemoTheme.homeArrowSurface, in: Circle())
                .accessibilityHidden(true)
        }
        .padding(.horizontal, 11)
        .padding(.vertical, 9)
        .frame(minHeight: 68)
        .background(DemoTheme.homeSurface, in: RoundedRectangle(cornerRadius: 14))
        .overlay(RoundedRectangle(cornerRadius: 14).stroke(DemoTheme.homeBorder))
        .contentShape(RoundedRectangle(cornerRadius: 14))
        .accessibilityElement(children: .combine)
    }
}
