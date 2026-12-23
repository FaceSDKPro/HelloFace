import Foundation

struct HiFaceRGBAImage: Sendable {
    func makeCGImage() -> Int { 1 }
}
struct TestPhotoCapture: Sendable {
    let feature: String?
    let alignedFace: HiFaceRGBAImage?
}
enum FacePhotoStore {
    static func remove(faceID: String) async {}
    static func save(image: Int?, faceID: String) async {}
}

// Use matching SDK stubs with the real Demo Model to control database-open and import completion
// ordering.
//
// 使用等形 SDK 桩运行真实 Demo Model，主动控制开库和导入的完成顺序。
struct FaceSearchMetadata: Sendable {
    let faceID: String
    var group = ""
    var tag = ""
}
struct FaceSearchEntry: Sendable {
    let faceID: String
    var group = ""
    var tag = ""
    var metadata: FaceSearchMetadata {
        FaceSearchMetadata(faceID: faceID, group: group, tag: tag)
    }
}
struct HiFaceError: Error {
    enum Code { case notFound, internalError, databaseError, imageNoFace, imageFaceTooBlurry, imageFaceTooSmall }
    let code: Code
    let message: String
}
actor FaceSearchDatabase {
    private(set) var closes = 0
    private var entries: [FaceSearchEntry]
    private(set) var offsets: [Int] = []
    init(entries: [FaceSearchEntry] = []) { self.entries = entries }
    func append(_ entry: FaceSearchEntry) { entries.append(entry) }
    func count() throws -> UInt64 { UInt64(entries.count) }
    func recentEntries(offset: Int, limit: Int) throws -> [FaceSearchMetadata] {
        offsets.append(offset)
        return entries.dropFirst(offset).prefix(limit).map(\.metadata)
    }
    func entry(faceID: String) throws -> FaceSearchEntry {
        if let entry = entries.first(where: { $0.faceID == faceID }) { return entry }
        throw HiFaceError(code: .notFound, message: "missing")
    }
    func saveFeature(faceID: String, feature: String) throws {
        precondition(feature == "test-feature")
        entries.removeAll { $0.faceID == faceID }
        entries.append(FaceSearchEntry(faceID: faceID))
    }
    func delete(faceID: String) throws -> Bool { true }
    func close() { closes += 1 }
}

final class DatabaseOpener: @unchecked Sendable {
    private let lock = NSLock()
    private var factories: [@Sendable () throws -> FaceSearchDatabase] = []
    private var opened = 0
    private var completed = 0

    func configure(_ factories: [@Sendable () throws -> FaceSearchDatabase]) {
        lock.withLock { self.factories = factories; opened = 0; completed = 0 }
    }
    var opens: Int { lock.withLock { opened } }
    var completions: Int { lock.withLock { completed } }
    func open() throws -> FaceSearchDatabase {
        let factory = lock.withLock {
            opened += 1
            return factories.removeFirst()
        }
        defer { lock.withLock { completed += 1 } }
        return try factory()
    }
}

struct FaceCaptureConfig { static func enrollment() -> Self { Self() } }
final class HiFaceSDK: @unchecked Sendable {
    @MainActor static var instances: [HiFaceSDK] = []
    static let opener = DatabaseOpener()
    private let lock = NSLock()
    private var closed = false
    @MainActor init() { Self.instances.append(self) }
    var isClosed: Bool { lock.withLock { closed } }
    static func openSearchDatabase() throws -> FaceSearchDatabase { try opener.open() }
    func captureImage(_ image: HiFaceRGBAImage, config: FaceCaptureConfig) async -> Result<TestPhotoCapture, HiFaceError> {
        .success(TestPhotoCapture(feature: "test-feature", alignedFace: image))
    }
    func close() { lock.withLock { closed = true } }
}
enum DemoErrorPresentation { static func message(for error: Error) -> String { (error as? HiFaceError)?.message ?? error.localizedDescription } }
enum FacePhotoPicker {
    static let libraryLimit = 100
    typealias Loader = @MainActor (FaceSearchImportControl) async -> LibraryPhoto?
}
enum FaceSearchDemoImportKind { case features, images, local; var title: String { "import" } }
struct FaceSearchDemoImportSummary { let imported: Int; let failed: Int; var stopped = false; var blurry = 0 }
struct FaceSearchDemoImportProgress { let processed: Int; let total: Int; let imported: Int; let failed: Int }
@MainActor enum FaceSearchDemoImporter {
    static var pending: [CheckedContinuation<FaceSearchDemoImportSummary, Error>] = []
    static var report: (@MainActor @Sendable (FaceSearchDemoImportProgress) -> Void)?
    static var finished = 0
    static var controls: [FaceSearchImportControl] = []
    static func importFeatures(database: FaceSearchDatabase,
        control: FaceSearchImportControl,
        progress: @escaping @MainActor @Sendable (FaceSearchDemoImportProgress) -> Void) async throws -> FaceSearchDemoImportSummary {
        FaceSearchDemoImportSummary(imported: 0, failed: 0)
    }
    static func importImages(sdk: HiFaceSDK, database: FaceSearchDatabase,
        control: FaceSearchImportControl,
        progress: @escaping @MainActor @Sendable (FaceSearchDemoImportProgress) -> Void) async throws -> FaceSearchDemoImportSummary {
        controls.append(control)
        report = progress
        defer { report = nil; finished += 1 }
        return try await withCheckedThrowingContinuation { pending.append($0) }
    }
}

