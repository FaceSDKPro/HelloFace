import AVKit
import Darwin
import SwiftUI

/// Only a completed write can be offered for playback. Keep the original mute MP4 in the sandbox.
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

/// Create a player only after the user opts in. Dismissing the dialog keeps the saved file.
@MainActor
struct FaceFlowVideoPrompt: View {
    let video: FaceFlowVideo
    let close: () -> Void
    @Environment(\.scenePhase) private var scenePhase
    @State private var player: AVPlayer?
    @State private var failed = false

    var body: some View {
        Group {
            if let url = video.url, !failed {
                if let player, let item = player.currentItem {
                    Text(DemoL10n.text("预览视频")).font(.headline)
                    VideoPlayer(player: player)
                        .frame(height: 280)
                        .onAppear { player.play() }
                        .onDisappear { player.pause() }
                        .onReceive(item.publisher(for: \.status)) { status in
                            if status == .failed { failed = true }
                        }
                    Button(DemoL10n.text("关闭"), action: close)
                } else {
                    Text(DemoL10n.text("视频已保存。要预览吗？")).font(.headline)
                    Button(DemoL10n.text("预览视频")) { player = AVPlayer(url: url) }
                    Button(DemoL10n.text("暂不预览"), role: .cancel, action: close)
                }
            } else {
                Text(DemoL10n.text(failed ? "视频无法播放。" : "视频保存失败。"))
                Button(DemoL10n.text("关闭"), action: close)
            }
        }
        .onChange(of: scenePhase) { phase in
            if phase != .active { player?.pause() }
        }
    }
}
