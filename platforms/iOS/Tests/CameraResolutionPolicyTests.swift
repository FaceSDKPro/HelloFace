import Foundation

/// Device-independent format-selection regressions; compile alongside CameraResolutionPolicy.swift.
///
/// 不依赖真机的格式选择回归测试。编译时同时传入 CameraResolutionPolicy.swift。
@main
struct CameraResolutionPolicyTests {
    static func main() {
        precondition(CameraFrameRatePolicy.searchPreviewRates == [20, 10])
        precondition(CameraFrameRatePolicy.searchActive.analysis == 20 && CameraFrameRatePolicy.searchIdle.analysis == 5)
        let limit = CameraFrameSize(width: 1920, height: 1080)
        func option(_ width: Int, _ height: Int, fov: Float = 60) -> CameraFormatOption {
            CameraFormatOption(size: CameraFrameSize(width: width, height: height), fieldOfView: fov)
        }
        func select(_ formats: [CameraFormatOption], _ tier: CameraAnalysisResolution) -> Int? {
            CameraResolutionPolicy.selectIndex(from: formats, tier: tier, sdkLimit: limit)
        }

        let typical = [option(3840, 2160), option(1920, 1080), option(640, 480), option(1280, 720)]
        precondition(select(typical, .low) == 2)
        precondition(select(typical, .medium) == 3)
        precondition(select(typical, .high) == 3)
        let fourThree = [option(640, 480), option(1280, 960), option(1440, 1080)]
        precondition(select(fourThree, .low) == 0)
        precondition(select(fourThree, .medium) == 1)
        precondition(select(fourThree, .high) == 2)
        precondition(select([], .high) == nil)
        precondition(select([option(3840, 2160), option(1440, 1440)], .high) == nil)
        precondition(select([option(1920, 1080), option(1280, 720)], .low) == 1)
        precondition(select([option(640, 480), option(960, 540)], .medium) == 1)
        precondition(select([option(640, 480)], .high) == 0)
        precondition(select([option(1080, 1920)], .high) == 0)
        precondition(select([option(1920, 1081), option(0, 480), option(641, 480)], .high) == nil)
        precondition(select([option(1280, 720, fov: 50), option(1280, 720, fov: 65)], .medium) == 1)
        precondition(select([option(1280, 720), option(1280, 720)], .medium) == 0)

        // Fixed-30-FPS Mac cameras must work on ordinary screens and with 20/5 FPS search analysis.
        //
        // Mac 固定 30 FPS 摄像头能用于普通页面，也必须能用于 20/5 FPS 搜索分析。
        func captureOption(_ width: Int, _ height: Int, minimum: Double, maximum: Double) -> CameraFormatOption {
            CameraFormatOption(
                size: CameraFrameSize(width: width, height: height),
                fieldOfView: 60,
                frameRateRanges: [CameraFrameRateRange(minimum: minimum, maximum: maximum)]
            )
        }
        func searchSelect(_ formats: [CameraFormatOption]) -> Int? {
            CameraResolutionPolicy.selectIndex(
                from: formats, tier: .high, sdkLimit: limit, preferredFrameRates: CameraFrameRatePolicy.searchPreviewRates
            )
        }
        let fixed30 = captureOption(1280, 720, minimum: 30, maximum: 30)
        func rate(_ target: Double, _ values: [(Double, Double)]) -> Double? {
            CameraFrameRatePolicy.select(target: target, ranges: values.map {
                CameraFrameRateRange(minimum: $0.0, maximum: $0.1)
            })?.framesPerSecond
        }
        precondition(rate(5, [(5, 30)]) == 5)
        precondition(rate(10, [(5, 30), (10, 10), (15, 15)]) == 10)
        precondition(rate(20, [(5, 30)]) == 20)
        precondition(rate(5, [(30, 30), (10, 10), (15, 15)]) == 10)
        precondition(rate(15, [(30, 30), (10, 10), (15, 15)]) == 15)
        precondition(rate(5, [(30, 30)]) == 30)
        precondition(rate(15, [(10, 10), (30, 30)]) == 30)
        precondition(rate(15, [(5, 5), (10, 10)]) == 10)
        precondition(rate(5, [(7.5, 30), (10, 30)]) == 10)
        precondition(rate(5, [(7.5, 9)]) == 9)
        precondition(rate(5, [(12, 30)]) == 15)
        precondition(rate(5, [(7.5, 7.5)]) == 7.5)
        precondition(rate(5, []) == nil)
        precondition(rate(5, [(0, 0), (30, 15), (.nan, 30), (1, .infinity)]) == nil)
        precondition(rate(0, [(5, 30)]) == nil && rate(.nan, [(5, 30)]) == nil)
        precondition(CameraFrameRatePolicy.select(target: 5, ranges: [
            CameraFrameRateRange(minimum: 0, maximum: 0),
            CameraFrameRateRange(minimum: 10, maximum: 15)
        ])?.rangeIndex == 1)
        precondition(searchSelect([fixed30]) == 0)
        precondition(searchSelect([captureOption(1280, 720, minimum: 10, maximum: 15),
                                   captureOption(1280, 720, minimum: 10, maximum: 20)]) == 1)
        precondition(fixed30.supportsFrameRate(30))
        precondition(!fixed30.supportsFrameRate(15))
        precondition(!fixed30.supportsFrameRate(5))
        let activeOnly = captureOption(1280, 720, minimum: 15, maximum: 30)
        let variable = captureOption(1280, 720, minimum: 5, maximum: 30)
        precondition(searchSelect([fixed30, activeOnly, variable]) == 2)
        precondition(searchSelect([fixed30, activeOnly]) == 1)
        precondition(searchSelect([activeOnly]) == 0)
        // Frame-rate fallback must not relax SDK dimension or even-sized NV12 requirements.
        //
        // 帧率回退不能放宽 SDK 的尺寸或 NV12 偶数尺寸约束。
        precondition(searchSelect([captureOption(3840, 2160, minimum: 5, maximum: 30), fixed30]) == 1)
        precondition(searchSelect([captureOption(3840, 2160, minimum: 30, maximum: 30)]) == nil)
        precondition(searchSelect([captureOption(641, 480, minimum: 30, maximum: 30)]) == nil)
        precondition(CameraAnalysisResolution(storedValue: "standard") == .low)
        precondition(CameraAnalysisResolution(storedValue: nil) == .low)
        precondition(CameraAnalysisResolution(storedValue: "corrupt") == .low)
        precondition(CameraAnalysisResolution(storedValue: nil, fallback: .high) == .high)
        precondition(CameraAnalysisResolution(storedValue: "low", fallback: .high) == .low)
        precondition(CameraAnalysisResolution(storedValue: "medium", fallback: .high) == .medium)
        precondition(CameraAnalysisResolution(storedValue: "high", fallback: .low) == .high)
        for tier in CameraAnalysisResolution.allCases {
            precondition(CameraAnalysisResolution(storedValue: tier.rawValue) == tier)
        }
        // Both cameras default to 1.0× on screen, even when the virtual rear camera uses a different device factor.
        //
        // 前后摄像头默认显示倍率均为 1.0×，后置虚拟相机的内部倍率按显示系数换算。
        precondition(CameraZoomPolicy.deviceFactor(displayMultiplier: 1, minimum: 1, maximum: 8) == 1)
        let rearZoom = CameraZoomPolicy.deviceFactor(displayMultiplier: 0.5, minimum: 1, maximum: 8)
        precondition(rearZoom == 2)
        precondition(CameraZoomPolicy.displayFactor(deviceFactor: rearZoom, displayMultiplier: 0.5) == 1)
        precondition(CameraZoomPolicy.deviceFactor(
            displayMultiplier: 0.5, minimum: 1, maximum: 8, requestedDisplayFactor: 0.8
        ) == 1.6)
        precondition(CameraZoomPolicy.deviceFactor(displayMultiplier: 0.5, minimum: 2, maximum: 8) == 2)
        precondition(CameraZoomPolicy.deviceFactor(
            displayMultiplier: 0.5, minimum: 1, maximum: 8, requestedDisplayFactor: 2.5
        ) == 4)
        precondition(CameraZoomPolicy.deviceFactor(
            displayMultiplier: 1, minimum: 1, maximum: 2, requestedDisplayFactor: 2.5
        ) == 2)
        precondition(CameraZoomPolicy.deviceFactor(
            displayMultiplier: 0.25, minimum: 1, maximum: 10, requestedDisplayFactor: 0.1
        ) == 2)
        precondition(CameraZoomPolicy.deviceFactor(
            displayMultiplier: 1, minimum: 0.8, maximum: 1.5, requestedDisplayFactor: 2
        ) == 1.5)
        let lenses = CameraZoomRanges(front: 0.8...1.5, back: 0.3...10)
        precondition(lenses.range(prefersBackCamera: false) == 0.8...1.5)
        precondition(lenses.range(prefersBackCamera: true) == 0.5...2)
        precondition(CameraZoomRanges(front: nil, back: 1...1).range(prefersBackCamera: false) == 1...1)
        precondition(CameraZoomRanges(front: nil, back: nil).range(prefersBackCamera: true) == nil)
        precondition(CameraZoomRanges.supported(7, in: lenses.front!) == 1.5)
        precondition(CameraZoomRanges.supported(0.5, in: lenses.front!) == 0.8)
        precondition(CameraZoomRanges.supported(0.8, in: lenses.back!) == 0.8)
        let zoomSuite = "HiFaceDemo.ZoomTest.\(UUID().uuidString)"
        let zoomDefaults = UserDefaults(suiteName: zoomSuite)!
        defer { zoomDefaults.removePersistentDomain(forName: zoomSuite) }
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).zoomRatio == 1)
        precondition(!DemoCameraSettings.load(defaults: zoomDefaults).prefersBackCamera)
        zoomDefaults.set(true, forKey: DemoCameraSettings.prefersBackCameraKey)
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).zoomRatio == 1)
        zoomDefaults.set(0.8, forKey: DemoCameraSettings.zoomRatioKey)
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).zoomRatio == 0.8)
        zoomDefaults.set(2.5, forKey: DemoCameraSettings.zoomRatioKey)
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).zoomRatio == 2)
        zoomDefaults.set(0.2, forKey: DemoCameraSettings.zoomRatioKey)
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).zoomRatio == 0.5)
        precondition(DemoCameraSettings.load(defaults: zoomDefaults).prefersBackCamera)

        // Arbitrary formats, orientations, and SDK limits must never select out-of-bounds or odd-sized
        // dimensions.
        //
        // 不同镜头的任意格式组合、横竖方向和 SDK 上限下均不得选到越界或奇数尺寸。
        let inventory = typical + [option(720, 1280), option(960, 540), option(1440, 1440), option(641, 480)]
        var combinations = 0
        for mask in 0..<(1 << inventory.count) {
            let formats = inventory.indices.filter { mask & (1 << $0) != 0 }.map { inventory[$0] }
            for tier in CameraAnalysisResolution.allCases {
                for sdkLimit in [limit, CameraFrameSize(width: 1280, height: 720)] {
                    let chosen = CameraResolutionPolicy.selectIndex(from: formats, tier: tier, sdkLimit: sdkLimit)
                    if let chosen {
                        precondition(formats[chosen].size.fits(within: sdkLimit))
                        let withinBudget = formats.filter {
                            $0.size.fits(within: sdkLimit) && $0.size.fits(within: tier.preferredSize)
                        }
                        if !withinBudget.isEmpty {
                            precondition(formats[chosen].size.fits(within: tier.preferredSize))
                            precondition(formats[chosen].size.pixelCount == withinBudget.map(\.size.pixelCount).max())
                        }
                    } else {
                        precondition(!formats.contains { $0.size.fits(within: sdkLimit) })
                    }
                    combinations += 1
                }
            }
        }
        for producerRate in [20.0, 24.0, 25.0, 30.0, 60.0] {
            var cadence = CameraFrameCadence()
            let accepted = (0...Int(producerRate * 4)).filter {
                cadence.accepts(timestamp: Double($0) / producerRate, interval: 1 / 20)
            }.count
            precondition(accepted == 81, "Non-divisor camera rates must retain 20 FPS analysis")
            precondition(cadence.accepts(timestamp: 10, interval: 1 / 20))
            precondition(!cadence.accepts(timestamp: 10, interval: 1 / 20), "No catch-up burst after a stall")
            cadence.reset()
            precondition(cadence.accepts(timestamp: 10.001, interval: 1 / 20))
            precondition(cadence.accepts(timestamp: 1, interval: 1 / 20), "A restarted camera clock resets cadence")
        }
        var idleCadence = CameraFrameCadence()
        precondition((0...40).filter { idleCadence.accepts(timestamp: Double($0) / 10, interval: 0.2) }.count == 21)
        print("Camera resolution/frame-rate/zoom/cadence policy: targeted checks and \(combinations) format combinations passed")
    }
}
