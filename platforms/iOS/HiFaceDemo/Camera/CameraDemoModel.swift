import AVFoundation
import Foundation
import HiFace
import SwiftUI

/// Demo screen state; FaceFlowOutcome and FaceSearchEndReason still represent SDK business outcomes.
///
/// Demo 页面状态；SDK 的业务终态仍由 `FaceFlowOutcome` 和 `FaceSearchEndReason` 表达。
enum CameraDemoPhase: Equatable {
    case preparing
    case selectingReference
    case running
    case completed
    case failed
    case needsReference

    /// Only these phases resume processing when the camera returns.
    var needsCameraFlow: Bool { self == .preparing || self == .running }
}

/// Main-actor coordinator shared by detection, capture, liveness, verification, and camera search. Owns the
/// SDK, camera pipeline, request/session handles, and UI state; feature views supply presentation.
///
/// Camera readiness gates SDK starts. Leaving the page cancels work and closes search; background
/// suspension retains the search session for resume. Captured features are drafts until the user confirms a
/// save, and SDK outcomes remain the source of acceptance decisions.
///
/// 检测、采集、活体、验证及相机搜索共用的主 actor 协调器，持有 SDK、相机管线、请求/会话句柄与 UI 状态；各能力 View 负责展示。
///
/// 相机就绪后才启动 SDK；离页取消任务并关闭搜索，切后台则保留搜索会话供恢复。采集特征须经用户确认后保存，通过与拒绝以 SDK 终态为准。
@MainActor
final class CameraDemoModel: ObservableObject {
    // Demo countdown duration for the final stable-capture prompt, expressed in milliseconds.
    private static let captureStableCountdownMilliseconds: Int64 = 700

    // MARK: - Published presentation state
    // 公开的展示状态。

    @Published var detection: FaceDetectionResult?
    @Published private(set) var detectionPhoto: CGImage?

    // The primary face comes first. Pitch, yaw and roll must each be strictly between -20° and 20°.
    //
    // 多人时只看第一张脸（主脸）。俯仰、偏航、翻滚角的绝对值都小于 20° 才启用快门。
    var canTakePhoto: Bool {
        cameraReady && !isSwitchingCamera && phase == .running && Self.isFrontal(detection?.faces.first?.headPose)
    }

    nonisolated static func isFrontal(_ pose: HeadPose?) -> Bool {
        guard let pose else { return false }
        return abs(pose.pitch) < 20 && abs(pose.yaw) < 20 && abs(pose.roll) < 20
    }

    func takePhoto() {
        pipeline.requestPhoto { [weak self] image in
            if let photo = image?.makeCGImage() {
                self?.detectionPhoto = photo
            } else {
                self?.cameraNotice = DemoL10n.text("人脸抓拍失败，请重试")
            }
        }
    }

    // Preview mirroring and overlay coordinate correction are tracked separately.
    @Published var previewMirrored = true
    @Published var overlayMirrored = true
    @Published var cameraResolution = DemoL10n.text("等待相机画面")
    @Published private(set) var previewFrameSize = CGSize(width: 3, height: 4)
    @Published private(set) var videoOrientation: AVCaptureVideoOrientation = .portrait
    @Published var cameraZoom = DemoL10n.text("等待倍率")
    @Published var cameraNotice: String?
    @Published var status = DemoL10n.text("正在启动…")
    @Published var detail: String?
    @Published var alignedFace: CGImage?
    @Published var enrollmentFaceID = ""
    @Published var enrollmentGroup = ""
    @Published private(set) var isSavingCapture = false
    @Published private(set) var enrollmentCompleted = false
    @Published private(set) var phase: CameraDemoPhase = .preparing
    @Published private(set) var cameraReady = false
    @Published private(set) var needsCameraSettings = false
    @Published private(set) var failureAllowsRetry = true
    @Published private(set) var isSwitchingCamera = false
    // Feature paired with alignedFace while the capture waits for confirmation.
    @Published private(set) var pendingReferenceFeature: String?
    @Published private(set) var referenceFaceIDs: [String] = []
    @Published private(set) var selectedReferenceID: String?
    // Fraction of the current countdown remaining, from 1 at start to 0 at expiry.
    @Published private(set) var actionCountdownProgress: Double = 1
    let searchOverlay = FaceSearchOverlayDisplay()
    @Published private(set) var searchCard = FaceSearchOverlayState.Card()
    @Published private(set) var searchDetectedCount = 0
    @Published private(set) var searchSelectedCount = 0
    @Published private(set) var searchConfiguration = FaceSearchSessionConfiguration.default

    #if DEBUG
    @Published private(set) var cameraTestFrameTimestamp: Double = 0
    // Empty frames still advance the SDK sequence without triggering a SwiftUI redraw.
    var cameraTestSearchFrameID: UInt64? { searchDisplayState.newestFrameID }
    #endif

    var cameraDisplayMetrics: String { "\(cameraResolution) · \(cameraZoom)" }

    // MARK: - SDK and lifecycle state
    // SDK 与生命周期状态。

    let sdk: HiFaceSDK
    let pipeline: CameraPipeline
    // nil uses the camera screen’s default challenge. An empty array explicitly requests no actions.
    private let flowActions: [FaceAction]?
    private let flowSilentLiveness: Bool
    private let flowRecordVideo: Bool
    private let verificationReferenceID: String?
    private var promptSpeech: DemoPromptSpeech?
    @Published private(set) var completedPassed = false
    // Hand off optional media before the camera is closed.
    private(set) var completedFrameJPEG: Data?
    private(set) var completedVideoMP4: Data?
    private let mode: CameraDemoMode
    let enrollsInSearchLibrary: Bool
    // Capture, liveness, and verification finish once. Search keeps its session across scene pauses.
    private var request: FaceRequest?
    private var searchSession: FaceSearchSession?
    private var lastSearchError: HiFaceError?
    private var actionCountdownTask: Task<Void, Never>?
    private var actionCountdown = FaceActionCountdown()
    private var actionStepCount = 0
    private var searchStaleTask: Task<Void, Never>?
    private var searchPublishTask: Task<Void, Never>?
    // Accumulate frame and terminal search callbacks here before publishing the visible overlay.
    private var searchDisplayState = FaceSearchOverlayState()
    private var searchExpirySchedule = FaceSearchOverlayExpirySchedule()
    // Owns the confirmed search-library save until it completes or the screen cancels it.
    private var enrollmentTask: Task<Void, Never>?
    // SDK action budget used by the visible countdown; the SDK decides the terminal outcome.
    private var actionTimeoutMilliseconds: Int64 = 0
    // The page remains started while suspended. Leaving the page closes its search session.
    private var started = false
    private var suspended = false

