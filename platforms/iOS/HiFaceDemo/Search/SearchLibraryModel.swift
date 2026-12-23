import Foundation
import HiFace
import SwiftUI
import UniformTypeIdentifiers

// The picker may suggest an original name with or without a suffix. Never take the
// directory from its temporary file representation.
struct LibraryPhoto: Sendable {
    let image: HiFaceRGBAImage
    let filename: String
    let suggestedName: String?

    func faceID(folder: String) -> String? {
        let prefix = folder.trimmingCharacters(in: .whitespacesAndNewlines)
        let suggested = suggestedName?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
        let name = (suggested.isEmpty ? filename : suggested) as NSString
        let ext = name.pathExtension
        let hasExtension = suggested.isEmpty || ext.lowercased() == (filename as NSString).pathExtension.lowercased()
            || UTType(filenameExtension: ext)?.conforms(to: .image) == true
        let stem = (hasExtension ? name.deletingPathExtension : name as String)
            .trimmingCharacters(in: .whitespacesAndNewlines)
        let id = prefix.isEmpty ? stem : "\(prefix)_\(stem)"
        guard !stem.isEmpty, id.utf8.count <= 1024,
              id.rangeOfCharacter(from: CharacterSet(charactersIn: "/\\\0\r\n")) == nil else { return nil }
        return id
    }
}

/// Sendable row metadata for library UI, without retaining an SDK feature/result handle.
///
/// 人脸库 UI 使用的可发送行资料，不保留 SDK 特征或结果句柄。
struct SearchLibraryPerson: Identifiable, Sendable, Equatable {
    let id: String
    let group: String
    let tag: String

    init(_ entry: FaceSearchEntry) {
        self.init(entry.metadata)
    }

    init(_ entry: FaceSearchMetadata) {
        id = entry.faceID
        group = entry.group
        tag = entry.tag
    }
}

/// Face-library management with exact lookup, paging, deletion, and imports; screen
/// lifecycle owns connections and tasks.
///
/// 人脸库管理：精确查询、滚动加载、删除和批量导入；连接与任务由页面生命周期管理。
@MainActor
final class SearchLibraryModel: ObservableObject {
    @Published var status = DemoL10n.text("读取中…")
    @Published var query = ""
    @Published private(set) var people: [SearchLibraryPerson] = []
    // Reload thumbnails after writes even when a row keeps the same Face ID.
    @Published private(set) var photoRevision = 0
    @Published private(set) var isLookup = false
    @Published private(set) var isWorking = false
    @Published private(set) var hasError = false
    @Published private(set) var pendingDeleteFaceID: String?
    @Published private(set) var pendingImport: FaceSearchDemoImportKind?
    @Published private(set) var isImporting = false
    @Published private(set) var isStoppingImport = false
    @Published private(set) var importNotice: String?

    private static let loadSize = 100
    private static let prefetchRemaining = 10
    // Concurrent page operations share one connection-opening task for this screen.
    private var databaseTask: Task<FaceSearchDatabase, Error>?
    // A late database-open failure belongs to the connection that requested it.
    private var databaseGeneration = 0
    private var operationTask: Task<Void, Never>?
    // Only the latest lookup, page, or import may update the visible rows.
    private var operationGeneration = 0
    // Count rows consumed from the database, including IDs merged into existing rows.
    private var nextOffset = 0
    private var canLoadMore = false
    private var importControl: FaceSearchImportControl?
    // Set when the user returns while a stopped import is still saving its final batch.
    private var resumeAfterImport = false

    /// Owned library count and rows applied together so paging state cannot mix different query results.
    ///
    /// 同时应用的独立库计数和展示行，避免分页状态混用不同查询结果。
    private struct ListSnapshot: Sendable {
        let count: UInt64
        let people: [SearchLibraryPerson]
    }

    func refresh() {
        if isImporting { resumeAfterImport = true; return }
        lookup()
    }

