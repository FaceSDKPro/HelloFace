import Foundation

/// Quality presets for face analysis; dimensions are selection budgets, not exact camera-format
/// requirements.
///
/// 面向人脸分析的画质档位；尺寸是选型预算，不要求镜头提供完全相同的格式。
enum CameraAnalysisResolution: String, CaseIterable, Identifiable, Sendable {
    case low
    case medium
    case high

    var id: String { rawValue }

    init(storedValue: String?, fallback: CameraAnalysisResolution = .low) {
        self = Self(rawValue: storedValue ?? "") ?? fallback
    }

    var title: String {
        switch self {
        case .low: DemoL10n.text("低")
        case .medium: DemoL10n.text("中")
        case .high: DemoL10n.text("高")
        }
    }

    var detail: String {
        let size = preferredSize
        return "\(size.width) × \(size.height)"
    }

    var preferredSize: CameraFrameSize {
        switch self {
        case .low: CameraFrameSize(width: 640, height: 480)
        case .medium: CameraFrameSize(width: 1280, height: 960)
        case .high: CameraFrameSize(width: 1440, height: 1080)
        }
    }
}

/// Pixel dimensions with positive/even validation and orientation-independent tier/SDK-limit checks.
///
/// 像素尺寸，提供正偶数校验及方向无关的档位/SDK 限制检查。
struct CameraFrameSize: Equatable, Sendable {
    let width: Int
    let height: Int

    var longSide: Int { max(width, height) }
    var shortSide: Int { min(width, height) }
    var pixelCount: Int { width * height }

    func fits(within limit: CameraFrameSize) -> Bool {
        width > 0 && height > 0 && width.isMultiple(of: 2) && height.isMultiple(of: 2)
            && longSide <= limit.longSide && shortSide <= limit.shortSide
    }
}

/// Camera-advertised inclusive frame-rate interval used to check a requested preview cadence.
///
/// 相机声明的闭区间帧率范围，用于检查所请求的预览节奏。
struct CameraFrameRateRange: Sendable {
    let minimum: Double
    let maximum: Double

    func contains(_ framesPerSecond: Double) -> Bool {
        minimum <= framesPerSecond && framesPerSecond <= maximum
    }
}

/// Phase-preserving analysis admission for camera rates that do not divide the target rate. Discard
/// missed slots after a stall; never turn accumulated time into a burst of SDK submissions.
///
/// 面向相机帧率与目标帧率不能整除时的分析准入，保留调度相位；停顿后丢弃错过的时段，不累计为 SDK 送帧突发。
struct CameraFrameCadence: Sendable {
    private var nextDeadline: Double?
    private var lastTimestamp: Double?

    mutating func reset() {
        nextDeadline = nil
        lastTimestamp = nil
    }

    mutating func accepts(timestamp: Double, interval: Double) -> Bool {
        guard timestamp.isFinite, interval.isFinite, interval > 0 else { return true }
        if let lastTimestamp, timestamp < lastTimestamp { reset() }
        lastTimestamp = timestamp
        if let nextDeadline, timestamp + 0.002 < nextDeadline { return false }
        if let nextDeadline, timestamp - nextDeadline < interval {
            self.nextDeadline = nextDeadline + interval
        } else {
            nextDeadline = timestamp + interval
        }
        return true
    }
}

/// Select supported preview rates and separate search analysis cadence. Prefer a target rate or suitable
/// integer-multiple fallback to avoid extra application-side drops.
///
/// 选择受支持预览帧率及独立搜索分析节奏；优先目标帧率或合适整倍数回退，减少应用侧额外丢帧。
enum CameraFrameRatePolicy {
    static let searchActive: (preview: Int32, analysis: Int32) = (20, 20)
    static let searchIdle: (preview: Int32, analysis: Int32) = (10, 5)
    static let searchPreviewRates = [Double(searchActive.preview), Double(searchIdle.preview)]

    /// Selected advertised frame-rate range index and actual requested rate, returned as one policy
    /// decision.
    ///
    /// 作为一次策略结果返回的已选帧率区间下标及实际请求帧率。
    struct Selection: Equatable {
        let rangeIndex: Int
        let framesPerSecond: Double
    }