    /// Create one SDK and pipeline for this screen, snapshot the flow options, and bind weak callbacks.
    /// Construction does not request camera access; start() owns the visible-page transition.
    ///
    /// 为当前页面创建一份 SDK 与相机管线，固定流程选项并绑定弱引用回调；构造时不申请相机权限，由 start() 处理进入可见页面。
    init(mode: CameraDemoMode, enrollsInSearchLibrary: Bool = false,
         flowActions: [FaceAction]? = nil, flowSilentLiveness: Bool = true,
         flowRecordVideo: Bool = false, verificationReferenceID: String? = nil) {
        self.flowActions = flowActions
        self.flowSilentLiveness = flowSilentLiveness
        self.flowRecordVideo = flowRecordVideo
        self.verificationReferenceID = verificationReferenceID
        self.mode = mode
        self.enrollsInSearchLibrary = enrollsInSearchLibrary
        promptSpeech = mode == .liveness || mode == .verification
            ? DemoPromptSpeech(language: DemoL10n.text("zh-CN"))
            : nil
        // Use the bundled models and automatic CPU thread count. Send frames to the SDK instance that started the flow.
        //
        // 默认使用随包模型并自动选择推理线程数。用启动相机流程的同一个 SDK 实例送帧。
        sdk = HiFaceSDK()
        // Live detection uses the mesh for contours and head pose for the shutter.
        //
        // 实时检测页用 468 个关键点绘制轮廓，用头姿控制快门。其他流程使用默认检测输出。
        let detectionConfiguration = mode == .detection
            ? (try? FaceDetectionConfiguration(maxFaces: 10, includesDetailedLandmarks: true)) ?? .default
            : FaceDetectionConfiguration.default
        // Saved camera preferences override the feature's default resolution.
        let cameraSettings = DemoCameraSettings.load(
            defaultAnalysisResolution: mode == .search ? .high : .low
        )
        pipeline = CameraPipeline(
            sdk: sdk,
            detectionConfiguration: detectionConfiguration,
            settings: cameraSettings,
            mode: mode
        )
        pipeline.onDetection = { [weak self] result, previewMirrored, overlayMirrored in
            guard let self, self.started else { return }
            detection = result
            if self.previewMirrored != previewMirrored { self.previewMirrored = previewMirrored }
            if self.overlayMirrored != overlayMirrored { self.overlayMirrored = overlayMirrored }
        }
        pipeline.onMirroringChanged = { [weak self] previewMirrored, overlayMirrored in
            guard let self, self.started else { return }
            self.previewMirrored = previewMirrored
            self.overlayMirrored = overlayMirrored
        }
        pipeline.onAnalysisResolutionChanged = { [weak self] width, height, fallback in
            guard let self, self.started else { return }
            previewFrameSize = CGSize(width: width, height: height)
            cameraResolution = "\(width) × \(height)" + (fallback ? DemoL10n.text(" · 已适配") : "")
        }
        pipeline.onZoomFactorChanged = { [weak self] factor, constrained in
            guard let self, self.started else { return }
            let value = String(format: "%.1f×", factor)
            cameraZoom = constrained ? DemoL10n.text("{0} · 镜头限制", [String(describing: value)]) : value
        }
        pipeline.onNotice = { [weak self] message in
            guard let self, self.started else { return }
            cameraNotice = message
        }
        pipeline.onCameraAvailabilityChanged = { [weak self] available, message in
            self?.handleCameraAvailability(available: available, message: message)
        }
        pipeline.onError = { [weak self] message, needsSettings in
            self?.handleCameraError(message, needsSettings: needsSettings)
        }
        pipeline.onStarted = { [weak self] in self?.cameraDidStart() }
        #if DEBUG
        pipeline.onTestFrame = { [weak self] timestamp in self?.cameraTestFrameTimestamp = timestamp }
        #endif
    }

    /// Enter or resume the screen with preview enabled and analysis paused. Wait for cameraDidStart()
    /// before starting SDK work so permission prompts and camera rebuilding cannot race a request.
    ///
    /// 进入或恢复页面时先开启预览并暂停分析，等待 cameraDidStart() 后再启动 SDK，避免权限弹窗、相机重建与业务请求并发推进。
    func start() {
        if started {
            guard suspended else { return }
            suspended = false
            cameraReady = false
            pipeline.start(analysisEnabled: false)
            return
        }
        started = true
        suspended = false
        cameraReady = false
        if mode == .capture { enrollmentCompleted = false }
        if mode == .verification, phase == .needsReference || phase == .selectingReference {
            phase = .preparing
        }
        // Retain completed previews and reference selection across permission prompts, backgrounding, and
        // temporary navigation away.
        //
        // 权限弹窗、切后台或临时离开页面后，保留已完成的预览和参考身份选择。
        pipeline.start(analysisEnabled: false)
    }