@main struct SearchLibraryModelTests {
    @MainActor static func waitUntil(_ condition: () -> Bool) async throws {
        for _ in 0..<1000 {
            if condition() { return }
            try await Task.sleep(nanoseconds: 1_000_000)
        }
        fatalError("Timed out waiting for asynchronous model work")
    }

    @MainActor static func flush() async {
        for _ in 0..<100 { await Task.yield() }
    }

    @MainActor static func main() async throws {
        // Load the command-line language override before Foundation first reads the system locale.
        precondition(UserDefaults.standard.stringArray(forKey: "AppleLanguages")?.first == "en")
        try await retriesFailedOpen()
        try await staleOpeningCannotClearNewConnection()
        try await stopWaitsForImportBeforeClosingAndReopening()
        try await requestedStopPublishesSavedCount()
        try await imageImportFailureClosesSDKAndAllowsFeatureImport()
        try await partialImportFailure(shutdownDuringImport: false)
        try await partialImportFailure(shutdownDuringImport: true)
        try await paginationUsesTailIdentitiesAndReusesConnection()
        try await stopClearsConfirmations()
        try await singlePhotoImportShowsNewEntry()
        try await multiPhotoImport()
        print("SearchLibraryModelTests passed (11 lifecycle/pagination/import regressions)")
    }

    @MainActor static func multiPhotoImport() async throws {
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([{ database }])
        let model = SearchLibraryModel()
        var loaded = 0
        let load: FacePhotoPicker.Loader = { _ in
            loaded += 1
            return loaded == 2 ? nil : LibraryPhoto(image: HiFaceRGBAImage(), filename: "员工.\(loaded).JPEG", suggestedName: nil)
        }
        model.importPhotos([])
        precondition(!model.isWorking && model.importNotice == nil)
        model.importPhotos(Array(repeating: load, count: 101))
        precondition(!model.isWorking && model.importNotice != nil && loaded == 0)
        model.importPhotos(Array(repeating: load, count: 100))
        try await waitUntil { !model.isImporting }
        precondition(loaded == 100 && model.query.isEmpty && Set(model.people.map(\.id)).count == 99)
        precondition(model.importNotice?.contains("99") == true)
        model.importPhotos([load, { control in control.stop(); return nil }, load])
        try await waitUntil { !model.isImporting }
        precondition(loaded == 101 && model.people.count == 100)
        model.stop()
    }

    @MainActor static func singlePhotoImportShowsNewEntry() async throws {
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([{ database }])
        resetImporter()
        let model = SearchLibraryModel()
        let photo = LibraryPhoto(image: HiFaceRGBAImage(), filename: "temporary.jpeg", suggestedName: "张三.正面")
        precondition(photo.faceID(folder: "") == "张三.正面")
        precondition(photo.faceID(folder: String(repeating: "名", count: 342)) == nil)
        model.importPhotos([{ _ in photo }], folder: "研发部")
        try await waitUntil { !model.isWorking }
        let count = try await database.count()
        precondition(count == 1 && model.query == "研发部_张三.正面")
        precondition(!model.hasError && model.people.map(\.id) == [model.query])
        precondition(HiFaceSDK.instances.count == 1 && HiFaceSDK.instances[0].isClosed)
        let same = LibraryPhoto(image: HiFaceRGBAImage(), filename: "temporary.jpeg", suggestedName: "张三.正面.PNG")
        model.importPhotos([{ _ in same }], folder: "研发部")
        try await waitUntil { !model.isWorking }
        let afterUpdate = try await database.count()
        precondition(afterUpdate == 1 && model.query == "研发部_张三.正面")
        model.stop()
    }