    /// Trim the query and perform exact Face ID lookup; an empty query restores paged browsing. Operation
    /// generations prevent a slow lookup from overwriting a newer query or refreshed list.
    ///
    /// 去除查询首尾空白后按 Face ID 精确查询，空查询恢复分页浏览；操作代次防止慢查询覆盖更新的查询或刷新列表。
    func lookup() {
        let faceID = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !faceID.isEmpty else {
            loadFirstPage()
            return
        }
        let generation = beginOperation(status: DemoL10n.text("正在查询…"))
        operationTask = Task { [weak self] in
            guard let self else { return }
            do {
                let database = try await database()
                let total = try await database.count()
                let snapshot: ListSnapshot
                do {
                    snapshot = ListSnapshot(
                        count: total,
                        people: [SearchLibraryPerson(try await database.entry(faceID: faceID))]
                    )
                } catch let error as HiFaceError where error.code == .notFound {
                    snapshot = ListSnapshot(count: total, people: [])
                }
                guard isCurrent(generation) else { return }
                apply(snapshot, lookup: true)
                status = snapshot.people.isEmpty ? DemoL10n.text("未找到 Face ID：{0}", [String(describing: faceID)]) : DemoL10n.text("找到 1 条记录")
                finish(generation)
            } catch {
                finish(error, generation: generation)
            }
        }
    }

    func clearLookup() {
        query = ""
        loadFirstPage()
    }

    func importPhotos(_ photos: [FacePhotoPicker.Loader], folder: String = "") {
        guard !photos.isEmpty, !isImporting else { return }
        guard photos.count <= FacePhotoPicker.libraryLimit else {
            importNotice = DemoL10n.text("一次最多选择 100 张图片")
            return
        }
        startImport(.local, photos: photos, folder: folder)
    }

    // Load, capture and save one photo before asking the next provider for pixels.
    private func savePhotos(_ photos: [FacePhotoPicker.Loader], folder: String, database: FaceSearchDatabase,
                            control: FaceSearchImportControl,
                            progress: (FaceSearchDemoImportProgress) -> Void) async throws -> (FaceSearchDemoImportSummary, String?) {
        let sdk = HiFaceSDK()
        defer { sdk.close() }
        var saved = 0, processed = 0, blurry = 0
        var singleID: String?
        for load in photos {
            if control.isStopped { break }
            if let photo = await load(control), !control.isStopped, let id = photo.faceID(folder: folder) {
                let result = await sdk.captureImage(photo.image, config: .enrollment())
                if control.isStopped { break }
                switch result {
                case .failure(let error):
                    if error.code == .imageFaceTooBlurry { blurry += 1 }
                    else if error.code != .imageNoFace && error.code != .imageFaceTooSmall { throw error }
                case .success(let face):
                    guard let feature = face.feature else { throw HiFaceError(code: .internalError, message: "Missing face feature") }
                    try await database.saveFeature(faceID: id, feature: feature)
                    saved += 1
                    if photos.count == 1 { singleID = id }
                    await FacePhotoStore.save(image: face.alignedFace?.makeCGImage(), faceID: id)
                }
            } else if control.isStopped { break }
            processed += 1
            progress(.init(processed: processed, total: photos.count, imported: saved, failed: processed - saved))
        }
        return (.init(imported: saved, failed: processed - saved, stopped: processed < photos.count, blurry: blurry), singleID)
    }