    /// Admit work only for an active, unsuspended screen after the pipeline reports readiness. Resume a
    /// retained search session or create the selected flow, then enable frame analysis.
    ///
    /// 仅在页面活动、未挂起且相机已就绪时放行业务；优先恢复保留的搜索会话，否则创建所选流程，最后开启分析送帧。
    private func cameraDidStart() {
        guard started, !suspended, !isSwitchingCamera else { return }
        cameraReady = true
        if needsCameraSettings {
            needsCameraSettings = false
            phase = .preparing
        }
        if phase.needsCameraFlow {
            if mode == .search, let searchSession {
                searchSession.resume()
                phase = .running
                status = DemoL10n.text("正在准备")
                detail = DemoL10n.text("准备完成后自动开始")
            } else {
                startFlow()
            }
        }
        if phase == .running { pipeline.resumeAnalysis() }
    }

    /// Leave the page: cancel tasks and guided requests, close search, stop the camera, and clear the
    /// terminal media. The model keeps its SDK until deinit, where the SDK is closed.
    ///
    /// 离页时取消任务与单次请求、关闭搜索、停止相机并清除终态媒体；SDK 随模型保留，模型析构时统一关闭。
    func stop() {
        completedFrameJPEG = nil
        completedVideoMP4 = nil
        guard started else { return }
        started = false
        suspended = false
        cancelPendingCameraWork()
        searchSession?.close()
        searchSession = nil
        pipeline.stop()
        lastSearchError = nil
    }

    /// Retain the search session in the background; start() resumes it on foreground return.
    ///
    /// 后台保留搜索会话，返回前台由 start() 恢复。
    func suspend() {
        guard started, !suspended else { return }
        suspended = true
        cancelPendingCameraWork()
        searchSession?.pause()
        if phase.needsCameraFlow {
            phase = .preparing
            status = DemoL10n.text("返回前台后恢复相机")
            detail = mode == .search
                ? FaceSearchPresentation.configurationText(searchConfiguration)
                : DemoL10n.text("当前流程将在相机恢复后重新开始")
        }
        pipeline.stop()
    }

    /// Stop and background pause share cleanup; callers choose whether to close or retain search.
    ///
    /// 停止和后台暂停共用收尾；搜索会话由调用方决定关闭或保留。
    private func cancelPendingCameraWork() {
        cameraReady = false
        isSwitchingCamera = false
        enrollmentTask?.cancel()
        enrollmentTask = nil
        isSavingCapture = false
        cancelGuidedRequest()
        resetActionProgress()
        clearSearchDisplay()
        detection = nil
        detectionPhoto = nil
    }

    /// cancel() invalidates pending callbacks from this one-shot request. Continuous search has its own session.
    ///
    /// cancel() 使该请求尚未交付的回调失效，连续搜索由独立会话管理。
    private func cancelGuidedRequest() {
        promptSpeech?.stop()
        request?.cancel()
        request = nil
    }

    deinit {
        enrollmentTask?.cancel()
        actionCountdownTask?.cancel()
        searchStaleTask?.cancel()
        searchPublishTask?.cancel()
        pipeline.stop()
        sdk.close()
    }

    /// Discard the current draft/result and cancel the old run before retrying. Re-enter through camera
    /// readiness so the retry also handles permissions and an interrupted camera session.
    ///
    /// 重试前清除当前草稿与结果并取消旧流程，再经相机就绪入口重新启动，以覆盖权限变化和相机会话中断。
    func restartFlow() {
        guard started, !isSwitchingCamera else { return }
        cancelGuidedRequest()
        searchSession?.close()
        searchSession = nil
        clearPendingCapture()
        completedFrameJPEG = nil
        completedVideoMP4 = nil
        detection = nil
        clearSearchDisplay()
        resetActionProgress()
        failureAllowsRetry = true
        phase = .preparing
        // Recheck permissions and resume/rebuild the camera session; start() is safe while already running.
        //
        // 重新检查权限并恢复/重建相机会话；已在运行时 `start()` 是安全的。
        pipeline.start(analysisEnabled: false)
    }

    // MARK: - Capture and enrollment
    // 采集与录入。

    /// Persist a confirmed 1:1 feature, then queue its optional portrait separately. Return true only after
    /// the feature store succeeds; on failure keep the draft available for correction or retry.
    ///
    /// 确认后先保存 1:1 特征，再单独排队保存可选头像；仅特征库保存成功才返回 true，失败时保留草稿以便修正或重试。
    @discardableResult
    func saveCapturedReference() -> Bool {
        guard canSaveCapturedReference, let pendingReferenceFeature else { return false }
        do {
            let faceID = try DemoFaceStore.save(
                feature: pendingReferenceFeature,
                faceID: enrollmentFaceID
            )
            FacePhotoStore.saveLater(image: alignedFace, faceID: faceID, library: .reference)
            clearPendingCapture()
            enrollmentFaceID = faceID
            status = DemoL10n.text("已保存 1:1 参考人脸")
            detail = DemoL10n.text("Face ID：{0}；同名录入会更新原样本", [String(describing: faceID)])
            return true
        } catch {
            status = DemoL10n.text("保存失败")
            detail = DemoErrorPresentation.message(for: error)
            return false
        }
    }

    /// Save search enrollment directly from the captured result, matching Android without passing through
    /// 1:1 reference storage.
    ///
    /// 搜索录入直接保存本次采集结果，与 Android 一样不经过 1:1 参考样本中转。
    func saveSearchCapture() {
        guard started, enrollsInSearchLibrary, canSaveCapturedReference,
              !isSavingCapture, let feature = pendingReferenceFeature else { return }
        let faceID = enrollmentFaceID.trimmingCharacters(in: .whitespacesAndNewlines)
        let group = enrollmentGroup.trimmingCharacters(in: .whitespacesAndNewlines)
        enrollmentFaceID = faceID
        enrollmentGroup = group
        isSavingCapture = true
        let photo = alignedFace
        enrollmentTask = Task { [weak self] in
            do {
                try await Self.persistSearchCapture(
                    faceID: faceID, feature: feature, group: group, photo: photo
                )
                guard let self, !Task.isCancelled, started else { return }
                isSavingCapture = false
                enrollmentTask = nil
                clearPendingCapture()
                status = DemoL10n.text("人脸已保存")
                detail = "Face ID：\(faceID)"
                enrollmentCompleted = true
            } catch {
                guard let self, !Task.isCancelled, started else { return }
                isSavingCapture = false
                enrollmentTask = nil
                status = DemoL10n.text("保存失败")
                detail = DemoL10n.text("保存失败：{0}", [String(describing: DemoErrorPresentation.message(for: error))])
            }
        }
    }

