import Foundation
import HiFace
import SwiftUI

/// Owned per-face photo-search presentation: source bounds, optional crop, status text, and match flag
/// detached from SDK capture-buffer lifetime.
///
/// 独立持有的逐脸图片搜索展示资料：原图位置、可选裁剪、状态文字和匹配标志，不依赖 SDK 采集缓冲寿命。
private struct ImageSearchFace: Identifiable {
    let id: Int
    let bounds: FaceBounds
    let crop: CGImage?
    // Complete ID/score or error text shared by the photo and thumbnails.
    //
    // 完整的“ID,分数”或错误状态，照片与缩略图共用。
    let label: String
    let matched: Bool
}

/// Keep one gallery per screen. Only the latest selection may publish matches.
@MainActor
private final class ImageSearchModel: ObservableObject {
    @Published private(set) var preview: CGImage?
    @Published private(set) var faces: [ImageSearchFace] = []
    @Published private(set) var status = DemoL10n.text("选择一张包含人脸的图片")
    @Published private(set) var processing = false
    private let sdk = HiFaceSDK()
    private var task: Task<Void, Never>?
    // Increment on image change or screen exit; asynchronous model/database results must belong to the
    // current generation.
    //
    // 换图和离开页面时递增，异步模型/数据库结果必须属于当前这一轮。
    private var version = 0
    private var gallery: Task<FaceSearchDatabase, Error>?

    // Share one in-flight open across selections. The picker calls this only for a selected asset.
    func prepareGallery() {
        guard gallery == nil else { return }
        gallery = Task.detached(priority: .userInitiated) {
            try Task.checkCancellation()
            let database = try HiFaceSDK.openSearchDatabase()
            do {
                try Task.checkCancellation()
                try await database.warmUp()
                return database
            } catch {
                await database.close()
                throw error
            }
        }
    }

    func releaseGallery() {
        guard let pending = gallery else { return }
        gallery = nil
        pending.cancel()
        Task { if let database = try? await pending.value { await database.close() } }
    }

    /// Cancel the previous photo request, replace the source preview, and collect per-face matches/errors.
    /// Check cancellation and photo version around asynchronous boundaries so a replaced image cannot
    /// publish old identities.
    ///
    /// 取消上一张图片的请求、替换原图预览并收集逐脸匹配/错误；异步边界检查取消和图片版本，避免已替换图片发布旧身份结果。
    func load(_ image: HiFaceRGBAImage) {
        task?.cancel()
        version += 1
        let token = version
        prepareGallery()
        preview = image.makeCGImage()
        faces = []
        processing = true
        status = DemoL10n.text("正在检测、矫正并搜索…")
        task = Task { [weak self, sdk] in
            // captureFaces preserves each face's source-image bounds even if extracting its feature fails.
            //
            // captureFaces 为每张脸返回原图坐标框，某张脸提取特征失败时仍可标出它的位置。
            let extracted = await sdk.captureFaces(image, includeFeature: true)
            guard let self, !Task.isCancelled, token == version else { return }
            defer { if token == version { task = nil } }
            do {
                let captures = try extracted.get()
                if captures.isEmpty {
                    processing = false
                    status = DemoL10n.text("未检测到人脸，请更换清晰图片")
                    return
                }
                guard let gallery else { return }
                let database = try await gallery.value
                try Task.checkCancellation()
                var output: [ImageSearchFace] = []
                let count = try await database.count()
                for (index, face) in captures.enumerated() {
                    try Task.checkCancellation()
                    var label: String
                    var matched = false
                    var crop: CGImage?
                    switch face.capture {
                    case .failure(let error):
                        label = error.code == .imageFaceTooSmall
                            ? DemoL10n.text("人脸太小") : DemoErrorPresentation.message(for: error)
                    case .success(let capture):
                        crop = capture.alignedFace?.makeCGImage()
                        do {
                            // The default query returns the best match in the entire library if its score is at least 0.80.
                            //
                            // 照片查询默认搜索全库，只返回相似度达到 0.80 的最佳匹配。
                            if count > 0, let feature = capture.feature, let match = try await database.search(feature: feature).first {
                                label = match.entry.faceID + "," + String(format: "%.2f", locale: Locale(identifier: "en_US_POSIX"), match.score)
                                matched = true
                            } else { label = DemoL10n.text("未匹配") }
                        } catch let error as HiFaceError { label = DemoErrorPresentation.message(for: error) }
                    }
                    output.append(ImageSearchFace(id: index, bounds: face.bounds,
                                                  crop: crop, label: label, matched: matched))
                }
                guard !Task.isCancelled, token == version else { return }
                faces = output
                processing = false
                status = DemoL10n.text("检测到 {0} 个人脸，搜索匹配成功 {1} 个",
                                      [String(output.count), String(output.filter(\.matched).count)])
                if count == 0 { status += "\n" + DemoL10n.text("人脸库为空，请先到人脸库录入") }
            } catch {
                guard !Task.isCancelled, token == version else { return }
                releaseGallery()
                processing = false
                status = DemoErrorPresentation.message(for: error)
            }
        }
    }

