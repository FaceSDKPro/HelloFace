import SwiftUI

/// Persist Demo camera preferences such as analysis tier, coordinate correction, and display zoom.
/// Controls edit camera/display policy; SDK face decisions are unaffected.
///
/// 保存分析档位、坐标修正及显示倍率等 Demo 相机偏好；控件编辑相机/显示策略，不参与 SDK 人脸判定。
struct CameraSettingsView: View {
    // An empty value shows no selected tier and leaves the default to the current camera feature.
    @AppStorage(DemoCameraSettings.resolutionKey)
    private var resolution = ""
    // Extra overlay-coordinate correction is independent of the camera preview's mirroring.
    @AppStorage(DemoCameraSettings.mirrorCoordinatesKey)
    private var mirrorsOverlayCoordinates = false
    @AppStorage(DemoCameraSettings.zoomRatioKey)
    private var zoomRatio = Double(CameraZoomPolicy.preferredDisplayFactor)
    @AppStorage(DemoCameraSettings.prefersBackCameraKey)
    private var prefersBackCamera = false
    @State private var zoomRanges = CameraZoomRanges(front: nil, back: nil)

    var body: some View {
        Form {
            Section {
                Picker(DemoL10n.text("默认摄像头"), selection: $prefersBackCamera) {
                    Text(DemoL10n.text("前置")).tag(false)
                    Text(DemoL10n.text("后置")).tag(true)
                }
                .pickerStyle(.segmented)
            } header: {
                Text(DemoL10n.text("默认摄像头"))
            }

            Section {
                ForEach(CameraAnalysisResolution.allCases) { value in
                    resolutionRow(value)
                }
            } header: {
                Text(DemoL10n.text("摄像头分辨率"))
            } footer: {
                VStack(alignment: .leading, spacing: 4) {
                    Text(DemoL10n.text("根据你的业务场景，配置合适的摄像头支持的分辨率。"))
                    Text(DemoL10n.text("未选择档位时，实时人脸搜索使用高档，其他相机功能使用低档。"))
                }
            }

            Section {
                Toggle(DemoL10n.text("相机坐标镜像校正"), isOn: $mirrorsOverlayCoordinates)
            } header: {
                Text(DemoL10n.text("画面校正"))
            } footer: {
                Text(DemoL10n.text("默认关闭；标记与预览左右相反时开启，不改变画面。"))
            }

            Section {
                if let range = zoomRanges.range(prefersBackCamera: prefersBackCamera) {
                    zoomControls(range: range)
                } else {
                    Text(DemoL10n.text("无法读取镜头变焦范围")).foregroundStyle(.secondary)
                }
            } header: {
                Text(DemoL10n.text("变焦倍率"))
            }

            Section {
                Label(DemoL10n.text("设置自动保存，重新进入相机页面后生效。"), systemImage: "info.circle")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
                    .padding(.vertical, 4)
            }
        }
        .preferredColorScheme(.light)
        .navigationBarHidden(false)
        .tint(DemoTheme.contentAccent)
        .navigationTitle(DemoL10n.text("SDK参数设置"))
        .navigationBarTitleDisplayMode(.inline)
        .onAppear {
            zoomRanges = CameraPipeline.displayZoomRanges(resolution: resolution)
        }
        .onChange(of: resolution) { value in
            zoomRanges = CameraPipeline.displayZoomRanges(resolution: value)
        }
    }

    @ViewBuilder
    private func zoomControls(range: ClosedRange<Double>) -> some View {
        let target = boundedZoom(in: range)
        if range.lowerBound == range.upperBound {
            Text(DemoL10n.text("固定倍率 {0}", [zoomLabel(range.lowerBound)]))
        } else {
            HStack {
                Text(DemoL10n.text("目标倍率"))
                Spacer()
                Text(zoomLabel(target)).foregroundStyle(.secondary)
            }
            Slider(value: Binding(get: { boundedZoom(in: range) }, set: { zoomRatio = $0 }), in: range) {
                Text(DemoL10n.text("变焦倍率"))
            } minimumValueLabel: {
                Text(zoomLabel(range.lowerBound))
            } maximumValueLabel: {
                Text(zoomLabel(range.upperBound))
            }
            .accessibilityValue(zoomLabel(target))
            if let front = zoomRanges.front, let back = zoomRanges.back, front != back {
                Text(DemoL10n.text("前摄 {0} · 后摄 {1}", [
                    zoomLabel(boundedZoom(in: front)),
                    zoomLabel(boundedZoom(in: back))
                ])).foregroundStyle(.secondary)
            }
            Button(DemoL10n.text("恢复默认倍率")) { zoomRatio = Double(CameraZoomPolicy.preferredDisplayFactor) }
                .disabled(zoomRatio == Double(CameraZoomPolicy.preferredDisplayFactor))
        }
    }

    private func boundedZoom(in range: ClosedRange<Double>) -> Double {
        let requested = CameraZoomPolicy.boundedDisplayFactor(zoomRatio)
        return CameraZoomRanges.supported(requested, in: range)
    }

    private func zoomLabel(_ ratio: Double) -> String {
        "\(ratio.formatted(.number.precision(.fractionLength(2))))×"
    }

    private func resolutionRow(_ value: CameraAnalysisResolution) -> some View {
        let selected = resolution == value.rawValue
        return Button {
            resolution = value.rawValue
        } label: {
            HStack(spacing: 12) {
                VStack(alignment: .leading, spacing: 5) {
                    Text(value.title).foregroundStyle(.primary)
                    Text(value.detail)
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 0)
                Image(systemName: "checkmark")
                    .font(.body.weight(.semibold))
                    .foregroundStyle(DemoTheme.contentAccent)
                    .opacity(selected ? 1 : 0)
                    .accessibilityHidden(true)
            }
            .padding(.vertical, 5)
            .frame(maxWidth: .infinity, minHeight: 44, alignment: .leading)
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("\(value.title)，\(value.detail)")
        .accessibilityAddTraits(selected ? .isSelected : [])
    }
}
