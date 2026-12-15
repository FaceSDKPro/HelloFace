import SwiftUI
import UIKit
import HiFace

/// Recognition-menu UI for independent liveness and reference-based verification. Keep separate option
/// drafts, snapshot each navigation request, and accept a camera result only for that request ID. Album
/// references use the same explicit sample-confirmation path as camera capture.
///
/// 独立活体与参考人脸验证的识别主页；分别保存选项草稿，导航时固定请求快照，并仅接收匹配请求 ID 的相机结果；相册基准复用相机采集的明确确认流程。
@MainActor
struct FaceRecognitionView: View {
    @Environment(\.dismiss) private var dismiss
    // Keep separate option drafts for verification and standalone liveness.
    @State private var verification = FaceFlowOptions()
    @State private var liveness = FaceFlowOptions()

    @State private var references: [String] = []
    // Reload thumbnails even when a saved replacement keeps the same Face ID.
    @State private var photoRevision = 0
    @State private var referenceError: String?

    // A request snapshots the options and reference ID for the next camera destination.
    @State private var request: FaceFlowRequest?
    // Show this result inline after the camera screen returns.
    @State private var result: FaceFlowInlineResult?
    @State private var video: FaceFlowVideo?
    @State private var deletingReference: ReferenceDeletion?

    @State private var pickingReference = false
    // The page cancels extraction on exit. The confirmation owns only the staged sample.
    @State private var albumExtraction: Task<Void, Never>?
    // Reuse the camera capture model only for its staged sample and confirmation/save behavior.
    @State private var albumConfirmation: CameraDemoModel?
    @State private var albumError: String?

