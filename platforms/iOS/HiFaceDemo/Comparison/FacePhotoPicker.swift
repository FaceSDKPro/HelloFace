import Foundation
import HiFace
import ImageIO
@preconcurrency import PhotosUI
import SwiftUI
import UniformTypeIdentifiers

/// Single-image screens decode in the picker. Library imports receive lazy loaders.
struct FacePhotoPicker: UIViewControllerRepresentable {
    nonisolated static let imageSearchMaximumPixelSize = 2_048
    static let libraryLimit = 100
    typealias Loader = @MainActor (FaceSearchImportControl) async -> LibraryPhoto?
    private enum Destination {
        case single(Int, @MainActor (Result<HiFaceRGBAImage, HiFaceError>?) -> Void)
        case library(@MainActor ([Loader]) -> Void)
    }
    private let destination: Destination
    private var onDecodeStarted: (@MainActor () -> Void)?

    init(maximumPixelSize: Int = 1_080,
         onDecodeStarted: (@MainActor () -> Void)? = nil,
         onCompletion: @escaping @MainActor (Result<HiFaceRGBAImage, HiFaceError>?) -> Void) {
        self.onDecodeStarted = onDecodeStarted
        destination = .single(maximumPixelSize, onCompletion)
    }

    private init(_ destination: Destination) { self.destination = destination }

    static func library(_ receive: @escaping @MainActor ([Loader]) -> Void) -> FacePhotoPicker {
        FacePhotoPicker(.library(receive))
    }

    func makeCoordinator() -> Coordinator { Coordinator(parent: self) }

    func makeUIViewController(context: Context) -> PHPickerViewController {
        var configuration = PHPickerConfiguration(photoLibrary: .shared())
        configuration.filter = .images
        if case .library = destination { configuration.selectionLimit = Self.libraryLimit }
        else { configuration.selectionLimit = 1 }
        configuration.preferredAssetRepresentationMode = .current
        let picker = PHPickerViewController(configuration: configuration)
        picker.delegate = context.coordinator
        return picker
    }

    func updateUIViewController(_ uiViewController: PHPickerViewController, context: Context) {}

    static func dismantleUIViewController(_ uiViewController: PHPickerViewController, coordinator: Coordinator) {
        coordinator.cancel()
    }

    /// Own the picker decoding Progress and invalidation flag. Cancel decoding and reject queued
    /// main-actor delivery when the SwiftUI picker is dismantled.
    ///
    /// 持有选图解码 Progress 及失效标志；SwiftUI 选择器拆卸时取消解码并拒绝已排队的主 actor 交付。
    @MainActor
    final class Coordinator: NSObject, PHPickerViewControllerDelegate {
        private let parent: FacePhotoPicker
        private var decoding: Progress?
        // Dismantling the picker invalidates deliveries already queued for MainActor.
        private var invalidated = false

        init(parent: FacePhotoPicker) { self.parent = parent }

        /// Invalidate queued main-actor deliveries before cancelling the current decode Progress.
        /// Dismantling the picker must call this even if the provider completes later.
        ///
        /// 先作废已排队主 actor 交付，再取消当前解码 Progress；拆卸选择器时须调用，即使 provider 稍后才完成。
        func cancel() {
            invalidated = true
            decoding?.cancel()
            decoding = nil
        }

        func picker(_ picker: PHPickerViewController, didFinishPicking results: [PHPickerResult]) {
            guard !invalidated else { return }
            switch parent.destination {
            case .library(let receive):
                receive(results.map { selection in
                    { control in await FacePhotoPicker.load(selection, control: control) }
                })
            case let .single(size, completion):
                decode(results.first, maximumPixelSize: size, completion: completion)
            }
        }