    /// Cancellation prevents new writes. An in-flight save can still finish.
    private nonisolated static func persistSearchCapture(
        faceID: String, feature: String, group: String, photo: CGImage?
    ) async throws {
        try Task.checkCancellation()
        let database = try HiFaceSDK.openSearchDatabase()
        do {
            try Task.checkCancellation()
            try await database.saveFeature(faceID: faceID, feature: feature, group: group)
            await FacePhotoStore.save(image: photo, faceID: faceID)
            await database.close()
        } catch {
            await database.close()
            throw error
        }
    }

    // MARK: - Search
    // 搜索。

    var searchOptions: String {
        FaceSearchPresentation.options(for: searchConfiguration)
    }

    // MARK: - Verification
    // 验证。

    /// Validate and persist the selected reference ID before exposing it to verification. Return false with
    /// a display error if the store cannot accept the selection; no SDK request starts here.
    ///
    /// 先校验并保存选中的参考 ID，再用于验证；参考库无法接受选择时返回 false 并更新错误提示，此处不启动 SDK 请求。
    func selectReference(_ faceID: String) -> Bool {
        do {
            try DemoFaceStore.select(faceID: faceID)
            selectedReferenceID = faceID
            status = DemoL10n.text("准备 1:1 验证")
            detail = nil
            return true
        } catch {
            status = DemoL10n.text("选择参考身份失败")
            detail = DemoErrorPresentation.message(for: error)
            return false
        }
    }

    /// Start 1:1 verification only after camera readiness and reference selection. Re-read the feature so a
    /// deleted identity cannot be verified from stale UI state, then snapshot challenge and liveness
    /// options.
    ///
    /// 仅在相机就绪且已选择参考身份后启动 1:1 验证；重新读取特征，防止使用已删除身份的旧 UI 状态，再固定动作与活体选项。
    func beginVerification() {
        guard started, cameraReady, !isSwitchingCamera, mode == .verification, request == nil,
              let faceID = selectedReferenceID else { return }
        do {
            guard let reference = try DemoFaceStore.feature(for: faceID) else {
                guard refreshReferenceFaces() else { return }
                pipeline.pauseAnalysis()
                phase = referenceFaceIDs.isEmpty ? .needsReference : .selectingReference
                status = DemoL10n.text("参考身份已不存在")
                detail = DemoL10n.text("Face ID：{0}；请重新录入或选择其他身份", [String(describing: faceID)])
                return
            }
            let actions = flowActions ?? FaceFlowPresentation.randomChallenge(count: 2)
            phase = .running
            resetActionProgress()
            pipeline.resumeAnalysis()
            status = DemoL10n.text("准备 1:1 验证")
            // Identity requires 0.80 by default. Only requiresSilentLiveness enables the extra RGB check.
            // Its threshold defaults to 0.90 and accepts 0.80–0.99 inclusive.
            //
            // 1:1 相似度默认须达到 0.80。仅在 requiresSilentLiveness 开启时检查 RGB 静默活体。
            // 活体阈值默认 0.90，可设为 0.80–0.99，含边界。
            let configuration = try FaceVerificationConfiguration(
                referenceFeature: reference,
                requiresSilentLiveness: flowSilentLiveness,
                actions: actions,
                allowsMultipleFaces: false, recordVideo: flowRecordVideo,
                rgbLivenessThreshold: 0.90
            )
            actionTimeoutMilliseconds = configuration.actionTimeoutMilliseconds
            detail = FaceFlowPresentation.verificationSummary(configuration)
            request = sdk.startCameraVerification(
                configuration: configuration,
                callbacks: flowCallbacks()
            )
        } catch {
            handleConfigurationError(error)
        }
    }

    // MARK: - Capture presentation
    // 采集展示。

    var canSaveCapturedReference: Bool {
        pendingReferenceFeature != nil
            && !enrollmentFaceID.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
    }

    // MARK: - Search controls
    // 搜索控制。

    func updateSearchConfiguration(_ configuration: FaceSearchSessionConfiguration) {
        guard mode == .search, !isSwitchingCamera else { return }
        // Updating a live SDK session starts a new round. Keep the current round when the settings match.
        //
        // SDK 在运行中更新配置会重新开始一轮搜索，参数相同时保留当前轮次。
        if phase == .running && configuration == searchConfiguration { return }
        if FaceSearchPresentation.shouldRetryWithoutLiveness(
            lastSearchError, from: searchConfiguration, to: configuration
        ) {
            lastSearchError = nil
        }
        searchConfiguration = configuration
        searchSession?.update(configuration: configuration)
        // Retain nonrecoverable errors; applying settings must not restart a rejected session.
        //
        // 不可恢复错误保持原提示，应用设置不能让被拒绝的会话重新启动。
        if let lastSearchError, !FaceSearchPresentation.canResumeSearch(lastSearchError) { return }
        lastSearchError = nil
        prepareSearchPreview()
    }

    func resumeSearch() {
        guard started, !suspended, !isSwitchingCamera else { return }
        if let lastSearchError, !FaceSearchPresentation.canResumeSearch(lastSearchError) { return }
        lastSearchError = nil
        guard mode == .search, searchSession != nil else {
            restartFlow()
            return
        }
        prepareSearchPreview()
    }

    /// Camera startup rechecks permission. Only cameraDidStart may resume search and admit frames.
    private func prepareSearchPreview() {
        clearSearchDisplay()
        phase = .preparing
        status = DemoL10n.text("正在准备")
        detail = DemoL10n.text("准备完成后自动开始")
        if started && !suspended { pipeline.start(analysisEnabled: false) }
    }

