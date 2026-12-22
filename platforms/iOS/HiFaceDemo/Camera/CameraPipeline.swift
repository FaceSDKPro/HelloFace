@preconcurrency import AVFoundation
import HiFace

extension AVCaptureConnection {
    /// Match the preview and data output to the same window. Only the front-camera preview is mirrored.
    ///
    /// 预览和数据输出跟随同一窗口的方向，仅镜像前置摄像头预览。
    func configureVideo(orientation: AVCaptureVideoOrientation, mirrored: Bool) {
        if isVideoOrientationSupported, videoOrientation != orientation { videoOrientation = orientation }
        if isVideoMirroringSupported {
            if automaticallyAdjustsVideoMirroring { automaticallyAdjustsVideoMirroring = false }
            if isVideoMirrored != mirrored { isVideoMirrored = mirrored }
        }
    }
}

/// AVFoundation counterpart of Android CameraPreviewFragment. Manage permissions, session, lenses,
/// preview, and synchronous frames only; the SDK owns face flows, model threads, and business outcomes.
/// The camera must produce clear images; for face search, a camera with a wide dynamic range above
/// 105 dB is recommended.
/// @unchecked Sendable relies on isolation by sessionQueue, frameQueue, and controlLock.
///
/// 对应 Android `CameraPreviewFragment` 的 AVFoundation 适配层。
///
/// 这里只管理权限、会话、镜头、预览和同步送帧；人脸流程、模型线程与业务终态由 SDK 负责。
/// 摄像头需成像清晰，人脸搜索建议相机宽动态大于105DB。
/// `@unchecked Sendable` 依赖 `sessionQueue`、`frameQueue` 和 `controlLock` 的隔离约束。
final class CameraPipeline: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate, @unchecked Sendable {
    /// Coalesced owned detection value with the frame generation and mirroring that produced its
    /// coordinates.
    ///
    /// 合并后独立持有的检测值，携带产生其坐标的帧代次及镜像状态。
    private struct PendingDetection {
        let result: FaceDetectionResult
        let previewMirrored: Bool
        let generation: Int
    }

    // MARK: - Session and synchronized state
    // 会话与同步状态。

    let captureSession = AVCaptureSession()
    private let sdk: HiFaceSDK
    private let detectionConfiguration: FaceDetectionConfiguration
    private let settings: DemoCameraSettings
    private let mode: CameraDemoMode
    // Session configuration and device changes run here. SDK frame submission uses frameQueue.
    private let sessionQueue = DispatchQueue(
        label: "com.hiface.demo.camera.session",
        autoreleaseFrequency: .workItem
    )
    private let frameQueue = DispatchQueue(
        label: "com.hiface.demo.camera.frames",
        qos: .userInteractive,
        autoreleaseFrequency: .workItem
    )
    // Protect cross-queue control flags and pending deliveries; configure AVFoundation on sessionQueue.
    private let controlLock = NSLock()
    private var position: AVCaptureDevice.Position
    private var configured = false
    // Requested session state. analysisEnabled separately gates SDK delivery while preview can continue.
    private var wantsRunning = false
    private var analysisEnabled = true
    // Drop frame submissions while a lens change is in progress.
    private var inputTransitioning = false
    private var sessionUnavailable = false
    private var videoOrientation: AVCaptureVideoOrientation = .portrait
    private var pendingOrientationChange: UUID?
    // Start/stop invalidates session callbacks. A pause or lens change also invalidates earlier frames.
    private var lifecycleGeneration = 0
    private var frameGeneration = 0
    typealias PhotoHandler = @MainActor @Sendable (HiFaceRGBAImage?) -> Void
    private var pendingPhoto: PhotoHandler?
    // At most one main-actor delivery is queued. It takes the newest result under controlLock.
    private var pendingDetection: PendingDetection?
    private var detectionDeliveryScheduled = false
    // Suppress repeated frame errors with the same SDK code until useful output resumes.
    private var lastReportedError: HiFaceErrorCode?
    private var resolutionAdjusted = false
    private var reportedFrameWidth = 0
    private var reportedFrameHeight = 0
    // Protected by controlLock; update the app gate first, then serialize AVCaptureDevice changes on
    // sessionQueue.
    //
    // 受 controlLock 保护；先更新应用侧门禁，再由 sessionQueue 串行修改 AVCaptureDevice。
    private var targetSessionFramesPerSecond: Int32
    // Throttle SDK submission on frameQueue even if the device delivers preview frames faster.
    private var applicationFrameIntervalSeconds: Double
    // Timestamp of the last SDK submission, in sample-buffer seconds on frameQueue.
    private var analysisCadence = CameraFrameCadence()

    // MARK: - Main actor callbacks
    // 主 actor 回调。

    var onDetection: (@MainActor @Sendable (FaceDetectionResult, Bool, Bool) -> Void)?
    var onError: (@MainActor @Sendable (_ message: String, _ needsCameraSettings: Bool) -> Void)?
    var onMirroringChanged: (@MainActor @Sendable (Bool, Bool) -> Void)?
    var onAnalysisResolutionChanged: (@MainActor @Sendable (Int, Int, Bool) -> Void)?
    var onZoomFactorChanged: (@MainActor @Sendable (CGFloat, Bool) -> Void)?
    var onNotice: (@MainActor @Sendable (String) -> Void)?
    var onCameraAvailabilityChanged: (@MainActor @Sendable (Bool, String) -> Void)?
    var onStarted: (@MainActor @Sendable () -> Void)?