    @MainActor static func paginationUsesTailIdentitiesAndReusesConnection() async throws {
        let database = FaceSearchDatabase(entries: (0..<101).map { FaceSearchEntry(faceID: "ID-\($0)") })
        HiFaceSDK.opener.configure([{ database }])
        let model = SearchLibraryModel()
        model.refresh()
        try await waitUntil { !model.isWorking }
        precondition(model.people.count == 100)
        model.loadMoreIfNeeded(current: model.people[89])
        precondition(!model.isWorking)
        let initialOffsets = await database.offsets
        precondition(initialOffsets == [0])
        // A row's old display value may contain old metadata; prefetch membership follows Face ID, not
        // equality of the whole row.
        //
        // 行的旧展示值可以有旧元数据；是否在预加载区由 Face ID 决定，而非整行值相等。
        var staleEntry = FaceSearchEntry(faceID: model.people[90].id)
        staleEntry.tag = "previous metadata"
        model.loadMoreIfNeeded(current: SearchLibraryPerson(staleEntry))
        try await waitUntil { !model.isWorking }
        precondition(model.people.count == 101 && model.people.last?.id == "ID-100")
        precondition(model.status == "101 face records")
        let loadedOffsets = await database.offsets
        precondition(loadedOffsets == [0, 100])
        precondition(HiFaceSDK.opener.opens == 1)
        model.loadMoreIfNeeded(current: model.people[100])
        precondition(!model.isWorking)
        model.stop()
        await flush()
        let closes = await database.closes
        precondition(closes == 1)
    }

    @MainActor static func retriesFailedOpen() async throws {
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([
            { throw HiFaceError(code: .databaseError, message: "temporary error") },
            { database }
        ])
        let model = SearchLibraryModel()
        model.refresh()
        try await waitUntil { !model.isWorking }
        assert(model.hasError)
        model.refresh()
        try await waitUntil { !model.isWorking }
        assert(!model.hasError && HiFaceSDK.opener.opens == 2)
        model.stop()
    }

    @MainActor static func staleOpeningCannotClearNewConnection() async throws {
        let gate = DispatchSemaphore(value: 0)
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([
            {
                gate.wait()
                throw HiFaceError(code: .databaseError, message: "old page failed")
            },
            { database },
            { fatalError("Old opening cleared the new cached connection") }
        ])
        let model = SearchLibraryModel()
        model.refresh()
        try await waitUntil { HiFaceSDK.opener.opens == 1 }
        model.stop()
        model.refresh()
        try await waitUntil { !model.isWorking }
        gate.signal()
        try await waitUntil { HiFaceSDK.opener.completions == 2 }
        await flush()
        model.query = "missing"
        model.lookup()
        try await waitUntil { !model.isWorking }
        assert(model.isLookup && !model.hasError && HiFaceSDK.opener.opens == 2)
        model.stop()
    }

    @MainActor static func resetImporter() {
        HiFaceSDK.instances = []
        FaceSearchDemoImporter.pending = []
        FaceSearchDemoImporter.controls = []
        FaceSearchDemoImporter.finished = 0
    }