    // MARK: - Camera controls
    // 相机控制。

    func setInterfaceOrientation(_ orientation: UIInterfaceOrientation) {
        let video: AVCaptureVideoOrientation
        switch orientation {
        case .portrait: video = .portrait
        case .portraitUpsideDown: video = .portraitUpsideDown
        case .landscapeLeft: video = .landscapeLeft
        case .landscapeRight: video = .landscapeRight
        default: return
        }
        guard video != videoOrientation else { return }
        videoOrientation = video
        if orientation.isLandscape != (previewFrameSize.width > previewFrameSize.height) {
            previewFrameSize = CGSize(width: previewFrameSize.height, height: previewFrameSize.width)
        }

        // pause() invalidates pending search callbacks. Resume the same session after old-orientation frames drain.
        //
        // pause() 使待交付的搜索回调失效，旧方向的帧排空后再恢复同一会话。
        let activeSearch = phase == .running && cameraReady && !isSwitchingCamera ? searchSession : nil
        pipeline.setVideoOrientation(video) { [weak self] in
            guard let self, started, !suspended, cameraReady, !isSwitchingCamera, phase == .running else { return }
            activeSearch?.resume()
        }
        activeSearch?.pause()
        if mode == .search { clearSearchDisplay() }
        detection = nil
    }

    /// Let the pipeline admit a lens switch before changing screen state. Preserve an active
    /// standalone-liveness challenge; pause search and rebuild other one-shot requests after the new lens
    /// is usable.
    ///
    /// 先由相机管线接纳切镜头请求，再更新页面状态；独立活体保留当前挑战，搜索暂时暂停，其余单次请求待新镜头可用后重建。
    func switchCamera() {
        guard started, cameraReady, !isSwitchingCamera else { return }
        // Keep the same liveness challenge across a lens switch.
        let preservesLivenessRequest = mode == .liveness && phase == .running && request != nil
        let accepted = pipeline.switchCamera { [weak self] usable in
            guard let self, started else { return }
            isSwitchingCamera = false
            guard usable, cameraReady, phase.needsCameraFlow else { return }
            if preservesLivenessRequest, request != nil {
                pipeline.resumeAnalysis()
            } else if mode == .search, searchSession != nil {
                resumeSearch()
            } else {
                startFlow()
                if phase == .running { pipeline.resumeAnalysis() }
            }
        }
        // An interruption can reach the pipeline before its notification reaches this screen.
        guard accepted else { return }
        isSwitchingCamera = true
        cameraNotice = nil
        if !preservesLivenessRequest {
            cancelGuidedRequest()
            resetActionProgress()
        }
        searchSession?.pause()
        detection = nil
        clearSearchDisplay()
        if phase.needsCameraFlow && !preservesLivenessRequest {
            phase = .preparing
            status = DemoL10n.text("正在切换摄像头")
        }
    }

    // MARK: - SDK request creation
    // SDK 请求创建。

    /// Start the selected flow when the camera is ready to supply frames.
    ///
    /// 相机准备好送帧后启动选定的流程。
    private func startFlow() {
        failureAllowsRetry = true
        switch mode {
        case .detection:
            phase = .running
            status = DemoL10n.text("将人脸置于取景框内")
            detail = DemoL10n.text("显示最多 10 张脸、五点、468 点轮廓与头姿")
        case .capture:
            phase = .running
            status = DemoL10n.text("保持正脸稳定")
            detail = DemoL10n.text("保持正脸稳定，生成特征与预览")
            actionTimeoutMilliseconds = Self.captureStableCountdownMilliseconds
            // The ring shows the 700 ms hold. With includeFeature set to true, onResult delivers
            // the face feature code in FaceCaptureResult.feature. Save it only after confirmation.
            //
            // 圆环显示正脸稳定 700 毫秒的进度。true 表示从照片中提取人脸特征编码，
            // 通过 FaceCaptureResult.feature 返回，用户确认后再录入。false 时该字段为 nil。
            request = sdk.startCameraCapture(includeFeature: true, callbacks: FaceCaptureCallbacks(
                onProgress: { [weak self] progress in self?.handle(progress) },
                onResult: { [weak self] result in self?.handleCapture(result) },
                onError: { [weak self] error in self?.handleFlowError(error) }
            ))
        case .liveness:
            do {
                phase = .running
                let actions = flowActions ?? FaceFlowPresentation.randomChallenge(count: 3)
                // Standalone liveness always runs a passive RGB check after any selected actions.
                // Set its threshold independently of verification and search (0.80–0.99 inclusive, default 0.90).
                //
                // 独立活体始终执行 RGB 静默检测，有动作时先完成动作。
                // 阈值默认 0.90，可设为 0.80–0.99，含边界，与 1:1 验证和搜索分别设置。
                let configuration = try FaceLivenessConfiguration(
                    actions: actions,
                    allowsMultipleFaces: false, recordVideo: flowRecordVideo,
                    rgbLivenessThreshold: 0.90
                )
                actionTimeoutMilliseconds = configuration.actionTimeoutMilliseconds
                status = DemoL10n.text("准备活体检测")
                detail = actions.isEmpty ? DemoL10n.text("静默活体")
                    : DemoL10n.text("动作：{0}；随后检测静默活体", [FaceFlowPresentation.actionList(actions)])
                request = sdk.startCameraLiveness(
                    configuration: configuration,
                    callbacks: flowCallbacks()
                )
            } catch {
                handleConfigurationError(error)
            }
        case .verification:
            prepareReferenceSelection()
        case .search:
            phase = .running
            status = DemoL10n.text("正在准备")
            detail = DemoL10n.text("准备完成后自动开始")
            // Camera search requires the identity score to meet the configured threshold (0.80 by default).
            // onFrame supplies live boxes. In onResult, endReason gives the verdict and frame.frameID identifies the sample.
            //
            // 相机搜索的相似度须达到配置阈值才算身份匹配，默认 0.80。
            // onFrame 用于画框。每轮搜索的结论取自 onResult 的 endReason，frame.frameID 标识对应的采样帧。
            searchSession = sdk.startCameraSearch(
                configuration: searchConfiguration,
                callbacks: FaceSearchCallbacks(
                    onFrame: { [weak self] frame in self?.handle(frame) },
                    onProgress: { [weak self] progress in self?.handle(progress) },
                    onResult: { [weak self] result in self?.handle(result) },
                    onError: { [weak self] error in self?.handleSearchError(error) }
                )
            )
        }
    }