    /// Prefetch when the final ten rows become visible, checking only that small window.
    ///
    /// 最后 10 条记录进入可见范围时预加载下一批，只检查这个小窗口。
    func loadMoreIfNeeded(current person: SearchLibraryPerson) {
        guard !isWorking, !isLookup, pendingDeleteFaceID == nil, pendingImport == nil, canLoadMore,
              people.suffix(Self.prefetchRemaining).contains(where: { $0.id == person.id }) else { return }
        let offset = nextOffset
        let generation = beginOperation(status: DemoL10n.text("正在加载更多…"))
        operationTask = Task { [weak self] in
            guard let self else { return }
            do {
                let database = try await database()
                let total = try await database.count()
                let loaded = try await database.recentEntries(offset: offset, limit: Self.loadSize)
                    .map(SearchLibraryPerson.init)
                guard isCurrent(generation) else { return }
                nextOffset = offset + loaded.count
                canLoadMore = !loaded.isEmpty && nextOffset < Int(clamping: total)
                people = Self.merge(people, with: loaded)
                status = DemoL10n.text("共 {0} 条人脸记录", [String(describing: total)])
                finish(generation)
            } catch {
                finish(error, generation: generation)
            }
        }
    }

    func requestDelete(faceID: String) {
        guard !isWorking, pendingImport == nil else { return }
        pendingDeleteFaceID = faceID
    }

    /// Delete only the user-confirmed ID, then remove its optional portrait and reload visible metadata. UI
    /// updates require the current operation generation; failures remain visible instead of pretending
    /// deletion succeeded.
    ///
    /// 仅删除用户已确认的 ID，随后清理可选头像并刷新展示资料；UI 更新须匹配当前操作代次，失败时保留错误提示。
    func confirmDelete() {
        guard let faceID = pendingDeleteFaceID else { return }
        pendingDeleteFaceID = nil
        let lookup = isLookup
        let generation = beginOperation(status: DemoL10n.text("正在删除 {0}…", [String(describing: faceID)]))
        operationTask = Task { [weak self] in
            guard let self else { return }
            do {
                let database = try await database()
                _ = try await database.delete(faceID: faceID)
                await FacePhotoStore.remove(faceID: faceID)
                let snapshot: ListSnapshot
                if lookup {
                    snapshot = ListSnapshot(count: try await database.count(), people: [])
                } else {
                    snapshot = try await Self.firstPage(database: database)
                }
                guard isCurrent(generation) else { return }
                if !lookup { query = "" }
                apply(snapshot, lookup: lookup)
                status = DemoL10n.text("已删除 {0}", [String(describing: faceID)])
                finish(generation)
            } catch {
                finish(error, generation: generation)
            }
        }
    }

    func cancelDelete() { pendingDeleteFaceID = nil }

    func requestImport(_ kind: FaceSearchDemoImportKind) {
        guard !isImporting else { return }
        guard !isWorking, pendingDeleteFaceID == nil else { return }
        pendingImport = kind
    }
    func cancelImport() { pendingImport = nil }

    /// Start the confirmed feature/image import with its own stop control and keep the database alive
    /// through the final batch. Progress and result updates belong to this operation generation; committed
    /// batches remain after a stop.
    ///
    /// 确认后为特征/图片导入创建独立停止控制，尾批结束前持续持有数据库；进度和结果须属于本次操作代次，停止后已提交批次保留。
    func confirmImport() {
        guard let kind = pendingImport, !isImporting else { return }
        pendingImport = nil
        startImport(kind)
    }

