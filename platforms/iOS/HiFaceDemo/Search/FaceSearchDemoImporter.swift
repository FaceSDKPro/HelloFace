import Foundation
import HiFace

enum FaceSearchDemoImportKind: String, Identifiable, Sendable {
    case features, images, local

    var id: String { rawValue }
    var title: String {
        switch self {
        case .features: DemoL10n.text("导入人脸特征编码")
        case .images: DemoL10n.text("导入网络人脸图")
        case .local: DemoL10n.text("导入本地人脸图")
        }
    }
}

/// Final committed-entry/failure counts and cooperative-stop status for an import.
///
/// 导入最终已提交条数、失败数及协作式停止状态。
struct FaceSearchDemoImportSummary: Sendable {
    let imported: Int
    let failed: Int
    var stopped: Bool = false
}

/// Import progress separating processed inputs from successfully committed entries and failed inputs.
///
/// 区分已处理输入、已成功提交条目和失败输入的导入进度。
struct FaceSearchDemoImportProgress: Sendable {
    let processed: Int
    let total: Int
    let imported: Int
    let failed: Int
}

/// Bulk importer for Demo Resources, outside the SDK. Write features in batches of 1,000 and use
/// bounded image prefetch with serialized extraction. Replace demonstration URLs with authorized face-
/// test images and use a CDN for business integration.
///
/// Demo Resources 专用批量导入器；数据不属于 SDK。特征按 1000 条写库，图片有界预下载、串行提取。
/// images_200.json 仅供演示；业务接入时替换为已获授权的人脸测试图片 URL，并使用 CDN 加速。
enum FaceSearchDemoImporter {
    private static let featureCount = 10_000
    private static let imageCount = 200
    private static let featureBatchSize = 1_000
    // Keep fewer extracted image features pending before each database commit.
    private static let imageBatchSize = 100
    // Downloads overlap; the loop consumes and extracts one completed image at a time.
    private static let imagePrefetchCount = 5
    private static let maximumImageBytes = 20 * 1_024 * 1_024

    static func importFeatures(
        database: FaceSearchDatabase,
        control: FaceSearchImportControl,
        progress: @escaping @MainActor @Sendable (FaceSearchDemoImportProgress) -> Void
    ) async throws -> FaceSearchDemoImportSummary {
        let manifest: FeatureManifest = try decodeResource(named: "features_10000")
        guard manifest.schemaVersion == 1,
              manifest.featureFormat == "HF1",
              manifest.featureSpaceId == FaceFeatureFormat.featureSpaceID,
              manifest.entryCount == featureCount,
              manifest.entries.count == featureCount else {
            throw invalidManifest("Feature JSON header or entry count is invalid")
        }
        var imported = 0
        var batch: [FaceSearchFeatureEntry] = []
        for value in manifest.entries {
            try Task.checkCancellation()
            if control.isStopped { break }
            batch.append(try FaceSearchFeatureEntry(
                    faceID: value.faceID,
                    feature: value.feature,
                    updateTimeMilliseconds: value.updateTimeMillis,
                    tag: value.tag,
                    group: value.group, extra: value.extra
                ))
            if batch.count == featureBatchSize {
                // saveFeatures commits the whole batch atomically. Count it only after the write succeeds.
                //
                // saveFeatures 原子写入整批记录，写入成功后才计入已导入数量。
                try await database.saveFeatures(batch)
                await FacePhotoStore.remove(faceIDs: batch.map(\.faceID))
                imported += batch.count
                batch.removeAll(keepingCapacity: true)
                await progress(FaceSearchDemoImportProgress(processed: imported, total: featureCount,
                                                            imported: imported, failed: 0))
            }
        }
        if !batch.isEmpty {
            try await database.saveFeatures(batch)
            await FacePhotoStore.remove(faceIDs: batch.map(\.faceID))
            imported += batch.count
        }
        await progress(FaceSearchDemoImportProgress(processed: imported, total: featureCount,
                                                    imported: imported, failed: 0))
        return FaceSearchDemoImportSummary(imported: imported, failed: 0,
                                           stopped: control.isStopped && imported < featureCount)
    }