        private func decode(_ selection: PHPickerResult?, maximumPixelSize: Int,
                            completion: @escaping @MainActor (Result<HiFaceRGBAImage, HiFaceError>?) -> Void) {
            guard let provider = selection?.itemProvider else {
                completion(nil)
                return
            }
            // File representation avoids copying an entire large HEIF/JPEG into Data. Decode thumbnails
            // synchronously inside the callback so temporary system URLs never escape their lifetime.
            //
            // 文件表示避免先把大尺寸 HEIF/JPEG 整体复制进 Data；回调内同步完成缩略解码，
            // 不让系统临时 URL 逃出其有效生命周期。
            parent.onDecodeStarted?()
            decoding = provider.loadFileRepresentation(forTypeIdentifier: UTType.image.identifier) { [weak self] url, error in
                let result: Result<HiFaceRGBAImage, HiFaceError>
                if let url {
                    result = StaticPhotoDecoder.decode(fileURL: url, maximumPixelSize: maximumPixelSize)
                } else {
                    result = .failure(HiFaceError(
                        code: .unsupportedFormat,
                        message: "Unable to read selected image: \(error?.localizedDescription ?? "missing file")"
                    ))
                }
                Task { @MainActor [weak self] in
                    // Decoding or MainActor delivery may finish after picker destruction; never overwrite a newer
                    // selection or an exited screen.
                    //
                    // 解码或 MainActor 交付可能晚于选择器销毁，不能覆盖后续选择或已退出的页面。
                    guard let self, !self.invalidated else { return }
                    self.decoding = nil
                    completion(result)
                }
            }
        }
    }
    // Keep the provider alive after the sheet closes. Its temporary URL is valid only in the callback.
    private static func load(_ selection: PHPickerResult, control: FaceSearchImportControl) async -> LibraryPhoto? {
        let suggestedName = selection.itemProvider.suggestedName
        var token: UUID?
        defer { if let token { control.unregister(token) } }
        return await withCheckedContinuation { continuation in
            let task = selection.itemProvider.loadFileRepresentation(forTypeIdentifier: UTType.image.identifier) { url, _ in
                guard let url, let image = try? StaticPhotoDecoder.decode(fileURL: url).get() else {
                    continuation.resume(returning: nil)
                    return
                }
                continuation.resume(returning: LibraryPhoto(image: image, filename: url.lastPathComponent,
                                                            suggestedName: suggestedName))
            }
            token = control.register { task.cancel() }
        }
    }
}

/// Size-limited decoder shared by gallery selection and face-library image import.
///
/// 相册和人脸库图片导入共用的限尺寸解码器。
enum StaticPhotoDecoder {
    /// Preserve original resolution within the limit; downsample only oversized images and apply EXIF
    /// orientation.
    ///
    /// 原图在指定上限内保持分辨率，仅超限时降采样，并应用 EXIF 方向。
    static func decode(fileURL: URL, maximumPixelSize: Int = 1_080) -> Result<HiFaceRGBAImage, HiFaceError> {
        let sourceOptions: [CFString: Any] = [kCGImageSourceShouldCache: false]
        guard let source = CGImageSourceCreateWithURL(fileURL as CFURL, sourceOptions as CFDictionary) else {
            return .failure(HiFaceError(code: .unsupportedFormat, message: "Unable to decode selected image"))
        }
        return decode(source: source, maximumPixelSize: maximumPixelSize)
    }

    /// Network import enters here only after enforcing the 20 MB limit; also downsample and apply EXIF
    /// orientation.
    ///
    /// 网络导入只在 20 MB 上限检查后进入这里，同样降采样并应用 EXIF 方向。
    static func decode(data: Data) -> Result<HiFaceRGBAImage, HiFaceError> {
        let sourceOptions: [CFString: Any] = [kCGImageSourceShouldCache: false]
        guard let source = CGImageSourceCreateWithData(data as CFData, sourceOptions as CFDictionary) else {
            return .failure(HiFaceError(code: .unsupportedFormat, message: "Unable to decode selected image"))
        }
        return decode(source: source, maximumPixelSize: 1_080)
    }

    private static func decode(source: CGImageSource, maximumPixelSize: Int) -> Result<HiFaceRGBAImage, HiFaceError> {
        guard (2...FacePhotoPicker.imageSearchMaximumPixelSize).contains(maximumPixelSize) else {
            return .failure(HiFaceError(code: .invalidArgument, message: "Image limit must be within 2...\(FacePhotoPicker.imageSearchMaximumPixelSize)"))
        }
        let thumbnailOptions: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maximumPixelSize,
            kCGImageSourceShouldCacheImmediately: true
        ]
        guard let image = CGImageSourceCreateThumbnailAtIndex(
            source,
            0,
            thumbnailOptions as CFDictionary
        ) else {
            return .failure(HiFaceError(code: .unsupportedFormat, message: "Unable to render selected image"))
        }
        do {
            return .success(try HiFaceRGBAImage(cgImage: image))
        } catch let error as HiFaceError {
            return .failure(error)
        } catch {
            return .failure(HiFaceError(code: .invalidArgument, message: "Invalid selected image: \(error)"))
        }
    }
}