    #if DEBUG
    // Only UI-regression processes observe raw camera frames, independent of paused SDK analysis or an
    // empty library.
    //
    // 仅 UI 回归进程观察原始相机帧，不依赖 SDK 是否暂停分析或人脸库是否为空。
    private let observesTestFrames = ProcessInfo.processInfo.arguments.contains("--camera-lifecycle-test")
    private var lastTestFrameTimestamp: Double = -.infinity // frameQueue only / 仅限 frameQueue
    var onTestFrame: (@MainActor @Sendable (Double) -> Void)?
    #endif

    init(
        sdk: HiFaceSDK,
        detectionConfiguration: FaceDetectionConfiguration = .default,
        settings: DemoCameraSettings = .load(),
        mode: CameraDemoMode
    ) {
        self.sdk = sdk
        self.detectionConfiguration = detectionConfiguration
        self.settings = settings
        position = settings.prefersBackCamera ? .back : .front
        self.mode = mode
        targetSessionFramesPerSecond = mode == .search ? CameraFrameRatePolicy.searchActive.preview : 30
        applicationFrameIntervalSeconds = Self.frameInterval(for: mode == .search ? CameraFrameRatePolicy.searchActive.analysis : 30)
        super.init()
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(sessionInterrupted(_:)),
            name: AVCaptureSession.wasInterruptedNotification,
            object: captureSession
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(sessionFailed(_:)),
            name: AVCaptureSession.runtimeErrorNotification,
            object: captureSession
        )
        NotificationCenter.default.addObserver(
            self,
            selector: #selector(sessionInterruptionEnded(_:)),
            name: AVCaptureSession.interruptionEndedNotification,
            object: captureSession
        )
    }

    deinit { NotificationCenter.default.removeObserver(self) }

    // MARK: - Lifecycle
    // 生命周期。

    @objc private func sessionInterrupted(_ notification: Notification) {
        if let reason = notification.userInfo?[AVCaptureSessionInterruptionReasonKey] as? NSNumber,
           reason.intValue == AVCaptureSession.InterruptionReason.videoDeviceNotAvailableInBackground.rawValue {
            return // scenePhase 负责 inactive/background 暂停，不能把正常切换变成失败。 / scenePhase handles inactive/background pauses; ordinary transitions must not become failures.
        }
        guard let token = suspendForSessionRecovery() else { return }
        reportCameraAvailability(
            false,
            message: DemoL10n.text("相机暂被占用，可用后自动继续"),
            token: token
        )
    }

    @objc private func sessionInterruptionEnded(_ notification: Notification) {
        _ = notification
        recoverSession(message: DemoL10n.text("相机已恢复"))
    }

    @objc private func sessionFailed(_ notification: Notification) {
        let error = notification.userInfo?[AVCaptureSessionErrorKey] as? NSError
        if error?.domain == AVFoundationErrorDomain,
           error?.code == AVError.Code.mediaServicesWereReset.rawValue,
           let token = suspendForSessionRecovery() {
            reportCameraAvailability(
                false,
                message: DemoL10n.text("相机服务已重置，正在自动恢复"),
                token: token
            )
            recoverSession(message: DemoL10n.text("相机服务已恢复"))
            return
        }
        reportCurrentError(error?.localizedDescription ?? DemoL10n.text("相机运行失败，请重试"))
    }

    /// Advance the lifecycle generation, record the requested analysis gate, and resolve camera permission.
    /// Permission responses and queued session work must still match this generation before they can start
    /// the camera.
    ///
    /// 推进生命周期代次、记录分析开关并处理相机权限；权限返回及排队中的会话任务须仍属于该代次，才能真正启动相机。
    func start(analysisEnabled: Bool = true) {
        let generation = withControlLock {
            wantsRunning = true
            self.analysisEnabled = analysisEnabled
            // A new start supersedes queued lens switches; do not carry an old switch lock into a new lifecycle.
            //
            // 新一轮启动会取代仍在排队的镜头切换，不能把旧切换锁带入新生命周期。
            inputTransitioning = false
            sessionUnavailable = false
            lifecycleGeneration += 1
            invalidatePendingFrames()
            return lifecycleGeneration
        }
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized:
            startAuthorized(generation: generation)
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .video) { [weak self] granted in
                guard let self else { return }
                if granted {
                    startAuthorized(generation: generation)
                } else {
                    reportError(DemoL10n.text("未获得相机权限，请在系统设置中允许访问"), generation: generation)
                }
            }
        case .restricted:
            reportError(DemoL10n.text("相机访问受限，请检查屏幕使用时间或联系管理员"), generation: generation)
        default:
            reportError(DemoL10n.text("未获得相机权限，请在系统设置中允许访问"), generation: generation)
        }
    }

    /// Immediately reject further SDK frames and queued result deliveries, then enqueue AVFoundation stop
    /// on sessionQueue. Stop remains queued even if a new start advances the generation, preserving
    /// stop-before-start ordering.
    ///
    /// 立即阻止 SDK 送帧及排队结果交付，再将 AVFoundation 停止操作排入 sessionQueue；即使新启动推进代次，旧停止任务仍执行，保证先停后启。
    func stop() {
        withControlLock {
            wantsRunning = false
            analysisEnabled = false
            inputTransitioning = false
            sessionUnavailable = false
            lifecycleGeneration += 1
            invalidatePendingFrames()
        }
        // The OS may suspend the process before queued background cleanup runs, while foreground start()
        // advances the lifecycle generation. Never cancel queued stop by generation; the shared serial queue
        // guarantees stop-before-start.
        //
        // 退后台后进程可能在队列执行前被系统挂起；此时回前台的 start() 会推进生命周期代次。
        // 已排队的停止任务不能按代次取消；停止和启动共用串行队列，确保始终先停后启。
        sessionQueue.async { [captureSession] in
            if captureSession.isRunning { captureSession.stopRunning() }
        }
    }

    func afterSessionUpdates(_ action: @escaping @MainActor @Sendable () -> Void) {
        sessionQueue.async { DispatchQueue.main.async { action() } }
    }

    /// Pause analysis but retain preview while showing capture, liveness, or verification outcomes.
    ///
    /// 暂停分析但保留预览，用于展示采集、活体和验证终态。
    func pauseAnalysis() {
        withControlLock {
            analysisEnabled = false
            invalidatePendingFrames()
        }
    }

    /// Allow future camera buffers to reach the SDK after the screen has prepared its request/session.
    /// Preview and SDK analysis have separate gates; this method does not create a business request.
    ///
    /// 页面准备好请求/会话后允许后续相机缓冲进入 SDK；预览与分析使用独立开关，此方法不创建业务请求。
    func resumeAnalysis() {
        withControlLock {
            analysisEnabled = true
            invalidatePendingFrames()
            analysisCadence.reset()
        }
        frameQueue.async { [weak self] in self?.lastReportedError = nil }
    }

    /// Update analysis throttling immediately and request device rate asynchronously; actual preview rate
    /// depends on hardware.
    ///
    /// 立即更新分析门禁，异步请求设备帧率；实际预览帧率取决于硬件支持。
    func setSearchIdle(_ idle: Bool) {
        guard mode == .search else { return }
        let rates = idle ? CameraFrameRatePolicy.searchIdle : CameraFrameRatePolicy.searchActive
        let changed = withControlLock { () -> Bool in
            guard targetSessionFramesPerSecond != rates.preview else { return false }
            targetSessionFramesPerSecond = rates.preview
            applicationFrameIntervalSeconds = Self.frameInterval(for: rates.analysis)
            analysisCadence.reset()
            return true
        }
        guard changed else { return }
        sessionQueue.async { [weak self] in
            guard let self,
                  withControlLock({ targetSessionFramesPerSecond == rates.preview }) else { return }
            applyDeviceFrameRate(rates.preview)
        }
    }

    /// Return true only after reserving the switch and pausing SDK input. Reconfigure on sessionQueue,
    /// drain old frames on frameQueue, then report usability on the main actor if the lifecycle is still
    /// current; stopping can invalidate that completion.
    ///
    /// 仅成功接纳切镜头并暂停 SDK 输入后返回 true；在 sessionQueue 重配、frameQueue 排空旧帧，生命周期仍有效时再回主 actor 报告可用性，停止可使该回调失效。
    @MainActor
    func switchCamera(completion: @escaping @MainActor @Sendable (Bool) -> Void) -> Bool {
        let generation = withControlLock { () -> Int? in
            guard wantsRunning, !inputTransitioning, !sessionUnavailable else { return nil }
            inputTransitioning = true
            analysisEnabled = false
            invalidatePendingFrames()
            return lifecycleGeneration
        }
        guard let generation else { return false }
        sessionQueue.async { [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            let target = withControlLock {
                position == .front ? AVCaptureDevice.Position.back : .front
            }
            let usable = reconfigureInput(to: target)
            // Drain old-camera queued frames before allowing SDK flow recovery.
            //
            // 排空旧镜头已入队的帧，再允许调用方恢复 SDK 流程。
            frameQueue.async { [weak self] in
                Task { @MainActor [weak self] in
                    guard let self, self.isCurrentLifecycle(generation) else { return }
                    let available = self.withControlLock {
                        self.inputTransitioning = false
                        return !self.sessionUnavailable
                    }
                    completion(usable && available)
                }
            }
        }
        return true
    }

    // MARK: - Session configuration
    // 会话配置。

    private func startAuthorized(generation: Int) {
        sessionQueue.async { [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            guard configureIfNeeded(generation: generation), isCurrentLifecycle(generation) else { return }
            if !captureSession.isRunning { captureSession.startRunning() }
            guard captureSession.isRunning else {
                reportError(DemoL10n.text("相机启动失败，请重试"), generation: generation)
                return
            }
            withControlLock { sessionUnavailable = false }
            reportMirroring(generation: generation)
            Task { @MainActor [weak self] in
                guard let self, isCurrentLifecycle(generation) else { return }
                onStarted?()
            }
        }
    }

    private func configureIfNeeded(generation: Int) -> Bool {
        guard !configured else { return true }
        captureSession.beginConfiguration()
        defer {
            if !configured { captureSession.inputs.forEach(captureSession.removeInput) }
            captureSession.commitConfiguration()
        }
        captureSession.inputs.forEach(captureSession.removeInput)
        captureSession.outputs.forEach(captureSession.removeOutput)
        let currentPosition = withControlLock { position }
        guard let actualPosition = installInput(preferredPosition: currentPosition) else {
            reportError(DemoL10n.text("无法打开所选相机"), generation: generation)
            return false
        }
        guard applyResolutionFormat() else {
            reportError(DemoL10n.text("当前相机不支持可用的分析分辨率"), generation: generation)
            return false
        }

        let output = AVCaptureVideoDataOutput()
        output.alwaysDiscardsLateVideoFrames = true
        output.automaticallyConfiguresOutputBufferDimensions = false
        output.deliversPreviewSizedOutputBuffers = false
        output.videoSettings = [
            kCVPixelBufferPixelFormatTypeKey as String:
                kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
        ]
        guard captureSession.canAddOutput(output) else {
            reportError(DemoL10n.text("相机不支持 NV12 分析输出"), generation: generation)
            return false
        }
        output.setSampleBufferDelegate(self, queue: frameQueue)
        captureSession.addOutput(output)
        configureOutputConnections()
        withControlLock { position = actualPosition }
        configured = true
        return true
    }

    private func installInput(preferredPosition: AVCaptureDevice.Position) -> AVCaptureDevice.Position? {
        let alternate: AVCaptureDevice.Position = preferredPosition == .front ? .back : .front
        for candidate in [preferredPosition, alternate] {
            guard let device = Self.preferredDevice(position: candidate),
                  let input = try? AVCaptureDeviceInput(device: device),
                  captureSession.canAddInput(input) else {
                continue
            }
            captureSession.addInput(input)
            return candidate
        }
        return nil
    }

    private func applyResolutionFormat() -> Bool {
        guard let device = (captureSession.inputs.first as? AVCaptureDeviceInput)?.device,
              let format = Self.captureFormat(from: Self.captureFormats(for: device), tier: settings.analysisResolution,
                  frameRates: mode == .search ? CameraFrameRatePolicy.searchPreviewRates : [30]) else {
            return false
        }
        do {
            try device.lockForConfiguration()
        } catch {
            return false
        }
        defer { device.unlockForConfiguration() }
        // Setting activeFormat puts iOS into inputPriority automatically, preventing a quality preset from
        // overriding the selected format.
        //
        // iOS 在设置 activeFormat 后自动进入 inputPriority，避免质量 preset 再覆盖所选格式。
        device.activeFormat = format
        let targetFramesPerSecond = withControlLock { targetSessionFramesPerSecond }
        // Lower hardware capture where possible even without exact target support; never assign durations outside the
        // format's advertised range.
        //
        // 不支持精确目标时也尽量降低硬件采集；不能写入格式未声明的时长。
        if let duration = Self.frameDuration(for: device.activeFormat, target: targetFramesPerSecond) {
            Self.setFrameDuration(duration, on: device)
        }
        withControlLock { analysisCadence.reset() }
        let displayMultiplier = Self.displayZoomMultiplier(for: device)
        let requestedZoom = CameraZoomPolicy.deviceFactor(
            displayMultiplier: displayMultiplier,
            minimum: device.minAvailableVideoZoomFactor,
            maximum: device.maxAvailableVideoZoomFactor,
            requestedDisplayFactor: settings.zoomRatio
        )
        device.videoZoomFactor = requestedZoom
        let actualDisplayZoom = CameraZoomPolicy.displayFactor(
            deviceFactor: device.videoZoomFactor,
            displayMultiplier: displayMultiplier
        )
        reportZoomFactor(
            actualDisplayZoom,
            constrained: abs(actualDisplayZoom - settings.zoomRatio) > 0.01
        )
        let dimensions = CMVideoFormatDescriptionGetDimensions(format.formatDescription)
        let actual = CameraFrameSize(width: Int(dimensions.width), height: Int(dimensions.height))
        let preferred = settings.analysisResolution.preferredSize
        withControlLock {
            resolutionAdjusted = actual.longSide != preferred.longSide || actual.shortSide != preferred.shortSide
            reportedFrameWidth = 0
            reportedFrameHeight = 0
        }
        return true
    }

    /// Parallel native-format and policy-metadata arrays; selected indices must refer to the same format
    /// in both.
    ///
    /// 平行保存的原生格式与策略资料数组，选中下标在两份数组中须指向同一格式。
    private struct CaptureFormats {
        var formats: [AVCaptureDevice.Format] = []
        var options: [CameraFormatOption] = []
    }

    private static func captureFormats(for device: AVCaptureDevice) -> CaptureFormats {
        var candidates = CaptureFormats()
        // Evaluate NV12 capabilities once per camera for both regular and search settings.
        for format in device.formats {
            let pixelFormat = CMFormatDescriptionGetMediaSubType(format.formatDescription)
            guard (pixelFormat == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange
                   || pixelFormat == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange),
                  !format.unsupportedCaptureOutputClasses.contains(where: { $0 == AVCaptureVideoDataOutput.self })
            else { continue }
            let dimensions = CMVideoFormatDescriptionGetDimensions(format.formatDescription)
            candidates.formats.append(format)
            candidates.options.append(CameraFormatOption(
                size: CameraFrameSize(width: Int(dimensions.width), height: Int(dimensions.height)),
                fieldOfView: format.videoFieldOfView,
                frameRateRanges: Self.frameRateRanges(for: format)
            ))
        }
        return candidates
    }

    private static func captureFormat(from candidates: CaptureFormats, tier: CameraAnalysisResolution,
                                      frameRates: [Double]) -> AVCaptureDevice.Format? {
        let index = CameraResolutionPolicy.selectIndex(
            from: candidates.options,
            tier: tier,
            sdkLimit: CameraFrameSize(width: HiFaceCameraFrame.maximumLongSidePixels,
                                      height: HiFaceCameraFrame.maximumShortSidePixels),
            preferredFrameRates: frameRates
        )
        return index.map { candidates.formats[$0] }
    }

    /// Request frame rate for the current format without rebuilding the session; app throttling still
    /// controls analysis on hardware fallback or setting failure.
    ///
    /// 按当前格式请求设备帧率，不重建会话；硬件回退或设置失败时仍由应用门禁控制分析频率。
    private func applyDeviceFrameRate(_ framesPerSecond: Int32) {
        guard configured,
              let device = (captureSession.inputs.first as? AVCaptureDeviceInput)?.device,
              let duration = Self.frameDuration(for: device.activeFormat, target: framesPerSecond) else { return }
        do {
            try device.lockForConfiguration()
            defer { device.unlockForConfiguration() }
            Self.setFrameDuration(duration, on: device)
        } catch {
            // Lock contention or system policy may reject changes; captureOutput still drops frames early at the
            // same target rate.
            //
            // 锁竞争或系统策略可能拒绝动态修改；captureOutput 仍按相同目标帧率提前丢帧。
        }
    }

    /// Drain queued buffers from the old orientation before delivering new coordinates to the screen.
    ///
    /// 在交付新方向的坐标前排空旧方向已入队的缓冲区。
    @MainActor
    func setVideoOrientation(_ orientation: AVCaptureVideoOrientation,
                             onApplied: @escaping @MainActor @Sendable () -> Void) {
        let change = UUID()
        withControlLock {
            videoOrientation = orientation
            pendingOrientationChange = change
            reportedFrameWidth = 0
            reportedFrameHeight = 0
            // An interrupted session already invalidated frames and needs its generation for recovery.
            //
            // 相机中断时旧帧已失效，恢复时仍需使用中断时的代次。
            if !sessionUnavailable { invalidatePendingFrames() }
        }
        sessionQueue.async { [weak self] in
            guard let self else { return }
            configureOutputConnections()
            frameQueue.async {
                Task { @MainActor in
                    let applied = self.withControlLock {
                        guard self.pendingOrientationChange == change else { return false }
                        self.pendingOrientationChange = nil
                        return true
                    }
                    if applied { onApplied() }
                }
            }
        }
    }

    private func configureOutputConnections() {
        let orientation = withControlLock { videoOrientation }
        for output in captureSession.outputs {
            output.connection(with: .video)?.configureVideo(orientation: orientation, mirrored: false)
        }
    }

    // MARK: - Camera switching
    // 镜头切换。

    private func reconfigureInput(to target: AVCaptureDevice.Position) -> Bool {
        guard configured else {
            let generation = withControlLock {
                position = target
                invalidatePendingFrames()
                return lifecycleGeneration
            }
            reportMirroring(generation: generation)
            return true
        }
        guard let device = Self.preferredDevice(position: target),
              let replacement = try? AVCaptureDeviceInput(device: device) else {
            reportCurrentNotice(DemoL10n.text("当前设备没有可切换的摄像头"))
            return true
        }
        let previous = captureSession.inputs.first
        captureSession.beginConfiguration()
        if let previous { captureSession.removeInput(previous) }
        // Use the new camera's supported format first, then reselect by user preset after adding it; never
        // reuse the old camera's resolution.
        //
        // 新镜头先使用自身支持的格式，加入后重新按用户档位选择，不能沿用旧镜头的分辨率。
        if captureSession.canSetSessionPreset(.inputPriority) {
            captureSession.sessionPreset = .inputPriority
        }
        let installed = installConfiguredInput(replacement)
        let restored = installed || installConfiguredInput(previous)
        configureOutputConnections()
        captureSession.commitConfiguration()
        guard installed else {
            if restored {
                reportCurrentNotice(DemoL10n.text("无法切换摄像头，已保留原摄像头"))
            } else {
                configured = false
                reportCurrentError(DemoL10n.text("切换摄像头失败，且无法恢复原摄像头"))
            }
            return restored
        }
        withControlLock {
            position = target
            pendingDetection = nil
        }
        reportMirroring(generation: withControlLock { lifecycleGeneration })
        return true
    }

    private func installConfiguredInput(_ input: AVCaptureInput?) -> Bool {
        guard let input, captureSession.canAddInput(input) else { return false }
        captureSession.addInput(input)
        if applyResolutionFormat() { return true }
        captureSession.removeInput(input)
        return false
    }

    private static func preferredDevice(position: AVCaptureDevice.Position) -> AVCaptureDevice? {
        // On iOS 18, use the virtual rear camera's display multiplier so both cameras default to 1.0×.
        // Retain the wider zoom range for manual adjustment.
        //
        // iOS 18 按后置虚拟相机的显示系数换算，前后摄像头均默认显示 1.0×，保留手动广角变焦。
        if position == .back {
            if #available(iOS 18.0, *) {
                for type in [AVCaptureDevice.DeviceType.builtInTripleCamera, .builtInDualWideCamera] {
                    if let device = AVCaptureDevice.default(type, for: .video, position: position) {
                        return device
                    }
                }
            }
        }
        return AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: position)
    }

    private static func displayZoomMultiplier(for device: AVCaptureDevice) -> CGFloat {
        if #available(iOS 18.0, *) {
            let multiplier = device.displayVideoZoomFactorMultiplier
            if multiplier.isFinite && multiplier > 0 { return multiplier }
        }
        return 1
    }

    static func displayZoomRanges(resolution: String) -> CameraZoomRanges {
        func range(for position: AVCaptureDevice.Position) -> ClosedRange<Double>? {
            guard let device = preferredDevice(position: position) else { return nil }
            let regular = CameraAnalysisResolution(storedValue: resolution, fallback: .low)
            let search = CameraAnalysisResolution(storedValue: resolution, fallback: .high)
            let candidates = captureFormats(for: device)
            let formats = [captureFormat(from: candidates, tier: regular, frameRates: [30]),
                           captureFormat(from: candidates, tier: search, frameRates: CameraFrameRatePolicy.searchPreviewRates)].compactMap { $0 }
            let multiplier = displayZoomMultiplier(for: device)
            let lower = Double(device.minAvailableVideoZoomFactor * multiplier)
            // This preference applies to both regular capture and live search.
            let maximum = formats.map {
                $0 == device.activeFormat ? device.maxAvailableVideoZoomFactor : $0.videoMaxZoomFactor
            }.min()
            guard let maximum else { return nil }
            let upper = Double(maximum * multiplier)
            guard lower.isFinite && upper.isFinite && lower > 0 && lower <= upper else { return nil }
            return lower...upper
        }
        return CameraZoomRanges(front: range(for: .front), back: range(for: .back))
    }

    // MARK: - Frame delivery
    // 帧交付。

    /// Gate frames by camera state and cadence. A rotation or lens switch invalidates queued detections.
    ///
    /// 按相机状态和频率送帧，旋转或切换镜头时丢弃排队中的旧检测结果。
    func captureOutput(
        _ output: AVCaptureOutput,
        didOutput sampleBuffer: CMSampleBuffer,
        from connection: AVCaptureConnection
    ) {
        let timestamp = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sampleBuffer))
        #if DEBUG
        if observesTestFrames, timestamp.isFinite, timestamp - lastTestFrameTimestamp >= 0.25 {
            lastTestFrameTimestamp = timestamp
            let token = withControlLock { wantsRunning ? lifecycleGeneration : nil }
            if let token {
                Task { @MainActor [weak self] in
                    guard let self, isCurrentLifecycle(token) else { return }
                    onTestFrame?(timestamp)
                }
            }
        }
        #endif
        guard let pixelBuffer = CMSampleBufferGetImageBuffer(sampleBuffer),
              let (generation, previewMirrored, photoHandler) = withControlLock({ () -> (Int, Bool, PhotoHandler?)? in
            guard wantsRunning, analysisEnabled, !inputTransitioning, !sessionUnavailable,
                  pendingOrientationChange == nil else { return nil }
            if !analysisCadence.accepts(timestamp: timestamp, interval: applicationFrameIntervalSeconds) {
                return nil
            }
            defer { pendingPhoto = nil }
            return (frameGeneration, position == .front, pendingPhoto)
        }) else { return }
        do {
            // AVFoundation already rotated the NV12 pixels, so pass .degrees0. isMirrored describes
            // the preview only. The SDK returns coordinates in the unmirrored image.
            //
            // AVFoundation 已将 NV12 像素转至窗口方向，因此传 .degrees0。isMirrored 仅描述预览镜像，SDK 坐标对应未镜像画面。
            let frame = try HiFaceCameraFrame(
                pixelBuffer: pixelBuffer,
                rotation: .degrees0,
                isMirrored: previewMirrored
            )
            guard acceptFrame(width: frame.width, height: frame.height, generation: generation) else { return }
            // Copy the next analysis frame while its pixel buffer is valid, without checking pose again.
            //
            // 按下快门后，在下一帧的像素缓冲区仍有效时取图，不再复核角度。
            if let photoHandler {
                let image = try? frame.toDetectionPhoto()
                Task { @MainActor [weak self] in
                    guard self?.isCurrentFrame(generation) == true else { return }
                    photoHandler(image)
                }
            }
            // processFrame reads the buffer synchronously. Detection uses its return value.
            // Active camera flows consume the same submission and deliver results through their callbacks.
            //
            // processFrame 同步读取缓冲区。检测页用返回值画框，采集、活体、验证和搜索复用本次送帧，通过各自的回调交付结果。
            switch sdk.processFrame(frame, configuration: detectionConfiguration) {
            case .success(let result):
                lastReportedError = nil
                guard mode == .detection else { return }
                enqueueDetection(
                    result,
                    previewMirrored: previewMirrored,
                    generation: generation
                )
            case .failure(let error) where error.code == .notReady || error.code == .busy
                    || error.code == .processingFailed:
                // Skip this frame. Active one-shot requests report processingFailed through onError.
                //
                // 跳过当前帧。正在运行的单次请求会通过 onError 报告 processingFailed。
                break
            case .failure(let error):
                throw error
            }
        } catch let error as HiFaceError {
            guard lastReportedError != error.code else { return }
            lastReportedError = error.code
            reportFrameError(DemoErrorPresentation.message(for: error), generation: generation)
        } catch {
            reportFrameError(error.localizedDescription, generation: generation)
        }
    }

    private func enqueueDetection(
        _ result: FaceDetectionResult,
        previewMirrored: Bool,
        generation: Int
    ) {
        let shouldSchedule = withControlLock { () -> Bool in
            guard wantsRunning, analysisEnabled, frameGeneration == generation else { return false }
            pendingDetection = PendingDetection(
                result: result,
                previewMirrored: previewMirrored,
                generation: generation
            )
            guard !detectionDeliveryScheduled else { return false }
            detectionDeliveryScheduled = true
            return true
        }
        guard shouldSchedule else { return }
        Task { @MainActor [weak self] in self?.deliverLatestDetection() }
    }

    /// Consume the newest coalesced detection under controlLock, then invoke UI callbacks outside the lock.
    /// A pause, stop, or lens change invalidates results from the previous frame generation.
    ///
    /// 在 controlLock 内取出合并后的最新检测，释放锁后再回调 UI；暂停、停止或切镜头会使旧帧代次的结果失效。
    @MainActor
    private func deliverLatestDetection() {
        let pending = withControlLock { () -> PendingDetection? in
            detectionDeliveryScheduled = false
            let latest = pendingDetection
            pendingDetection = nil
            guard wantsRunning, analysisEnabled, latest?.generation == frameGeneration else { return nil }
            return latest
        }
        guard let pending else { return }
        onDetection?(pending.result, pending.previewMirrored,
                     pending.previewMirrored != settings.mirrorsOverlayCoordinates)
    }

    // MARK: - Callback delivery
    // 回调交付。

    // The generation can change while the camera buffer is being wrapped.
    private func acceptFrame(width: Int, height: Int, generation: Int) -> Bool {
        let (current, fallback) = withControlLock { () -> (Bool, Bool?) in
            guard wantsRunning, analysisEnabled, frameGeneration == generation else { return (false, nil) }
            guard reportedFrameWidth != width || reportedFrameHeight != height else { return (true, nil) }
            reportedFrameWidth = width
            reportedFrameHeight = height
            return (true, resolutionAdjusted)
        }
        if let fallback {
            Task { @MainActor [weak self] in
                guard let self, isCurrentFrame(generation) else { return }
                onAnalysisResolutionChanged?(width, height, fallback)
            }
        }
        return current
    }

    private func reportFrameError(_ message: String, generation: Int) {
        Task { @MainActor [weak self] in
            guard let self, isCurrentFrame(generation) else { return }
            onError?(message, false)
        }
    }

    private func reportZoomFactor(_ factor: CGFloat, constrained: Bool) {
        let generation = withControlLock { lifecycleGeneration }
        Task { @MainActor [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            onZoomFactorChanged?(factor, constrained)
        }
    }

    private func reportCurrentNotice(_ message: String) {
        let generation = withControlLock { lifecycleGeneration }
        Task { @MainActor [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            onNotice?(message)
        }
    }

    private func reportCurrentError(_ message: String) {
        reportError(message, generation: withControlLock { lifecycleGeneration })
    }

    /// Retain session configuration during AVFoundation interruptions while preventing old frames from
    /// entering the SDK.
    ///
    /// AVFoundation 中断期间继续保留会话配置，但阻止旧帧进入 SDK。
    private func suspendForSessionRecovery() -> (lifecycle: Int, frame: Int)? {
        withControlLock {
            guard wantsRunning else { return nil }
            if !sessionUnavailable {
                sessionUnavailable = true
                invalidatePendingFrames()
            }
            return (lifecycleGeneration, frameGeneration)
        }
    }

    /// Resume on the camera-session queue after interruptions or media-service resets, avoiding main-thread
    /// blocking.
    ///
    /// 中断结束或媒体服务重置后在相机会话队列恢复，避免阻塞主线程。
    private func recoverSession(message: String) {
        guard let token = withControlLock({ () -> (lifecycle: Int, frame: Int)? in
            guard wantsRunning, sessionUnavailable else { return nil }
            return (lifecycleGeneration, frameGeneration)
        }) else { return }
        sessionQueue.async { [weak self] in
            guard let self, isCurrentRecovery(token) else { return }
            if !captureSession.isRunning { captureSession.startRunning() }
            guard captureSession.isRunning else {
                reportError(DemoL10n.text("相机恢复失败，请重试"), generation: token.lifecycle)
                return
            }
            Task { @MainActor [weak self] in
                guard let self, isCurrentRecovery(token) else { return }
                // Let the screen invalidate the old SDK flow before admitting new frames, preventing state from
                // spanning an interruption.
                //
                // 先让页面作废旧 SDK 流程，再开放新帧，避免中断前后的流程状态串联。
                onCameraAvailabilityChanged?(true, message)
                let resumed = withControlLock { () -> Bool in
                    guard wantsRunning,
                          lifecycleGeneration == token.lifecycle,
                          frameGeneration == token.frame,
                          sessionUnavailable else { return false }
                    sessionUnavailable = false
                    return true
                }
                guard resumed else { return }
                reportMirroring(generation: token.lifecycle)
                onStarted?()
            }
        }
    }

    private func reportCameraAvailability(
        _ available: Bool,
        message: String,
        token: (lifecycle: Int, frame: Int)
    ) {
        Task { @MainActor [weak self] in
            guard let self, isCurrentRecovery(token) else { return }
            onCameraAvailabilityChanged?(available, message)
        }
    }

    private func isCurrentRecovery(_ token: (lifecycle: Int, frame: Int)) -> Bool {
        withControlLock {
            wantsRunning
                && lifecycleGeneration == token.lifecycle
                && frameGeneration == token.frame
                && sessionUnavailable
        }
    }

    private static func frameDuration(for format: AVCaptureDevice.Format, target: Int32) -> CMTime? {
        let ranges = format.videoSupportedFrameRateRanges
        guard let selected = CameraFrameRatePolicy.select(
            target: Double(target), ranges: frameRateRanges(for: format)
        ) else { return nil }
        let range = ranges[selected.rangeIndex]
        // Reuse exact device CMTime endpoints to avoid rounding outside fractional rates such as 7.5 FPS.
        //
        // 端点直接复用设备给出的精确 CMTime，避免 7.5 等分数帧率的舍入越界。
        if selected.framesPerSecond == range.minFrameRate { return range.maxFrameDuration }
        if selected.framesPerSecond == range.maxFrameRate { return range.minFrameDuration }
        guard selected.framesPerSecond <= Double(Int32.max) else { return nil }
        return CMTime(value: 1, timescale: Int32(selected.framesPerSecond))
    }

    private static func setFrameDuration(_ duration: CMTime, on device: AVCaptureDevice) {
        // Manual durations raise an Objective-C exception while automatic frame rate is enabled.
        if #available(iOS 18.0, *), device.isAutoVideoFrameRateEnabled { return }
        if CMTimeCompare(device.activeVideoMinFrameDuration, duration) == 0,
           CMTimeCompare(device.activeVideoMaxFrameDuration, duration) == 0 { return }
        // Expand the allowed interval first so min <= max throughout the rate change.
        //
        // 先扩展允许区间再收紧另一端，切换帧率时也保持 min <= max。
        if CMTimeCompare(duration, device.activeVideoMinFrameDuration) >= 0 {
            device.activeVideoMaxFrameDuration = duration
            device.activeVideoMinFrameDuration = duration
        } else {
            device.activeVideoMinFrameDuration = duration
            device.activeVideoMaxFrameDuration = duration
        }
    }

    private static func frameRateRanges(for format: AVCaptureDevice.Format) -> [CameraFrameRateRange] {
        format.videoSupportedFrameRateRanges.map {
            CameraFrameRateRange(minimum: $0.minFrameRate, maximum: $0.maxFrameRate)
        }
    }

    private static func frameInterval(for framesPerSecond: Int32) -> Double {
        1 / Double(framesPerSecond)
    }

    private func reportError(_ message: String, generation: Int) {
        Task { @MainActor [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            onError?(message, AVCaptureDevice.authorizationStatus(for: .video) == .denied)
        }
    }

    private func reportMirroring(generation: Int) {
        let mirroring = withControlLock { () -> (preview: Bool, overlay: Bool) in
            let preview = position == .front
            return (preview, preview != settings.mirrorsOverlayCoordinates)
        }
        Task { @MainActor [weak self] in
            guard let self, isCurrentLifecycle(generation) else { return }
            onMirroringChanged?(mirroring.preview, mirroring.overlay)
        }
    }

    private func isCurrentLifecycle(_ generation: Int) -> Bool {
        withControlLock { wantsRunning && lifecycleGeneration == generation }
    }

    // MARK: - Synchronization
    // 同步。

    private func isCurrentFrame(_ generation: Int) -> Bool {
        withControlLock { wantsRunning && frameGeneration == generation }
    }

    /// Call only while holding controlLock. Advance the frame generation and drop pending detection data;
    /// an already queued main-actor task can safely consume a newer matching result instead.
    ///
    /// 仅在持有 controlLock 时调用；推进帧代次并丢弃待交付检测，已排入主 actor 的任务仍可安全取得更新且匹配代次的结果。
    private func invalidatePendingFrames() {
        frameGeneration += 1
        pendingPhoto = nil
        pendingDetection = nil
    }

    func requestPhoto(_ handler: @escaping PhotoHandler) {
        withControlLock { pendingPhoto = handler }
    }

    private func withControlLock<T>(_ body: () -> T) -> T {
        controlLock.lock()
        defer { controlLock.unlock() }
        return body()
    }
}