    /// Preserve supported target rates; prefer the lowest integer-multiple fallback to avoid extra drops
    /// from phases such as 7.5/5.
    ///
    /// 保持支持的目标帧率；回退优先选最低的目标整倍数，避免 7.5/5 等相位导致多丢帧。
    static func select(target: Double, ranges: [CameraFrameRateRange]) -> Selection? {
        guard target.isFinite, target > 0 else { return nil }
        var aligned: Selection?, above: Selection?, below: Selection?
        for (index, range) in ranges.enumerated() {
            guard range.minimum.isFinite, range.maximum.isFinite,
                  range.minimum > 0, range.maximum >= range.minimum else { continue }
            if range.contains(target) { return Selection(rangeIndex: index, framesPerSecond: target) }
            if range.minimum > target {
                let multiple = ceil(range.minimum / target) * target
                if range.contains(multiple), aligned == nil || multiple < aligned!.framesPerSecond {
                    aligned = Selection(rangeIndex: index, framesPerSecond: multiple)
                }
                // Without a usable integer multiple, retain the range ceiling rather than worsening sampling intervals
                // to reduce capture.
                //
                // 没有可用整倍数时保留该范围上限，不能为了少采集而进一步恶化探测间隔。
                if above == nil || range.maximum < above!.framesPerSecond {
                    above = Selection(rangeIndex: index, framesPerSecond: range.maximum)
                }
            }
            if range.maximum < target, below == nil || range.maximum > below!.framesPerSecond {
                below = Selection(rangeIndex: index, framesPerSecond: range.maximum)
            }
        }
        return aligned ?? above ?? below
    }
}

/// SDK-relevant camera-format metadata detached from AVFoundation objects for deterministic resolution
/// selection.
///
/// 从 AVFoundation 对象分离的 SDK 相关相机格式资料，供确定性分辨率选择。
struct CameraFormatOption: Sendable {
    let size: CameraFrameSize
    let fieldOfView: Float
    let frameRateRanges: [CameraFrameRateRange]

    init(
        size: CameraFrameSize,
        fieldOfView: Float,
        frameRateRanges: [CameraFrameRateRange] = []
    ) {
        self.size = size
        self.fieldOfView = fieldOfView
        self.frameRateRanges = frameRateRanges
    }

    func supportsFrameRate(_ framesPerSecond: Double) -> Bool {
        frameRateRanges.contains { $0.contains(framesPerSecond) }
    }
}

/// Rank SDK-compatible native formats by requested frame-rate support, tier fit, pixel count, and field
/// of view. Both 4:3 and 16:9 formats use the same policy.
///
/// 按请求帧率支持、档位适配、像素数量及视场角排列 SDK 兼容原生格式，4:3 与 16:9 使用同一策略。
enum CameraResolutionPolicy {
    /// Return an SDK-compatible format index or nil. Rank requested frame-rate support first, then the
    /// largest native format fitting both tier dimensions; when all exceed the tier use the smallest,
    /// breaking pixel-count ties by wider field of view.
    ///
    /// 返回 SDK 兼容格式下标，无合适项时为 nil；先按目标帧率支持排序，再选同时符合档位两维的最大原生格式，均超出时选最小格式，同像素数优先较宽视场角。
    static func selectIndex(
        from formats: [CameraFormatOption],
        tier: CameraAnalysisResolution,
        sdkLimit: CameraFrameSize,
        preferredFrameRates: [Double] = []
    ) -> Int? {
        let budget = tier.preferredSize
        var best: (rank: (frameRate: Int, overBudget: Int, pixels: Int, fieldOfView: Float), index: Int)?
        for (index, format) in formats.enumerated() where format.size.fits(within: sdkLimit) {
            let frameRateRank: Int
            if preferredFrameRates.allSatisfy({ format.supportsFrameRate($0) }) {
                frameRateRank = 0
            } else if let active = preferredFrameRates.first, format.supportsFrameRate(active) {
                frameRateRank = 1
            } else {
                frameRateRank = 2
            }
            let fitsBudget = format.size.fits(within: budget)
            let pixelRank = fitsBudget ? -format.size.pixelCount : format.size.pixelCount
            let rank = (frameRateRank, fitsBudget ? 0 : 1, pixelRank, -format.fieldOfView)
            if best.map({ rank < $0.rank }) ?? true {
                best = (rank, index)
            }
        }
        return best?.index
    }
}