    var body: some View {
        ScrollViewReader { scroll in
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                recognitionCard(bottomPadding: 6) {
                    Text(DemoL10n.text("1:1人脸验证+活体检测")).font(.headline).padding(.bottom, 7)
                    FaceFlowOptionsEditor(options: $verification, standalone: false)
                    Text(DemoL10n.text(references.isEmpty ? "暂无已录入的人脸。" : "点击头像开始验证，长按删除（左右滑动列表）"))
                        .font(.caption).foregroundStyle(DemoTheme.contentSecondaryText)
                    if !references.isEmpty { referenceList }
                    HStack(spacing: 16) {
                        Button {
                            albumError = nil
                            pickingReference = true
                        } label: {
                            Text(DemoL10n.text("相册添加")).frame(maxWidth: .infinity, minHeight: 42).contentShape(Rectangle())
                        }
                        NavigationLink(destination: LazyDestination { CameraDemoView(mode: .capture) }) {
                            Text(DemoL10n.text("相机录入")).frame(maxWidth: .infinity, minHeight: 42).contentShape(Rectangle())
                        }
                    }
                    .buttonStyle(.plain).font(.headline.bold()).foregroundStyle(DemoTheme.homeBackground)
                    if let referenceError {
                        Text(DemoL10n.text("读取参考人脸失败")).font(.footnote.bold()).foregroundStyle(.red)
                        Text(referenceError).font(.footnote).foregroundStyle(.red)
                    }
                    if albumExtraction != nil { ProgressView() }
                    if let albumError { Text(albumError).font(.footnote).foregroundStyle(.red) }
                }
                recognitionCard {
                    Text(DemoL10n.text("独立活体检测")).font(.headline)
                    FaceFlowOptionsEditor(options: $liveness, standalone: true)
                    Button {
                        startFlow(liveness)
                    } label: {
                        Text(DemoL10n.text("开始活体检测"))
                            .foregroundStyle(Color.white)
                            .frame(maxWidth: .infinity, minHeight: 34)
                    }.buttonStyle(.borderedProminent)
                }
                if let result {
                    recognitionCard {
                        HStack(alignment: .center, spacing: 12) {
                            Text(result.message).font(.subheadline).foregroundStyle(result.outcome.color)
                                .frame(maxWidth: .infinity, alignment: .leading)
                            if let frame = result.frame {
                                // Use the fitted image's bounds so card padding starts at the visible edge.
                                let scale = min(160 / frame.size.width, 120 / frame.size.height)
                                Image(uiImage: frame).resizable().scaledToFit()
                                    .frame(width: frame.size.width * scale, height: frame.size.height * scale)
                                    .accessibilityLabel(DemoL10n.text("检测结束时的相机画面"))
                            }
                        }
                    }
                    .id("recognition.result")
                    .accessibilityElement(children: .contain)
                    .accessibilityIdentifier("recognition.result")
                }
            }.padding(.horizontal, 12).padding(.vertical, 10)
        }
        .onChange(of: result?.id) { _ in
            if result != nil { scroll.scrollTo("recognition.result", anchor: .top) }
        }
        .onAppear {
            if result != nil { scroll.scrollTo("recognition.result", anchor: .top) }
        }
        }
        .disabled(albumExtraction != nil || albumConfirmation != nil)
        .accessibilityHidden(albumConfirmation != nil)
        .overlay {
            if let model = albumConfirmation {
                CaptureConfirmation(model: model, onRetry: {
                    albumConfirmation = nil
                    pickingReference = true
                }, onClose: {
                    albumConfirmation = nil
                    reloadReferences()
                })
                .accessibilityAddTraits(.isModal)
            }
        }
        .sheet(isPresented: $pickingReference) {
            FacePhotoPicker(maximumPixelSize: FacePhotoPicker.imageSearchMaximumPixelSize, onCompletion: pickedReference)
        }
        .background(DemoTheme.content.ignoresSafeArea())
        .foregroundStyle(Color.primary)
        .tint(DemoTheme.contentAccent)
        .navigationTitle(DemoL10n.text("人脸识别"))
        .navigationBarTitleDisplayMode(.inline)
        .navigationBarBackButtonHidden(true)
        .toolbar {
            ToolbarItem(placement: .principal) {
                Text(DemoL10n.text("人脸识别"))
                    .font(.headline)
                    .foregroundStyle(Color.white)
            }
            ToolbarItem(placement: .navigationBarLeading) {
                Button(action: {
                    if albumConfirmation != nil { albumConfirmation = nil } else { dismiss() }
                }) {
                    Image(systemName: "chevron.left")
                        .foregroundStyle(Color.white)
                }
                .offset(x: -4)
                .accessibilityLabel(DemoL10n.text("返回"))
            }
        }
        .recognitionNavigationAppearance()
        .preferredColorScheme(.light)
        .onAppear(perform: reloadReferences)
        .onDisappear {
            albumExtraction?.cancel()
            albumExtraction = nil
            albumConfirmation = nil
            video = nil
        }
        .demoDialog(isPresented: video != nil, onDismiss: { video = nil }) {
            if let video {
                FaceFlowVideoPrompt(video: video) { self.video = nil }
            }
        }
        .alert(item: $deletingReference) { reference in
            Alert(title: Text(DemoL10n.text("删除这条人脸？")),
                message: Text(DemoL10n.text("Face ID：{0}\n\n删除后需重新录入。", [reference.faceID])),
                primaryButton: .destructive(Text(DemoL10n.text("删除"))) {
                    deleteReference(reference.faceID)
                }, secondaryButton: .cancel(Text(DemoL10n.text("取消"))))
        }
        .background {
            NavigationLink(isActive: Binding(get: { request != nil }, set: { if !$0 { cameraDidReturn() } })) {
                LazyDestination {
                    if let request {
                        CameraDemoView(mode: request.faceID == nil ? .liveness : .verification,
                            flowActions: request.options.actions, flowSilentLiveness: request.options.silent,
                            flowRecordVideo: request.options.recordVideo,
                            verificationReferenceID: request.faceID, onFaceFlowResult: { returned, mp4 in
                                // A late callback can arrive after the user has opened another camera run.
                                guard self.request?.id == request.id, result == nil else { return }
                                result = returned
                                if request.options.recordVideo, returned.outcome == .passed {
                                    Task {
                                        let saved = await FaceFlowVideo.save(mp4)
                                        guard result?.id == returned.id else { return }
                                        video = saved
                                    }
                                }
                            }).id(request.id)
                    }
                }
            } label: { EmptyView() }
        }
    }

    /// Tap starts verification with that Face ID. The context menu captures the ID for deletion.
    private var referenceList: some View {
        ScrollView(.horizontal, showsIndicators: true) {
            LazyHStack(alignment: .top, spacing: 14) {
                ForEach(references, id: \.self) { faceID in
                    Button {
                        startFlow(verification, faceID: faceID)
                    } label: {
                        VStack(spacing: 8) {
                            FacePhotoThumbnail(faceID: faceID, library: .reference, revision: photoRevision,
                                               diameter: 64, circular: true)
                            Text(faceID).font(.caption2).lineLimit(2).multilineTextAlignment(.center)
                        }
                        .frame(width: 80).padding(.vertical, 2).contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .contextMenu {
                        Button(role: .destructive) { deletingReference = ReferenceDeletion(faceID: faceID) } label: {
                            Label(DemoL10n.text("删除"), systemImage: "trash")
                        }
                    }
                    .accessibilityLabel(DemoL10n.text("验证 {0}，长按删除", [faceID]))
                    .accessibilityAction(named: Text(DemoL10n.text("删除"))) {
                        deletingReference = ReferenceDeletion(faceID: faceID)
                    }
                }
            }
        }
        .id(references.first)
    }

    /// Reload confirmed references and thumbnails while keeping the inline camera result.
    private func reloadReferences() {
        #if DEBUG
        if let ids = ProcessInfo.processInfo.environment["HIFACE_UI_TEST_REFERENCE_IDS"] {
            references = ids.components(separatedBy: ",")
            return
        }
        #endif
        do {
            references = try DemoFaceStore.faceIDs()
            photoRevision &+= 1
            referenceError = nil
        } catch {
            referenceError = error.localizedDescription
        }
    }

    /// Extract a selected album photo into a temporary capture model and check cancellation before showing
    /// confirmation. The page owns this task and cancels it on exit; extraction itself never saves a
    /// reference. A nil selection means the picker was dismissed.
    ///
    /// 将所选相册照片提取到临时采集模型，检查取消后才显示确认；任务由页面持有并在离页取消，提取本身不保存基准。
    private func pickedReference(_ selection: Result<HiFaceRGBAImage, HiFaceError>?) {
        pickingReference = false
        guard let selection else { return }
        albumExtraction = Task {
            do {
                let image = try selection.get()
                let model = CameraDemoModel(mode: .capture)
                try await model.prepareAlbumReference(image)
                try Task.checkCancellation()
                albumConfirmation = model
            } catch {
                if !Task.isCancelled { albumError = DemoErrorPresentation.message(for: error) }
            }
            if !Task.isCancelled { albumExtraction = nil }
        }
    }

    /// Validate the selected action draft, clear the old display result, and snapshot a new request. A
    /// reference ID selects verification; an absent ID selects standalone liveness.
    ///
    /// 校验动作草稿、清除旧展示结果并固定新请求快照；提供参考 ID 时进入验证，未提供时进入独立活体。
    private func startFlow(_ options: FaceFlowOptions, faceID: String? = nil) {
        guard options.valid else { return }
        result = nil
        request = FaceFlowRequest(options: options, faceID: faceID)
    }

    /// Release the pending navigation request. If the user returned without a terminal callback, publish
    /// cancellation rather than leaving the previous result visible as the latest run.
    ///
    /// 释放待返回的导航请求；用户未收到终态回调就返回时，展示取消状态，避免将上次结果误作最新流程结果。
    private func cameraDidReturn() {
        guard request != nil else { return }
        self.request = nil
        if result == nil {
            result = FaceFlowInlineResult(message: DemoL10n.text("检测已取消"), outcome: .canceled)
        }
    }

    /// Remove the confirmed Face ID first, then remove its display thumbnail asynchronously.
    private func deleteReference(_ faceID: String) {
        do {
            try DemoFaceStore.delete(faceID: faceID)
            references.removeAll { $0 == faceID }
            Task { await FacePhotoStore.remove(faceID: faceID, library: .reference) }
        } catch {
            result = FaceFlowInlineResult(message: [DemoL10n.text("删除失败"), error.localizedDescription]
                .joined(separator: "\n"), outcome: .error)
        }
    }

    private func recognitionCard<Content: View>(
        bottomPadding: CGFloat = 14, @ViewBuilder content: () -> Content
    ) -> some View {
        VStack(alignment: .leading, spacing: 11, content: content)
            .frame(maxWidth: .infinity, alignment: .leading).padding([.top, .horizontal], 14).padding(.bottom, bottomPadding)
            .foregroundStyle(DemoTheme.contentText)
            .background(Color.white, in: RoundedRectangle(cornerRadius: 16))
            .overlay(RoundedRectangle(cornerRadius: 16).stroke(Color.black.opacity(0.08)).allowsHitTesting(false))
    }
}