    private func startImport(_ kind: FaceSearchDemoImportKind, photos: [FacePhotoPicker.Loader] = [],
                             folder: String = "") {
        let generation = beginOperation(status: DemoL10n.text("准备{0}…", [String(describing: kind.title)]))
        let control = FaceSearchImportControl()
        importControl = control
        isImporting = true
        isStoppingImport = false
        importNotice = nil
        operationTask = Task { [weak self] in
            guard let self else { return }
            defer {
                if importControl === control {
                    importControl = nil
                    isImporting = false
                    isStoppingImport = false
                    if operationGeneration != generation {
                        let resume = resumeAfterImport
                        resumeAfterImport = false
                        stop()
                        if resume { refresh() }
                    }
                }
            }
            var openedDatabase: FaceSearchDatabase?
            var saved = 0
            let message: String
            let failed: Bool
            var singleID: String?
            do {
                let progress: @MainActor @Sendable (FaceSearchDemoImportProgress) -> Void = { [weak self] value in
                    saved = value.imported
                    guard let self, isCurrent(generation) else { return }
                    status = DemoL10n.text("{0}：已处理 {1} / {2}，已保存 {3} 条", [String(describing: isStoppingImport ? DemoL10n.text("正在停止") : kind.title), String(describing: value.processed), String(describing: value.total), String(describing: value.imported)])
                }
                let database = try await database()
                openedDatabase = database
                let summary: FaceSearchDemoImportSummary
                switch kind {
                case .local:
                    (summary, singleID) = try await savePhotos(photos, folder: folder, database: database,
                                                               control: control, progress: progress)
                case .features:
                    summary = try await FaceSearchDemoImporter.importFeatures(
                        database: database,
                        control: control,
                        progress: progress
                    )
                case .images:
                    // Extraction owns its SDK until the importer saves its final batch or throws.
                    let sdk = HiFaceSDK()
                    defer { sdk.close() }
                    summary = try await FaceSearchDemoImporter.importImages(
                        sdk: sdk,
                        database: database,
                        control: control,
                        progress: progress
                    )
                }
                message = DemoL10n.text("{0}：已保存 {1} 条，失败 {2} 条", [summary.stopped ? DemoL10n.text("已停止") : DemoL10n.text("导入完成"), String(summary.imported), String(summary.failed)])
                    + (summary.blurry > 0 ? DemoL10n.text("，模糊图片 {0} 张", [String(summary.blurry)]) : "")
                failed = false
            } catch is CancellationError {
                finish(generation)
                return
            } catch {
                message = DemoL10n.text("导入未完成，已保存 {0} 条。\n{1}", [String(saved), DemoErrorPresentation.message(for: error)])
                failed = true
            }
            importNotice = message
            guard isCurrent(generation) else { return }
            do {
                if let openedDatabase, !failed || saved > 0 {
                    let snapshot: ListSnapshot
                    if let singleID {
                        snapshot = try await ListSnapshot(count: openedDatabase.count(),
                            people: [SearchLibraryPerson(openedDatabase.entry(faceID: singleID))])
                    } else {
                        snapshot = try await Self.firstPage(database: openedDatabase)
                    }
                    guard isCurrent(generation) else { return }
                    query = singleID ?? ""
                    apply(snapshot, lookup: singleID != nil)
                }
                status = message
                hasError = failed
                finish(generation)
            } catch {
                finish(error, generation: generation)
            }
        }
    }

    /// Invalidate visible operations when leaving. During import request a graceful stop and defer
    /// connection cleanup until its tail batch finishes; otherwise cancel tasks and close even a connection
    /// that finishes opening late.
    ///
    /// 离页时作废展示操作；导入中先请求平滑停止，待尾批结束再清理连接；其余情况取消任务，并负责关闭晚到的开库连接。
    func stop() {
        operationGeneration &+= 1
        pendingDeleteFaceID = nil
        pendingImport = nil
        if isImporting {
            resumeAfterImport = false
            requestStopImport()
            return
        }
        operationTask?.cancel()
        operationTask = nil
        let opening = databaseTask
        databaseGeneration &+= 1
        databaseTask = nil
        if let opening {
            Task {
                guard let database = try? await opening.value else { return }
                await database.close()
            }
        }
        isWorking = false
        canLoadMore = false
    }

    /// Request cooperative import stop without cancelling its final save. Keep the UI in a stopping state
    /// until the importer reports completion, preserving accurate saved/failed counts.
    ///
    /// 协作式停止导入，不取消最后一次保存；导入器报告结束前保持“正在停止”状态，保留真实成功/失败计数。
    func requestStopImport() {
        guard isImporting else { return }
        isStoppingImport = true
        status = DemoL10n.text("正在停止并保存，请稍候…")
        importControl?.stop()
    }