/// Convert user-visible zoom to native device zoom and clamp it to supported bounds, keeping display and
/// device multipliers distinct.
///
/// 将用户可见倍率转换为设备倍率并限制在支持范围内，区分显示倍率和设备倍率。
enum CameraZoomPolicy {
    static let preferredDisplayFactor: CGFloat = 0.8
    static let displayLimits = 0.5...2.0

    static func boundedDisplayFactor(_ requested: Double) -> Double {
        guard requested.isFinite, requested > 0 else { return Double(preferredDisplayFactor) }
        return min(max(requested, displayLimits.lowerBound), displayLimits.upperBound)
    }

    /// Convert a requested displayed zoom through the lens multiplier and clamp to device limits. Invalid
    /// bounds/multipliers use the explicit safe fallback rather than extrapolating unsupported zoom.
    ///
    /// 将请求显示倍率经镜头系数转换并限制到设备边界，边界/系数无效时使用明确安全回退，不外推不支持倍率。
    static func deviceFactor(
        displayMultiplier: CGFloat,
        minimum: CGFloat,
        maximum: CGFloat,
        requestedDisplayFactor: CGFloat = preferredDisplayFactor
    ) -> CGFloat {
        guard displayMultiplier.isFinite, displayMultiplier > 0,
              minimum.isFinite, maximum.isFinite, minimum <= maximum else {
            return max(1, minimum)
        }
        let requested = CGFloat(boundedDisplayFactor(Double(requestedDisplayFactor))) / displayMultiplier
        return min(max(requested, minimum), maximum)
    }

    static func displayFactor(deviceFactor: CGFloat, displayMultiplier: CGFloat) -> CGFloat {
        deviceFactor * displayMultiplier
    }
}

/// The settings slider follows the default lens. A missing lens falls back to the other camera.
struct CameraZoomRanges: Equatable {
    let front: ClosedRange<Double>?
    let back: ClosedRange<Double>?

    init(front: ClosedRange<Double>?, back: ClosedRange<Double>?) {
        self.front = front.map(Self.limited)
        self.back = back.map(Self.limited)
    }

    private static func limited(_ range: ClosedRange<Double>) -> ClosedRange<Double> {
        let limits = CameraZoomPolicy.displayLimits
        return supported(limits.lowerBound, in: range)...supported(limits.upperBound, in: range)
    }

    func range(prefersBackCamera: Bool) -> ClosedRange<Double>? {
        prefersBackCamera ? (back ?? front) : (front ?? back)
    }

    static func supported(_ ratio: Double, in range: ClosedRange<Double>) -> Double {
        min(max(ratio, range.lowerBound), range.upperBound)
    }
}

/// Demo device-capture preferences, outside HiFace SDK inference configuration.
///
/// Demo 的设备采集偏好；不属于 HiFace SDK 推理配置。
struct DemoCameraSettings: Sendable {
    static let resolutionKey = "HiFaceDemo.camera.analysisResolution"
    static let mirrorCoordinatesKey = "HiFaceDemo.camera.mirrorCoordinates"
    static let zoomRatioKey = "HiFaceDemo.camera.zoomRatio"
    static let prefersBackCameraKey = "HiFaceDemo.camera.prefersBackCamera"

    let analysisResolution: CameraAnalysisResolution
    let mirrorsOverlayCoordinates: Bool
    let zoomRatio: CGFloat
    let prefersBackCamera: Bool

    private static func zoomRatio(defaults: UserDefaults) -> CGFloat {
        let requested = defaults.double(forKey: zoomRatioKey)
        if requested > 0 { return CGFloat(CameraZoomPolicy.boundedDisplayFactor(requested)) }
        return CameraZoomPolicy.preferredDisplayFactor
    }

    static func load(
        defaults: UserDefaults = .standard,
        defaultAnalysisResolution: CameraAnalysisResolution = .low
    ) -> DemoCameraSettings {
        DemoCameraSettings(
            analysisResolution: CameraAnalysisResolution(
                storedValue: defaults.string(forKey: resolutionKey),
                fallback: defaultAnalysisResolution
            ),
            mirrorsOverlayCoordinates: defaults.bool(forKey: mirrorCoordinatesKey),
            zoomRatio: zoomRatio(defaults: defaults),
            prefersBackCamera: defaults.bool(forKey: prefersBackCameraKey)
        )
    }
}