/// Demo presentation result for liveness or verification, including errors and cancellation.
///
/// 活体或验证流程的 Demo 展示结果，也包含技术错误与取消状态。
struct FaceFlowInlineResult {
    /// Inline Demo result status, including errors and cancellation in addition to SDK pass/reject
    /// outcomes.
    ///
    /// Demo 行内结果状态，除 SDK 通过/拒绝外还包含错误和取消。
    enum Outcome {
        case passed, rejected, error, canceled

        var color: Color {
            switch self {
            case .passed: DemoTheme.contentAccent
            case .canceled: DemoTheme.contentSecondaryText
            case .rejected, .error: .red
            }
        }
    }

    // A fresh ID also scrolls to the result when two consecutive runs produce identical text.
    let id = UUID()
    let message: String
    let outcome: Outcome
    let frame: UIImage?

    // Decode once for the inline card. A malformed image leaves the text result available.
    init(message: String, outcome: Outcome, frameJPEG: Data? = nil) {
        self.message = message
        self.outcome = outcome
        frame = frameJPEG.flatMap { UIImage(data: $0) }
    }
}

/// Identifiable Face ID captured by the delete-confirmation alert so later list changes do not change its
/// target.
///
/// 删除确认弹窗固定的可标识 Face ID，避免后续列表变化改变删除目标。
private struct ReferenceDeletion: Identifiable {
    let faceID: String
    var id: String { faceID }
}