    func dismissImportNotice() { importNotice = nil }

    private func loadFirstPage() {
        let generation = beginOperation(status: DemoL10n.text("读取中…"))
        operationTask = Task { [weak self] in
            guard let self else { return }
            do {
                let database = try await database()
                let snapshot = try await Self.firstPage(database: database)
                guard isCurrent(generation) else { return }
                apply(snapshot)
                status = DemoL10n.text("共 {0} 条人脸记录", [String(describing: snapshot.count)])
                finish(generation)
            } catch {
                finish(error, generation: generation)
            }
        }
    }

    private func beginOperation(status: String) -> Int {
        operationTask?.cancel()
        operationGeneration &+= 1
        isWorking = true
        hasError = false
        self.status = status
        return operationGeneration
    }

    /// Lookup, deletion, import, and refresh share first-page state updates to keep totals, offsets, and
    /// list mode consistent.
    ///
    /// 查询、删除、导入和刷新共用首批状态更新，避免总数、偏移和列表模式不一致。
    private func apply(_ snapshot: ListSnapshot, lookup: Bool = false) {
        photoRevision &+= 1
        people = snapshot.people
        isLookup = lookup
        nextOffset = lookup ? 0 : snapshot.people.count
        canLoadMore = !lookup && !snapshot.people.isEmpty && nextOffset < Int(clamping: snapshot.count)
    }

    private func isCurrent(_ generation: Int) -> Bool {
        !Task.isCancelled && operationGeneration == generation
    }

    private func finish(_ generation: Int) {
        guard operationGeneration == generation else { return }
        isWorking = false
        operationTask = nil
    }

    private func finish(_ error: Error, generation: Int) {
        guard isCurrent(generation) else { return }
        status = DemoErrorPresentation.message(for: error)
        hasError = true
        canLoadMore = false
        finish(generation)
    }

    private nonisolated static func firstPage(database: FaceSearchDatabase) async throws -> ListSnapshot {
        let total = try await database.count()
        let entries = total == 0 ? [] : try await database.recentEntries(offset: 0, limit: loadSize)
        return ListSnapshot(count: total, people: entries.map(SearchLibraryPerson.init))
    }

    /// Updates change recent ordering; merge pages by ID to refresh visible metadata and avoid duplicate
    /// rows.
    ///
    /// 数据更新会改变 recent 排序；按 ID 合并分页结果，刷新已展示的元数据并避免重复行。
    private nonisolated static func merge(
        _ current: [SearchLibraryPerson],
        with page: [SearchLibraryPerson]
    ) -> [SearchLibraryPerson] {
        var merged = current
        var indexes: [String: Int] = [:]
        for (index, person) in current.enumerated() { indexes[person.id] = index }
        for person in page {
            if let index = indexes[person.id] {
                merged[index] = person
            } else {
                indexes[person.id] = merged.count
                merged.append(person)
            }
        }
        return merged
    }

    /// Share one background connection-opening task for this screen. A failed old open may clear only its
    /// own database generation, so it cannot discard a replacement connection created after
    /// navigation/retry.
    ///
    /// 当前页面共用一个后台开库任务；旧开库失败只能清理自身数据库代次，不能清除导航或重试后新建的替代连接。
    private func database() async throws -> FaceSearchDatabase {
        let opening = databaseTask ?? Task.detached { try HiFaceSDK.openSearchDatabase() }
        databaseTask = opening
        let generation = databaseGeneration
        do {
            let database = try await opening.value
            try Task.checkCancellation()
            return database
        } catch {
            // Allow retries after open failure; a finishing old task must not clear a connection created by the
            // new screen.
            //
            // 打开失败允许重试；旧页面任务结束时不能清空新页面已建立的连接。
            if generation == databaseGeneration, !(error is CancellationError) {
                databaseGeneration &+= 1
                databaseTask = nil
            }
            throw error
        }
    }
}