    // MARK: - SDK callbacks
    // SDK 回调。

    // The SDK delivers these callbacks on MainActor. Both pass and rejection reach onResult. Execution errors reach onError.
    //
    // SDK 在主线程回调。活体或验证的通过与拒绝都走 onResult，配置或执行错误走 onError。
    private func flowCallbacks() -> FaceFlowCallbacks {
        FaceFlowCallbacks(
            onProgress: { [weak self] progress in self?.handle(progress) },
            onResult: { [weak self] result in self?.handle(result) },
            onError: { [weak self] error in self?.handleFlowError(error) }
        )
    }

    private func handle(_ progress: FaceFlowProgress) {
        guard started else { return }
        let guidance = FaceFlowPresentation.guidance(for: progress, capture: mode == .capture)
        if status != guidance.title { status = guidance.title }
        if !suspended, cameraReady, phase == .running {
            promptSpeech?.speak(guidance.speech)
        }
        if mode == .capture {
            if progress.stage == .holdStill {
                actionStepCount = 1
                startActionCountdownIfNeeded()
            } else {
                // Refill the ring when leaving frontal stability; restart the full 0.7-second timer on returning.
                //
                // 离开正脸稳定阶段即重新蓄满；再次回正后按完整 0.7 秒重新计时。
                resetActionProgress()
            }
            return
        }
        if progress.stage == .performAction, progress.stepCount > 0 {
            actionStepCount = progress.stepCount
            startActionCountdownIfNeeded()
        } else if progress.action != nil,
                  progress.stage == .waitingForFace || progress.stage == .multipleFaces || progress.stage == .faceTooSmall || progress.stage == .faceTooLarge {
            // Brief face loss or distance changes do not pause Core's total action deadline or reset the visual
            // ring.
            //
            // 短暂丢脸或距离变化不会暂停 Core 的动作总时限，也不能重置显示圆环。
        } else {
            resetActionProgress()
        }
    }

    /// Validate and stage the SDK sample, then pause analysis for confirmation. Receiving a capture result
    /// does not write either the 1:1 reference store or search library.
    ///
    /// 校验并暂存 SDK 样本后暂停分析，等待用户确认；收到采集结果本身不会写入 1:1 参考库或搜索库。
    private func handleCapture(_ result: FaceCaptureResult) {
        guard started else { return }
        request = nil
        if case .failure(let error) = stageCapture(result) {
            handleFlowError(error)
            return
        }
        pipeline.pauseAnalysis()
        resetActionProgress()
        phase = .completed
    }

    // Discard the feature and its matching preview together when retaking or replacing a sample.
    func clearPendingCapture() {
        pendingReferenceFeature = nil
        alignedFace = nil
        detail = nil
    }

    // Extract an album candidate for the same confirmation UI used by guided capture.
    func prepareAlbumReference(_ image: HiFaceRGBAImage) async throws {
        let faces = try await sdk.captureFaces(image, includeFeature: true).get()
        try Task.checkCancellation()
        try stageAlbumReference(faces)
    }

    /// Require exactly one detected face, including detections whose feature extraction failed. Stage its
    /// successful sample through the camera confirmation path and show album images without camera
    /// mirroring.
    ///
    /// 要求检测结果恰有一张脸，特征提取失败的人脸也计入数量；成功样本复用相机确认流程，相册预览不应用镜头镜像。
    func stageAlbumReference(_ faces: [FaceImageCapture]) throws {
        clearPendingCapture()
        // A second detection counts even when its feature could not be extracted.
        guard faces.count == 1 else {
            throw ReferencePhotoError.requiresSingleFace
        }
        try stageCapture(faces[0].capture.get()).get()
        previewMirrored = false
    }

    // Camera and album sources share this validation step before exposing a saveable draft.
    private func stageCapture(_ result: FaceCaptureResult) -> Result<Void, HiFaceError> {
        guard let feature = result.feature, DemoFaceStore.isValidFeature(feature),
              let preview = result.alignedFace?.makeCGImage() else {
            return .failure(HiFaceError(code: .processingFailed, message: "Invalid capture feature or aligned preview"))
        }
        pendingReferenceFeature = result.feature
        alignedFace = preview
        status = DemoL10n.text("人脸采集完成")
        detail = enrollsInSearchLibrary ? DemoL10n.text("请确认照片与录入信息") : DemoL10n.text("请确认照片，再保存为 1:1 验证样本")
        return .success(())
    }