/// A value snapshot prevents UI edits from changing a running camera request.
///
/// 活体与验证共用的值快照，避免 UI 编辑改变运行中的相机请求。
private struct FaceFlowRequest {
    let id = UUID()
    let options: FaceFlowOptions
    // Verification carries a confirmed Face ID. Standalone liveness leaves it nil.
    let faceID: String?
}

/// Shared liveness and recording options for standalone liveness and 1:1 verification.
///
/// 独立活体与 1:1 验证共用的活体和录像选项。
private struct FaceFlowOptions {
    var silent = true
    var enabled = true
    var recordVideo = false
    // The flags follow order below. Blink and nod are selected by default.
    var selected = [true, false, false, true]
    static let order: [FaceAction] = [.blink, .openMouth, .shakeHead, .nodHead]

    /// Take the selected actions in prompt order. A disabled challenge supplies an empty list.
    var actions: [FaceAction] {
        guard enabled else { return [] }
        return Self.order.enumerated().compactMap { selected[$0.offset] ? $0.element : nil }
    }

    /// An enabled challenge requires at least one selected action before navigation.
    var valid: Bool { !enabled || selected.contains(true) }
}

/// Shared editor for independent liveness and verification drafts. Standalone liveness keeps passive
/// liveness enabled while the selected actions remain editable.
///
/// 独立活体与验证草稿共用的编辑器；独立活体始终启用静默活体，同时允许编辑所选动作。
private struct FaceFlowOptionsEditor: View {
    @Binding var options: FaceFlowOptions
    // The standalone card hides the passive-liveness switch because its camera flow always uses it.
    let standalone: Bool
    private let titles = ["眨眼", "张嘴", "摇头", "点头"]