    static func importImages(
        sdk: HiFaceSDK,
        database: FaceSearchDatabase,
        control: FaceSearchImportControl,
        downloadImage: @escaping @Sendable (String) async throws -> Data = { try await download($0) },
        progress: @escaping @MainActor @Sendable (FaceSearchDemoImportProgress) -> Void
    ) async throws -> FaceSearchDemoImportSummary {
        let manifest: ImageManifest = try decodeResource(named: "images_200")
        guard manifest.schemaVersion == 1,
              manifest.imageFormat == "url",
              manifest.entryCount == imageCount,
              manifest.entries.count == imageCount else {
            throw invalidManifest("Image JSON header or entry count is invalid")
        }
        var processed = 0
        var imported = 0
        var failed = 0
        var batch: [FaceSearchFeatureEntry] = []
        var nextToStart = 0
        try await withThrowingTaskGroup(of: DownloadedImage.self) { downloads in
            while nextToStart < min(imagePrefetchCount, manifest.entries.count) {
                let value = manifest.entries[nextToStart]
                downloads.addTask {
                    await controlledDownload(value, control: control, downloadImage: downloadImage)
                }
                nextToStart += 1
            }

            while let downloaded = try await downloads.next() {
                try Task.checkCancellation()
                if control.isStopped { downloads.cancelAll(); break }
                // Consume in completion order and replenish before decoding, preventing a slow request from blocking
                // later images.
                //
                // 按完成顺序消费，并在解码前补位，避免慢请求阻塞后续图片。
                if nextToStart < manifest.entries.count {
                    let value = manifest.entries[nextToStart]
                    downloads.addTask {
                        await controlledDownload(value, control: control, downloadImage: downloadImage)
                    }
                    nextToStart += 1
                }
                guard let data = downloaded.data else {
                    failed += 1
                    processed += 1
                    // Update after each image; report the final image only after its batch is saved to avoid duplicate
                    // terminal progress.
                    //
                    // 每张结束立即更新；最后一张在尾批写库完成后报告，避免重复终值。
                    if processed < imageCount { await progress(FaceSearchDemoImportProgress(
                        processed: processed, total: imageCount, imported: imported, failed: failed)) }
                    continue
                }

                try Task.checkCancellation()
                do {
                    let image = try StaticPhotoDecoder.decode(data: data).get()
                    if control.isStopped { downloads.cancelAll(); break }
                    // Bulk import needs only the HF1 feature. extractFeature skips the aligned preview.
                    //
                    // 批量入库只需 HF1 特征，extractFeature 可省去生成对齐预览图的开销。
                    switch await sdk.extractFeature(from: image) {
                    case .success(let feature):
                        try Task.checkCancellation()
                        let value = downloaded.entry
                        batch.append(try FaceSearchFeatureEntry(
                            faceID: value.faceID,
                            feature: feature,
                            updateTimeMilliseconds: value.updateTimeMillis,
                            tag: value.tag,
                            group: value.group, extra: value.extra
                        ))
                    case .failure:
                        failed += 1
                    }
                } catch is CancellationError {
                    throw CancellationError()
                } catch {
                    failed += 1
                }
                processed += 1
                if batch.count >= imageBatchSize {
                    try Task.checkCancellation()
                    try await database.saveFeatures(batch)
                    await FacePhotoStore.remove(faceIDs: batch.map(\.faceID))
                    imported += batch.count
                    batch.removeAll(keepingCapacity: true)
                }
                if processed < imageCount { await progress(FaceSearchDemoImportProgress(
                    processed: processed, total: imageCount, imported: imported, failed: failed)) }
                if control.isStopped { downloads.cancelAll(); break }
            }
        }
        if !batch.isEmpty {
            try Task.checkCancellation()
            try await database.saveFeatures(batch)
            await FacePhotoStore.remove(faceIDs: batch.map(\.faceID))
            imported += batch.count
        }
        await progress(FaceSearchDemoImportProgress(processed: processed, total: imageCount,
                                                    imported: imported, failed: failed))
        return FaceSearchDemoImportSummary(imported: imported, failed: failed,
                                           stopped: control.isStopped && processed < imageCount)
    }

    private static func controlledDownload(_ entry: ImageManifestEntry,
                                          control: FaceSearchImportControl,
                                          downloadImage: @escaping @Sendable (String) async throws -> Data) async -> DownloadedImage {
        if control.isStopped { return DownloadedImage(entry: entry, data: nil) }
        let task = Task { try await downloadImage(entry.imageURL) }
        let token = control.register { task.cancel() }
        defer { control.unregister(token) }
        let data = try? await withTaskCancellationHandler {
            try await task.value
        } onCancel: {
            task.cancel()
        }
        return DownloadedImage(entry: entry, data: data)
    }