    /// Present the SDK verdict and keep scores optional for steps that yielded none.
    ///
    /// 显示 SDK 的最终判定，未产生分数的步骤保留空值。
    private func handle(_ result: FaceFlowResult) {
        guard started else { return }
        promptSpeech?.finish()
        promptSpeech = nil
        completedPassed = result.passed
        request = nil
        pipeline.pauseAnalysis()
        resetActionProgress()
        completedFrameJPEG = result.frameJPEG
        completedVideoMP4 = flowRecordVideo && result.passed ? result.videoMP4 : nil
        switch mode {
        case .liveness:
            let outcomeMessage = result.passed ? DemoL10n.text("活体检测通过") : FaceFlowPresentation.outcomeText(result.outcome)
            status = outcomeMessage
            // Passing or spoof-detected results contain a score; early timeout or face loss shows only the reason.
            // nil means no passive-liveness score, not zero; map preserves nil.
            //
            // 通过或检测到非真人时已产生分数；动作超时、丢脸等提前结束时只展示结果原因。
            // nil 表示未产生静默活体分数，不能当作 0 分展示；map 在 nil 时保留 nil。
            let livenessScore = result.livenessScore
            detail = livenessScore.map { String(format: DemoL10n.text("活体分数 %.3f"), $0) }
        case .verification:
            let outcomeMessage = result.passed ? DemoL10n.text("1:1 验证通过") : FaceFlowPresentation.outcomeText(result.outcome)
            status = outcomeMessage
            var resultDetails: [String] = []
            if let selectedReferenceID { resultDetails.append("Face ID \(selectedReferenceID)") }
            // Omit similarity if identity comparison did not finish; do not display 0%.
            //
            // 未完成身份比对时没有相似度，省略该项，不能当作 0% 展示。
            if let similarity = result.similarity {
                resultDetails.append(String(format: DemoL10n.text("相似度 %.2f%%"), similarity * 100))
            }
            // Display passive-liveness and similarity scores separately; never fill missing scores with zero.
            //
            // 静默活体分数与相似度分别展示；未产生的分数不补零。
            if let livenessScore = result.livenessScore {
                resultDetails.append(String(format: DemoL10n.text("活体分数 %.3f"), livenessScore))
            }
            detail = resultDetails.isEmpty ? nil : resultDetails.joined(separator: " · ")
        default:
            status = result.passed ? DemoL10n.text("流程通过") : FaceFlowPresentation.outcomeText(result.outcome)
        }
        // The phase change publishes the completed text and image together.
        phase = .completed
    }

    private func handle(_ result: FaceSearchResult) {
        guard started else { return }
        if searchDisplayState.complete(result, now: ProcessInfo.processInfo.systemUptime) {
            scheduleSearchDisplay()
        }
        scheduleSearchOverlayExpiry()
    }

    private func handle(_ frame: FaceSearchFrame) {
        guard started else { return }
        // Private state still receives every frame ID; repeated empty frames do not republish the same empty
        // image and wake SwiftUI.
        //
        // 私有状态仍接收每个帧号；连续空帧不发布同一空画面以重复唤醒 SwiftUI。
        if searchDisplayState.accept(frame, now: ProcessInfo.processInfo.systemUptime) {
            scheduleSearchDisplay()
        }
        scheduleSearchOverlayExpiry()
    }

    // The SDK delivers frames, progress and final results together on MainActor.
    // Publish the latest drawing once after that batch, including any rejection.
    private func scheduleSearchDisplay() {
        guard searchPublishTask == nil else { return }
        searchPublishTask = Task { [weak self] in
            guard !Task.isCancelled, let self else { return }
            searchPublishTask = nil
            if searchDisplayState.cardChanged(from: searchOverlay.state) {
                let card = searchDisplayState.card(includeLiveness: searchConfiguration.needsLiveness)
                if searchCard != card { searchCard = card }
            }
            searchOverlay.update(searchDisplayState)
        }
    }

    private func scheduleSearchOverlayExpiry() {
        let deadline = searchDisplayState.expiresAt
        guard searchExpirySchedule.update(to: deadline) else { return }
        searchStaleTask?.cancel()
        guard let deadline else {
            searchStaleTask = nil
            return
        }
        let delay = max(0.001, deadline - ProcessInfo.processInfo.systemUptime)
        searchStaleTask = Task { [weak self] in
            try? await Task<Never, Never>.sleep(nanoseconds: UInt64(delay * 1_000_000_000))
            guard !Task.isCancelled, let self else { return }
            searchExpirySchedule.reset()
            searchStaleTask = nil
            if searchDisplayState.expire(now: ProcessInfo.processInfo.systemUptime) {
                scheduleSearchDisplay()
            }
            scheduleSearchOverlayExpiry()
        }
    }

    private func handle(_ progress: FaceSearchProgress) {
        guard started else { return }
        if searchDetectedCount != progress.detectedCount { searchDetectedCount = progress.detectedCount }
        if searchSelectedCount != progress.selectedCount { searchSelectedCount = progress.selectedCount }
        var changed = searchDisplayState.setAssociationEnabled(
            searchConfiguration.mode == .multipleFaces || progress.detectedCount <= 1
        )
        if progress.stage == .emptyGallery, let newest = searchDisplayState.newestFrameID {
            changed = searchDisplayState.rejectScores(through: newest) || changed
        }
        if changed { scheduleSearchDisplay() }
        let guidance = FaceSearchPresentation.guidance(for: progress, multi: searchConfiguration.mode == .multipleFaces)
        if status != guidance.title { status = guidance.title }
        if detail != guidance.hint { detail = guidance.hint }
        scheduleSearchOverlayExpiry()
    }

    /// Separate a technical failure from a normal rejected result. Only the supported transient capture
    /// case restarts automatically; other errors stop analysis and expose the documented retry policy.
    ///
    /// 将技术错误与正常业务拒绝区分处理；仅支持的暂时性采集错误自动继续，其余错误停止分析并按错误策略决定是否允许重试。
    private func handleFlowError(_ error: HiFaceError) {
        guard started else { return }
        promptSpeech?.stop()
        request = nil
        if mode == .capture, !enrollsInSearchLibrary, cameraReady, !suspended,
           DemoErrorPresentation.shouldRestartCapture(error) {
            resetActionProgress()
            phase = .preparing
            startFlow()
            detail = DemoL10n.text("上一帧处理失败，已自动继续")
            pipeline.resumeAnalysis()
            return
        }
        searchSession?.close()
        searchSession = nil
        pipeline.pauseAnalysis()
        resetActionProgress()
        failureAllowsRetry = DemoErrorPresentation.isRetryable(error)
        status = DemoL10n.text("处理失败")
        detail = DemoErrorPresentation.message(for: error)
        phase = .failed
    }