    @MainActor static func stopWaitsForImportBeforeClosingAndReopening() async throws {
        let oldDatabase = FaceSearchDatabase()
        HiFaceSDK.opener.configure([{ oldDatabase }, { FaceSearchDatabase() }])
        resetImporter()
        let model = SearchLibraryModel()
        model.requestImport(.images)
        model.confirmImport()
        try await waitUntil { FaceSearchDemoImporter.pending.count == 1 }
        model.stop()
        assert(FaceSearchDemoImporter.controls[0].isStopped)
        assert(!HiFaceSDK.instances[0].isClosed, "In-flight extraction still needs its SDK")
        let beforeClose = await oldDatabase.closes
        assert(beforeClose == 0, "Tail batch still needs its database")
        model.refresh()
        model.requestImport(.images)
        model.confirmImport()
        await flush()
        assert(HiFaceSDK.opener.opens == 1 && FaceSearchDemoImporter.pending.count == 1)
        FaceSearchDemoImporter.pending[0].resume(returning: .init(imported: 37, failed: 2, stopped: true))
        try await waitUntil { HiFaceSDK.opener.opens == 2 && !model.isWorking }
        assert(HiFaceSDK.instances[0].isClosed)
        let afterClose = await oldDatabase.closes
        assert(afterClose == 1)
        assert(model.importNotice?.contains("saved 37") == true)
        model.stop()
        await flush()
    }

    @MainActor static func requestedStopPublishesSavedCount() async throws {
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([{ database }])
        resetImporter()
        let model = SearchLibraryModel()
        model.requestImport(.images)
        model.confirmImport()
        try await waitUntil { FaceSearchDemoImporter.pending.count == 1 }
        model.requestStopImport()
        assert(model.isImporting && model.isStoppingImport)
        assert(FaceSearchDemoImporter.controls[0].isStopped)
        assert(!HiFaceSDK.instances[0].isClosed)
        FaceSearchDemoImporter.pending[0].resume(returning: .init(imported: 99, failed: 1, stopped: true))
        try await waitUntil { !model.isImporting }
        assert(model.status.contains("Stopped: saved 99, failed 1"))
        assert(model.importNotice == model.status)
        assert(HiFaceSDK.instances[0].isClosed)
        let closes = await database.closes
        assert(closes == 0, "A stopped import keeps the library available")
        model.dismissImportNotice()
        assert(model.importNotice == nil)
        model.stop()
        await flush()
    }

    @MainActor static func stopClearsConfirmations() async throws {
        let model = SearchLibraryModel()
        model.requestDelete(faceID: "face.png")
        model.stop()
        assert(model.pendingDeleteFaceID == nil)
        model.requestImport(.features)
        model.stop()
        assert(model.pendingImport == nil)
    }

    @MainActor static func imageImportFailureClosesSDKAndAllowsFeatureImport() async throws {
        HiFaceSDK.opener.configure([{ FaceSearchDatabase() }])
        resetImporter()
        let model = SearchLibraryModel()
        defer { model.stop() }

        model.requestImport(.images)
        model.confirmImport()
        try await waitUntil { FaceSearchDemoImporter.pending.count == 1 }
        FaceSearchDemoImporter.pending[0].resume(throwing: CocoaError(.fileReadCorruptFile))
        try await waitUntil { !model.isImporting }
        assert(model.hasError && !model.isWorking)
        assert(HiFaceSDK.instances.count == 1 && HiFaceSDK.instances[0].isClosed)

        model.requestImport(.features)
        model.confirmImport()
        try await waitUntil { !model.isImporting }
        assert(!model.hasError && !model.isWorking)
        assert(HiFaceSDK.instances.count == 1, "Feature import needs only the database")
    }

    @MainActor static func partialImportFailure(shutdownDuringImport: Bool) async throws {
        let database = FaceSearchDatabase()
        HiFaceSDK.opener.configure([{ database }, { database }])
        resetImporter()
        let model = SearchLibraryModel()
        defer { model.stop() }
        model.requestImport(.images)
        model.confirmImport()
        try await waitUntil { FaceSearchDemoImporter.pending.count == 1 }
        if shutdownDuringImport {
            model.stop()
            model.refresh()
        }
        await database.append(FaceSearchEntry(faceID: "committed"))
        FaceSearchDemoImporter.report?(.init(processed: 1, total: 2, imported: 1, failed: 0))
        let error = HiFaceError(code: .databaseError, message: "Second batch failed")
        FaceSearchDemoImporter.pending[0].resume(throwing: error)
        try await waitUntil { !model.isWorking && !model.isImporting }
        let notice = DemoL10n.text("导入未完成，已保存 {0} 条。\n{1}", ["1", error.message])
        assert(model.importNotice == notice)
        assert(model.people.map(\.id) == ["committed"])
        if !shutdownDuringImport { assert(model.hasError) }
    }
}
