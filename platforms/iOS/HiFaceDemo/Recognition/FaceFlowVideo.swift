import AVKit
import Darwin
import SwiftUI

/// Offer the original silent MP4 only after the sandbox write completes.
struct FaceFlowVideo: Sendable {
    let url: URL?

    static func save(_ mp4: Data?) async -> FaceFlowVideo {
        guard let mp4, !mp4.isEmpty else { return FaceFlowVideo(url: nil) }
        do {
            let manager = FileManager.default
            var folder = try manager.url(for: .applicationSupportDirectory, in: .userDomainMask,
                                         appropriateFor: nil, create: true)
                .appendingPathComponent("face-videos", isDirectory: true)
            try manager.createDirectory(at: folder, withIntermediateDirectories: true)
            var attributes = URLResourceValues()
            attributes.isExcludedFromBackup = true
            try folder.setResourceValues(attributes)
            let file = folder.appendingPathComponent("HiFace-\(UUID().uuidString).mp4")
            try mp4.write(to: file, options: [.atomic, .completeFileProtection])
            removeExpired(in: folder, keeping: file, now: Date())
            return FaceFlowVideo(url: file)
        } catch {
            return FaceFlowVideo(url: nil)
        }
    }

    /// Only this store's regular files are eligible. Cleanup errors leave the completed save intact.
    static func removeExpired(in folder: URL, keeping saved: URL, now: Date) {
        let manager = FileManager.default
        let cutoff = now.addingTimeInterval(-31 * 24 * 60 * 60)
        guard folder.lastPathComponent == "face-videos",
              let directory = try? manager.attributesOfItem(atPath: folder.path),
              directory[.type] as? FileAttributeType == .typeDirectory,
              let names = try? manager.contentsOfDirectory(atPath: folder.path) else { return }
        for name in names where name != saved.lastPathComponent {
            guard name.hasPrefix("HiFace-"), name.hasSuffix(".mp4"),
                  UUID(uuidString: String(name.dropFirst(7).dropLast(4))) != nil else { continue }
            let file = folder.appendingPathComponent(name)
            guard let attributes = try? manager.attributesOfItem(atPath: file.path),
                  attributes[.type] as? FileAttributeType == .typeRegular,
                  let modified = attributes[.modificationDate] as? Date,
                  modified.timeIntervalSince1970 > 0, modified < cutoff else { continue }
            _ = unlink(file.path)
        }
    }
}

/// Use the system share sheet on iOS 15 and later.
private struct VideoShareSheet: UIViewControllerRepresentable {
    let url: URL

    func makeUIViewController(context: Context) -> UIActivityViewController {
        UIActivityViewController(activityItems: [url], applicationActivities: nil)
    }

    func updateUIViewController(_ controller: UIActivityViewController, context: Context) {}
}

/// Keep a full tap area around the text and distinguish the destructive action.
private struct VideoActionStyle: ButtonStyle {
    @ScaledMetric(relativeTo: .subheadline) private var labelSize: CGFloat = 14

    func makeBody(configuration: Configuration) -> some View {
        let tint = configuration.role == .destructive ? Color.red : DemoTheme.contentAccent
        configuration.label
            .font(.system(size: labelSize, weight: .medium))
            .foregroundStyle(tint)
            .lineLimit(1)
            .minimumScaleFactor(0.75)
            .padding(.horizontal, 8)
            .frame(minWidth: 64, minHeight: 48)
            .contentShape(Rectangle())
            .background(tint.opacity(configuration.isPressed ? 0.10 : 0),
                        in: RoundedRectangle(cornerRadius: 8))
    }
}

/// Keep the recording available after previewing or dismissing the share sheet.
@MainActor
struct FaceFlowVideoPrompt: View {
    let video: FaceFlowVideo
    let close: () -> Void
    @Environment(\.scenePhase) private var scenePhase
    @State private var player: AVPlayer?
    @State private var sharing = false
    @State private var errorMessage: String?

    var body: some View {
        Group {
            if let url = video.url, errorMessage == nil {
                if let player, let item = player.currentItem {
                    Text(DemoL10n.text("预览视频")).font(.headline)
                    VideoPlayer(player: player)
                        .frame(height: 280)
                        .onAppear { player.play() }
                        .onDisappear { player.pause() }
                        .onReceive(item.publisher(for: \.status)) { status in
                            if status == .failed { errorMessage = DemoL10n.text("视频无法播放。") }
                        }
                    Button(DemoL10n.text("返回")) { self.player = nil }
                } else {
                    HStack {
                        Text(DemoL10n.text("视频已录制，请选择操作")).font(.headline)
                        Spacer()
                        DemoCameraButton(icon: "xmark", label: DemoL10n.text("关闭"), action: close)
                    }
                    HStack(spacing: 0) {
                        Button(DemoL10n.text("删除"), role: .destructive) {
                            if unlink(url.path) == 0 { close() }
                            else { errorMessage = DemoL10n.text("视频删除失败。") }
                        }
                        Spacer(minLength: 0)
                        Button(DemoL10n.text("预览")) { player = AVPlayer(url: url) }
                        Button(DemoL10n.text("分享")) { sharing = true }
                    }
                    .buttonStyle(VideoActionStyle())
                    .sheet(isPresented: $sharing) { VideoShareSheet(url: url) }
                }
            } else {
                Text(errorMessage ?? DemoL10n.text("视频保存失败。"))
                Button(DemoL10n.text("关闭"), action: close)
            }
        }
        .onChange(of: scenePhase) { phase in
            if phase != .active { player?.pause() }
        }
    }
}