    /// Pause analysis and clear stale search overlays while retaining the error. Resuming is governed by
    /// the SDK error category, so applying UI settings cannot bypass an access or configuration failure.
    ///
    /// 暂停分析并清除旧搜索叠加层，同时保留错误；能否恢复取决于 SDK 错误类别，修改 UI 设置不能绕过授权或配置错误。
    private func handleSearchError(_ error: HiFaceError) {
        guard started else { return }
        lastSearchError = error
        pipeline.pauseAnalysis()
        clearSearchDisplay()
        failureAllowsRetry = FaceSearchPresentation.canResumeSearch(error)
        phase = .failed
        status = DemoL10n.text("人脸搜索已暂停")
        let message = DemoErrorPresentation.message(for: error)
        detail = DemoErrorPresentation.isAccessError(error.code) ? message : "\(message) (\(error.code.rawValue))"
    }

    private func handleCameraError(_ message: String, needsSettings: Bool) {
        guard started else { return }
        cameraReady = false
        needsCameraSettings = needsSettings
        cancelGuidedRequest()
        searchSession?.pause()
        pipeline.pauseAnalysis()
        clearSearchDisplay()
        resetActionProgress()
        failureAllowsRetry = true
        phase = .failed
        status = DemoL10n.text("相机或帧处理失败")
        detail = message
    }

    /// Reflect OS camera interruption/recovery in the screen state. Recovery invalidates the interrupted
    /// run and waits for the pipeline readiness callback before rebuilding business work.
    ///
    /// 将系统相机中断与恢复映射到页面状态；恢复时作废被中断的流程，等待管线就绪回调后再重建业务请求。
    private func handleCameraAvailability(available: Bool, message: String) {
        guard started else { return }
        if !available { promptSpeech?.stop() }
        cameraReady = available
        cameraNotice = message
        guard phase.needsCameraFlow else { return }
        if available {
            // On recovery notification, invalidate the interrupted flow; CameraPipeline then calls cameraDidStart
            // to rebuild it.
            //
            // 恢复通知到达时作废中断前的流程；CameraPipeline 随后调用 cameraDidStart 重建流程。
            cancelGuidedRequest()
            searchSession?.pause()
            detection = nil
            clearSearchDisplay()
            resetActionProgress()
            phase = .preparing
            status = DemoL10n.text("正在恢复相机流程")
            detail = DemoL10n.text("系统相机恢复后重新开始本轮检测")
        } else {
            status = DemoL10n.text("相机暂时不可用")
            detail = DemoL10n.text("当前流程已暂停，系统释放相机后会自动重新开始")
        }
    }

    private func handleConfigurationError(_ error: Error) {
        failureAllowsRetry = false
        phase = .failed
        status = DemoL10n.text("配置无效")
        detail = DemoErrorPresentation.message(for: error)
        pipeline.pauseAnalysis()
        resetActionProgress()
    }

    // MARK: - Reference storage
    // 参考基准存储。

    private func prepareReferenceSelection() {
        if let verificationReferenceID {
            if selectReference(verificationReferenceID) { beginVerification() }
            else { phase = .failed }
            return
        }
        pipeline.pauseAnalysis()
        guard refreshReferenceFaces() else { return }
        guard !referenceFaceIDs.isEmpty, let selectedReferenceID else {
            phase = .needsReference
            status = DemoL10n.text("请先录入参考人脸")
            detail = DemoL10n.text("1:1 验证需要一份已确认的 Face ID 与 HF1 特征")
            return
        }
        phase = .selectingReference
        status = DemoL10n.text("选择要验证的身份")
        detail = DemoL10n.text("当前选择：{0}", [String(describing: selectedReferenceID)])
    }

    @discardableResult
    private func refreshReferenceFaces() -> Bool {
        do {
            let faceIDs = try DemoFaceStore.faceIDs()
            let selected = try DemoFaceStore.selectedFaceID(among: faceIDs)
            referenceFaceIDs = faceIDs
            selectedReferenceID = selected
            return true
        } catch {
            referenceFaceIDs = []
            selectedReferenceID = nil
            phase = .failed
            status = DemoL10n.text("读取参考人脸失败")
            detail = DemoErrorPresentation.message(for: error)
            return false
        }
    }

    // MARK: - Transient presentation state
    // 临时展示状态。

    private func resetActionProgress() {
        actionCountdownTask?.cancel()
        actionCountdownTask = nil
        actionStepCount = 0
        actionCountdown.reset()
        actionCountdownProgress = 1
    }

    private func clearSearchDisplay() {
        searchPublishTask?.cancel()
        searchPublishTask = nil
        searchStaleTask?.cancel()
        searchStaleTask = nil
        searchExpirySchedule.reset()
        searchDisplayState.clear()
        searchOverlay.update(searchDisplayState)
        if searchCard.hasVisibleFaces { searchCard = .init() }
        if searchDetectedCount != 0 { searchDetectedCount = 0 }
        if searchSelectedCount != 0 { searchSelectedCount = 0 }
    }

    private func startActionCountdownIfNeeded() {
        guard actionCountdown.deadline == nil else { return }
        actionCountdown.startIfNeeded(actionTimeoutMilliseconds: actionTimeoutMilliseconds,
                                      stepCount: actionStepCount, now: ProcessInfo.processInfo.systemUptime)
        guard actionCountdown.deadline != nil else { return }
        actionCountdownTask = Task { [weak self] in
            while !Task.isCancelled {
                try? await Task<Never, Never>.sleep(nanoseconds: 100_000_000)
                guard !Task.isCancelled, let self else { return }
                let progress = actionCountdown.progress(at: ProcessInfo.processInfo.systemUptime)
                if actionCountdownProgress != progress { actionCountdownProgress = progress }
                if progress == 0 { return }
            }
        }
    }

}

/// Localized rejection for an album reference that does not contain exactly one detected face.
///
/// 相册基准未恰好检测到一张人脸时的本地化拒绝错误。
enum ReferencePhotoError: LocalizedError {
    case requiresSingleFace
    var errorDescription: String? { DemoL10n.text("请选择只有一张人脸的照片。") }
}