    private var passiveLivenessLabel: some View {
        VStack(alignment: .leading, spacing: 3.3) {
            Text(DemoL10n.text("静默活体")).font(.subheadline.bold())
            Text(DemoL10n.text(standalone
                ? "始终开启，无需指定动作即可检测是否为真人。" : "检测是否为真人，无需指定动作"))
                .font(.caption).foregroundStyle(DemoTheme.contentSecondaryText)
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 11) {
            if standalone {
                passiveLivenessLabel
            } else {
                Toggle(isOn: $options.silent) {
                    passiveLivenessLabel
                }
            }
            Toggle(isOn: $options.enabled) {
                VStack(alignment: .leading, spacing: 3.3) {
                    Text(DemoL10n.text("动作活体")).font(.subheadline.bold())
                    Text(DemoL10n.text("勾选需要完成的动作")).font(.caption).foregroundStyle(DemoTheme.contentSecondaryText)
                }
            }
            if options.enabled {
                if !options.valid {
                    Text(DemoL10n.text("请至少勾选一个动作")).font(.caption).foregroundStyle(.red)
                }
                HStack(spacing: 6) {
                    ForEach(titles.indices, id: \.self) { index in
                        Button { options.selected[index].toggle() } label: {
                            VStack(spacing: 3) {
                                Image(systemName: options.selected[index] ? "checkmark.square.fill" : "square")
                                    .foregroundStyle(options.selected[index] ? DemoTheme.contentAccent : DemoTheme.contentSecondaryText)
                                Text(DemoL10n.text(titles[index]))
                                    .font(.caption2).lineLimit(1).minimumScaleFactor(0.65)
                                    .foregroundStyle(DemoTheme.contentText)
                            }
                            .frame(maxWidth: .infinity, minHeight: 40)
                        }.buttonStyle(.plain)
                        .accessibilityLabel(DemoL10n.text(titles[index]))
                        .accessibilityAddTraits(options.selected[index] ? .isSelected : [])
                    }
                }
            } else {
                Text(DemoL10n.text(standalone || options.silent
                    ? "正对镜头即可，无需做指定动作。" : "仅进行 1:1 人脸比对，不进行活体检测。"))
                    .font(.caption).foregroundStyle(DemoTheme.contentSecondaryText).padding(10)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(DemoTheme.contentAccent.opacity(0.06), in: RoundedRectangle(cornerRadius: 10))
            }
            Toggle(isOn: $options.recordVideo) {
                VStack(alignment: .leading, spacing: 3.3) {
                    Text(DemoL10n.text("录制视频")).font(.subheadline.bold())
                    Text(DemoL10n.text("将识别检测过程录制无声音视频"))
                        .font(.caption).foregroundStyle(DemoTheme.contentSecondaryText)
                }
            }
            .accessibilityIdentifier(standalone ? "liveness.recordVideo" : "verification.recordVideo")
        }
    }
}

private extension View {
    @ViewBuilder
    func recognitionNavigationAppearance() -> some View {
        if #available(iOS 16.0, *) {
            self
                .toolbarBackground(DemoTheme.homeBackground, for: .navigationBar)
                .toolbarBackground(.visible, for: .navigationBar)
                .toolbarColorScheme(.dark, for: .navigationBar)
        } else {
            self
        }
    }
}