    func pickerFailed(_ error: HiFaceError) {
        // A failed replacement also invalidates the previous search, while retaining its displayed photo.
        //
        // 换图失败也要使上一轮搜索失效，同时保留当前展示的照片。
        stop()
        status = DemoErrorPresentation.message(for: error)
    }
    /// Cancel the current task and advance the photo version before the screen leaves or selection fails.
    /// Completed display data may remain, but no pending result can update this version afterward.
    ///
    /// 离页或选图失败时先取消任务并推进图片版本；可保留已完成的展示数据，但旧任务不能再更新当前版本。
    func stop() {
        task?.cancel(); task = nil; version += 1
        releaseGallery()
        if processing {
            processing = false
            status = DemoL10n.text("选择一张包含人脸的图片")
        }
    }
    deinit { gallery?.cancel(); sdk.close() }
}

/// Offline image-search screen composing source overlays, selectable thumbnails, and its page-owned
/// model. Stop pending model work on exit while retaining completed display data as appropriate.
///
/// 组合原图叠加、可选缩略图和页面模型的离线图片搜索页；离页停止在途任务，按需保留已完成展示数据。
@MainActor
struct FaceImageSearchView: View {
    @StateObject private var model = ImageSearchModel()
    @State private var picking = false
    @State private var selected: Int?
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(spacing: 12) {
            Text(DemoL10n.text("最多检测 10 张脸 · 匹配阈值 0.80 · 不检测活体"))
                .font(.caption).foregroundStyle(DemoTheme.contentSecondaryText).frame(maxWidth: .infinity, alignment: .leading)
            photo
            if !model.faces.isEmpty {
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(alignment: .top, spacing: 12) {
                        ForEach(model.faces) { face in
                            Button { selected = face.id } label: {
                                VStack(spacing: 5) {
                                    if let crop = face.crop {
                                        Image(decorative: crop, scale: 1).resizable().frame(width: 72, height: 72).cornerRadius(10)
                                    } else { Image(systemName: "person.crop.square").font(.largeTitle).foregroundStyle(.secondary).frame(width: 72, height: 72) }
                                    Text(face.label).font(.system(size: 11)).lineLimit(2).frame(width: 96, height: 30)
                                }
                                .padding(8)
                                .background(Color.white, in: RoundedRectangle(cornerRadius: 14))
                                .overlay(RoundedRectangle(cornerRadius: 14).stroke(
                                    selected == face.id ? DemoTheme.contentAccent : Color.gray.opacity(0.15), lineWidth: 1))
                            }.buttonStyle(.plain)
                        }
                    }
                }.frame(height: 128)
            }
            Text(model.status).font(.system(size: 13)).foregroundStyle(DemoTheme.contentSecondaryText).multilineTextAlignment(.center)
                .accessibilityIdentifier("imageSearch.status")
            Button { picking = true } label: {
                Label(DemoL10n.text("相册添加"), systemImage: "photo.badge.plus")
                    .font(.headline).frame(maxWidth: .infinity, minHeight: 56)
                    .foregroundStyle(.white).background(DemoTheme.contentAccent, in: RoundedRectangle(cornerRadius: 16))
            }.buttonStyle(.plain)
        }
        .padding(.horizontal, 20).padding(.top, 12).padding(.bottom, 12)
        .safeAreaInset(edge: .top, spacing: 0) { navigationHeader }
        .background(Color(uiColor: .systemGroupedBackground).ignoresSafeArea())
        .tint(DemoTheme.contentAccent)
        .foregroundStyle(DemoTheme.contentText)
        .environment(\.colorScheme, .light).preferredColorScheme(.light)
        .navigationBarHidden(true)
        .sheet(isPresented: $picking) {
            FacePhotoPicker(maximumPixelSize: FacePhotoPicker.imageSearchMaximumPixelSize,
                            onDecodeStarted: model.prepareGallery) { result in
                picking = false
                switch result {
                case .success(let image): selected = nil; model.load(image)
                case .failure(let error): model.pickerFailed(error)
                case nil: break
                }
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: UIApplication.didReceiveMemoryWarningNotification)) { _ in
            if !model.processing { model.releaseGallery() }
        }
        .onDisappear(perform: model.stop)
    }

    private var navigationHeader: some View {
        HStack(spacing: 10) {
            // Reuse the camera module's back control and accessibility label.
            //
            // 与相机模块复用同一个返回控件和无障碍标签。
            DemoCameraButton(icon: "chevron.backward", label: DemoL10n.text("返回"), onDark: true) { dismiss() }
            Text(DemoL10n.text("图片人脸搜索识别")).font(.headline).lineLimit(1).minimumScaleFactor(0.8)
            Spacer(minLength: 0)
            NavigationLink(destination: LazyDestination { SearchLibraryView() }) {
                Label(DemoL10n.text("人脸库"), systemImage: "person.3")
                    .font(.system(size: 13, weight: .semibold)).padding(.horizontal, 10)
                    .frame(minHeight: 44).background(.white.opacity(0.12), in: RoundedRectangle(cornerRadius: 12))
            }.accessibilityIdentifier("imageSearch.library")
        }
        .padding(.horizontal, 16).frame(minHeight: 60).foregroundStyle(.white).tint(.white)
        .background(DemoTheme.home.ignoresSafeArea(edges: .top))
    }

    private var photo: some View {
        GeometryReader { geometry in
            ZStack(alignment: .topLeading) {
                Color.white
                if let image = model.preview {
                    Image(decorative: image, scale: 1).resizable().scaledToFit()
                        .frame(width: geometry.size.width, height: geometry.size.height)
                    let transform = FaceOverlayLayout.imageToView(CGSize(width: image.width, height: image.height),
                                                                  in: geometry.size)
                    ForEach(model.faces) { face in
                        let bounds = CGRect(x: CGFloat(face.bounds.x), y: CGFloat(face.bounds.y),
                                            width: CGFloat(face.bounds.width), height: CGFloat(face.bounds.height))
                        let rect = bounds.applying(transform)
                        Rectangle().stroke(face.matched ? Color.green : Color.orange,
                                           lineWidth: selected == face.id ? 4 : 2)
                            .frame(width: rect.width, height: rect.height)
                            .position(x: rect.midX, y: rect.midY)
                        let labelWidth = min(max(96, rect.width), geometry.size.width)
                        Text(face.label).font(.system(size: 10).monospacedDigit()).lineLimit(1)
                            .padding(.horizontal, 4).padding(.vertical, 2)
                            .foregroundStyle(.white).background(.black.opacity(0.72), in: RoundedRectangle(cornerRadius: 3))
                            .frame(maxWidth: labelWidth, alignment: .leading)
                            .offset(x: max(0, min(rect.minX, geometry.size.width - labelWidth)),
                                    y: max(0, rect.minY - 17))
                    }
                } else {
                    VStack(spacing: 12) {
                        Image(systemName: "photo.on.rectangle.angled").font(.largeTitle)
                        Text(DemoL10n.text("选择照片")).font(.subheadline)
                    }.foregroundStyle(DemoTheme.contentSecondaryText).frame(width: geometry.size.width, height: geometry.size.height)
                }
                if model.processing {
                    ProgressView().padding(14).background(.regularMaterial, in: Capsule())
                        .frame(width: geometry.size.width, height: geometry.size.height)
                }
            }.clipShape(RoundedRectangle(cornerRadius: 18))
                .overlay(RoundedRectangle(cornerRadius: 18).stroke(Color.gray.opacity(0.15), lineWidth: 1))
        }.frame(minHeight: 160, maxHeight: .infinity)
    }
}