    private static func download(_ address: String) async throws -> Data {
        guard let url = URL(string: address), url.scheme == "https" else {
            throw HiFaceError(code: .invalidArgument, message: "Demo image URL must use HTTPS")
        }
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 30)
        request.setValue("image/*", forHTTPHeaderField: "Accept")
        let (fileURL, response) = try await URLSession.shared.download(for: request)
        defer { try? FileManager.default.removeItem(at: fileURL) }
        guard let http = response as? HTTPURLResponse,
              (200..<300).contains(http.statusCode),
              response.expectedContentLength <= Int64(maximumImageBytes) else {
            throw HiFaceError(code: .processingFailed, message: "Unable to download demo image")
        }
        try Task.checkCancellation()
        let fileSize = try fileURL.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
        guard fileSize > 0, fileSize <= maximumImageBytes else {
            throw HiFaceError(code: .processingFailed, message: "Unable to download demo image")
        }
        return try Data(contentsOf: fileURL, options: .mappedIfSafe)
    }

    private static func decodeResource<Value: Decodable>(named name: String) throws -> Value {
        guard let url = Bundle.main.url(forResource: name, withExtension: "json") else {
            throw invalidManifest("Bundled \(name).json is missing")
        }
        do { return try JSONDecoder().decode(Value.self, from: Data(contentsOf: url)) }
        catch { throw invalidManifest("Invalid bundled \(name).json: \(error.localizedDescription)") }
    }

    private static func invalidManifest(_ message: String) -> HiFaceError {
        HiFaceError(code: .invalidArgument, message: message)
    }
}

/// Decoded feature-exchange envelope binding schema, HF1 feature space, declared count, and entry list
/// before import.
///
/// 导入前解码的特征交换外层，绑定格式、HF1 特征空间、声明数量及条目列表。
private struct FeatureManifest: Decodable, Sendable {
    let schemaVersion: Int
    let featureFormat: String
    let featureSpaceId: String
    let entryCount: Int
    let entries: [FeatureManifestEntry]
}

/// One HF1 import record with identity metadata and update time; decoding preserves the external field
/// names.
///
/// 一条含身份资料及更新时间的 HF1 导入记录，解码保留外部字段名称。
private struct FeatureManifestEntry: Decodable, Sendable {
    let faceID: String
    let feature: String
    let group: String
    let tag: String
    let extra: String?
    let updateTimeMillis: Int64

    /// Feature-manifest JSON keys mapping faceId to the Swift faceID property.
    ///
    /// 将特征清单 JSON 的 faceId 映射到 Swift faceID 属性的字段名。
    private enum CodingKeys: String, CodingKey {
        case faceID = "faceId", feature, group, tag, extra, updateTimeMillis
    }
}

/// Decoded image-import envelope declaring format, entry count, and downloadable source records.
///
/// 声明格式、条目数量和可下载来源记录的已解码图片导入外层。
private struct ImageManifest: Decodable, Sendable {
    let schemaVersion: Int
    let imageFormat: String
    let entryCount: Int
    let entries: [ImageManifestEntry]
}

/// Image source URL plus identity metadata used for download, extraction, and subsequent confirmed batch
/// persistence.
///
/// 下载、提取及后续批量持久化使用的图片来源 URL 与身份资料。
private struct ImageManifestEntry: Decodable, Sendable {
    let faceID: String
    let imageURL: String
    let group: String
    let tag: String
    let extra: String?
    let updateTimeMillis: Int64

    /// Image-manifest JSON keys mapping faceId/imageUrl to the Swift property names.
    ///
    /// 将图片清单 JSON 的 faceId/imageUrl 映射到 Swift 属性名的字段名。
    private enum CodingKeys: String, CodingKey {
        case faceID = "faceId", imageURL = "imageUrl", group, tag, extra, updateTimeMillis
    }
}

/// Download outcome retaining its manifest record and optional encoded bytes for ordered importer
/// consumption.
///
/// 保留清单记录及可选编码字节的下载结果，供导入器有序消费。
private struct DownloadedImage: Sendable {
    let entry: ImageManifestEntry
    let data: Data?
}
