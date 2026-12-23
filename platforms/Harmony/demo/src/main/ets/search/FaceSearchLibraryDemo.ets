import { DemoL10n } from '../ui/DemoL10n';
import { common } from '@kit.AbilityKit';
import {
  FaceSearchDatabase,
  FaceSearchEntry,
  FaceSearchMetadata,
  HiFaceError,
  HiFaceErrorCode,
  HiFaceResult,
  HiFaceSdk
} from 'hiface';
import { DemoTheme } from '../ui/DemoTheme';
import { DemoErrorUi } from '../ui/DemoErrorUi';
import { CameraPageLifecycle } from '../camera/CameraPageLifecycle';
import {
  FaceSearchDemoImporter,
  FaceSearchImportProgress,
  FaceSearchImportSummary
} from './FaceSearchDemoImporter';
import { FaceSearchLibraryItem } from './FaceSearchLibraryItem';
import { FacePhotoStore, FacePhotoThumbnail } from '../verification/FacePhotoStore';
import { FacePhotoPicker } from '../comparison/FacePhotoPicker';

const LOAD_SIZE: number = 100;
const LOCAL_PHOTO_LIMIT: number = 100;
const PREFETCH_REMAINING: number = 10;

/**
 * Face-library management UI borrowing the root SDK and owning a separate management database connection.
 * Coordinate exact lookup, paging, deletion, and imports with page/operation tokens; foreground entry
 * opens a connection and page suspension waits for an active import tail before closing it.
 *
 * 借用根页 SDK、独立持有管理数据库连接的人脸库 UI；通过页面/操作标记协调精确查询、分页、删除和导入，前台进入时开库，挂起页面时待活动导入尾批结束后关闭。
 */
@Component
export struct FaceSearchLibraryDemo {
  @Require
  // 共享 SDK 实例不能用 @Prop 深拷贝。
  sdk: HiFaceSdk;
  @Require
  cameraLifecycle: CameraPageLifecycle;
  onExit: () => void = () => {};
  @State private entries: FaceSearchLibraryItem[] = [];
  @State private faceId: string = '';
  @State private selectedPhotos: string[] = [];
  @State private photoFolder: string = '';
  @State private stateText: string = DemoL10n.text("正在打开人脸库…");
  @State private busy: boolean = false;
  // Exact-ID results disable normal paging until the query is cleared.
  @State private lookupMode: boolean = false;
  @State private failed: boolean = false;
  // 本页显式打开的库由本页关闭；相机搜索使用 SDK 自己管理的连接。
  private database: FaceSearchDatabase | undefined = undefined;
  // A lifecycle token belongs to one foreground visit. A task token selects the current query or page.
  private lifecycleToken: number = 0;
  private taskToken: number = 0;
  // Count database rows consumed, including entries merged into an existing visible row.
  private nextOffset: number = 0;
  private canLoadMore: boolean = false;
  private lifecycleBinding: number | undefined = undefined;
  private active: boolean = false;
  private importer: FaceSearchDemoImporter | undefined = undefined;
  private importTask: Promise<void> | undefined = undefined;
  // Reopening waits for the previous import's final batch and database close.
  private importCleanup: Promise<void> = Promise.resolve();
  // Back navigation waits for the import's final committed batch before closing the page.
  private exitAfterImport: boolean = false;
  private stoppingImport: boolean = false;
  private exitDialogShowing: boolean = false;
  private importSaved: number = 0;
  private importResultMessage: string | undefined = undefined;

  aboutToAppear(): void {
    this.lifecycleBinding = this.cameraLifecycle.bind(
      (): void => this.stopPage(), (): void => this.startPage(),
      (): boolean => { this.requestExit(); return true; }, (): void => this.stopPage());
    if (this.cameraLifecycle.isActive()) this.startPage();
  }

  aboutToDisappear(): void {
    this.cameraLifecycle.unbind(this.lifecycleBinding);
    this.lifecycleBinding = undefined;
    this.stopPage();
  }

  // Each foreground visit gets a fresh lifecycle token before asynchronously reopening the database.
  private startPage(): void {
    if (this.active) return;
    this.active = true;
    const lifecycle: number = ++this.lifecycleToken;
    this.openAndLoad(lifecycle);
  }

  /**
   * Invalidate page/query tokens and request import stop before closing its management connection. When
   * import is running, defer close until extraction and its final save finish; committed data is retained.
   *
   * 先作废页面/查询标记并请求停止导入，再关闭管理连接；导入中须等提取及最后写库结束后再关闭，已提交数据保留。
   */
  private stopPage(): void {
    if (!this.active) return;
    this.active = false;
    this.selectedPhotos = [];
    ++this.lifecycleToken;
    ++this.taskToken;
    this.canLoadMore = false;
    this.busy = false;
    const importer = this.importer;
    const database = this.database;
    this.exitDialogShowing = false;
    this.importResultMessage = undefined;
    if (importer !== undefined) this.stoppingImport = true;
    importer?.requestStop();
    if (importer !== undefined && this.importTask !== undefined) {
      this.importCleanup = this.importTask.then((): void => { database?.close(); });
    } else {
      database?.close();
    }
    this.database = undefined;
  }

  build() {
    Column() {
      Row({ space: 6 }) {
        Button({ type: ButtonType.Circle }) {
          Image($r('app.media.ic_navigation_back')).width(23).height(23).fillColor('#FFFFFF')
        }
          .width(42).height(42).backgroundColor(Color.Transparent)
          .accessibilityText(DemoL10n.text("返回")).onClick(() => this.requestExit())
        Text(DemoL10n.text("人脸库"))
          .fontSize(21).fontWeight(FontWeight.Bold).fontColor(DemoTheme.textOnDark).layoutWeight(1)
        Button({ type: ButtonType.Circle }) {
          Text('⋮').fontSize(27).fontWeight(FontWeight.Bold).fontColor(DemoTheme.textOnDark)
        }
          .width(42).height(42).backgroundColor(DemoTheme.surfaceOnDark)
          .enabled(!this.busy && this.selectedPhotos.length === 0)
          .accessibilityText(DemoL10n.text("功能菜单"))
          .bindMenu([
            { value: DemoL10n.text("导入本地人脸图"), enabled: !this.busy && this.database !== undefined,
              action: (): void => { this.pickPhotos(); } },
            { value: DemoL10n.text("导入人脸特征编码"), enabled: !this.busy && this.database !== undefined,
              action: (): void => this.confirmImport(false) },
            { value: DemoL10n.text("导入网络人脸图"), enabled: !this.busy && this.database !== undefined,
              action: (): void => this.confirmImport(true) }
          ])
      }
      .padding({ left: 10, right: 14, top: 4, bottom: 4 })
      .width('100%')

      if (this.selectedPhotos.length > 0) {
        this.PhotoImportForm()
      } else {
        this.LibraryContent()
      }
    }
    .width('100%').height('100%').backgroundColor(DemoTheme.searchBackground)
  }

  @Builder
  private PhotoImportForm() {
    Column({ space: 14 }) {
      Text(DemoL10n.text("Face ID 为文件夹名_文件名，去掉最后一个扩展名。无法获取文件夹名且未填写时只用文件名。相同 ID 将覆盖原记录。"))
        .fontSize(14).fontColor(DemoTheme.textOnDark).width('100%')
      TextInput({ text: this.photoFolder, placeholder: DemoL10n.text("本批图片的文件夹名（可选）") })
        .onChange((value: string) => { this.photoFolder = value; })
      Row({ space: 12 }) {
        Button(DemoL10n.text("取消")).layoutWeight(1).onClick(() => { this.selectedPhotos = []; })
        Button(DemoL10n.text("开始导入")).layoutWeight(1).onClick(() => {
          const photos = this.selectedPhotos;
          this.selectedPhotos = [];
          if (photos.length > 0) this.startImport(false, photos, this.photoFolder);
        })
      }
      .width('100%')
    }
    .padding(16).width('100%')
  }

  @Builder
  private LibraryContent() {
    Row({ space: 4 }) {
      TextInput({ text: this.faceId, placeholder: DemoL10n.text("输入 Face ID 查找") })
        .enabled(!this.busy)
        .layoutWeight(1).height(40).fontSize(14).fontColor(DemoTheme.textOnDark)
        .placeholderColor(DemoTheme.textOnDarkSecondary)
        .backgroundColor(Color.Transparent)
        .enterKeyType(EnterKeyType.Search)
        .onSubmit(() => this.lookup())
        .onChange((value: string) => this.onFaceIdChange(value))
      Button({ type: ButtonType.Circle }) {
        Image($r('app.media.ic_search_search')).width(19).height(19)
          .fillColor(DemoTheme.textOnDarkSecondary)
      }
        .enabled(!this.busy)
        .width(38).height(38).backgroundColor(Color.Transparent)
        .accessibilityText(DemoL10n.text("查找")).onClick(() => this.lookup())
    }
    .height(44).padding({ left: 12, right: 4 })
    .margin({ left: 16, right: 16, top: 4, bottom: 4 })
    .backgroundColor(DemoTheme.searchSurface).borderRadius(9)
    .width('100%')

    Text(this.stateText)
      .fontSize(12).fontColor(this.stateColor()).maxLines(2)
      .textOverflow({ overflow: TextOverflow.Ellipsis })
      .height(34).padding({ left: 17, right: 17 }).width('100%')

    if (this.entries.length === 0) {
      this.EmptyState()
    } else {
      List({ space: 10 }) {
        ForEach(this.entries, (entry: FaceSearchLibraryItem) => {
          ListItem() { this.EntryCard(entry) }
        }, (entry: FaceSearchLibraryItem): string => entry.faceId)
      }
      .layoutWeight(1).width('100%')
      .padding({ left: 16, right: 16, bottom: 14 })
      .edgeEffect(EdgeEffect.Spring)
      .onScrollIndex((_start: number, end: number) => this.loadMoreIfNeeded(end))
    }
  }

  @Builder
  private EmptyState() {
    Column({ space: 8 }) {
      Text(this.failed ? DemoL10n.text("操作失败") :
        this.lookupMode ? DemoL10n.text("未找到该 Face ID") : DemoL10n.text("当前范围内暂无已录入人脸"))
        .fontSize(17).fontWeight(FontWeight.Bold).fontColor(DemoTheme.textOnDark)
      Text(this.failed ? DemoL10n.text("点击查找重试，或重新进入人脸库。") :
        this.lookupMode ? DemoL10n.text("请检查 Face ID，或清空输入返回全部记录。") :
          DemoL10n.text("从右上角菜单导入演示数据。"))
        .fontSize(12).lineHeight(18).fontColor(DemoTheme.textOnDarkSecondary)
        .textAlign(TextAlign.Center).width('100%')
    }
    .justifyContent(FlexAlign.Center).layoutWeight(1)
    .padding({ left: 24, right: 24 }).width('100%')
  }

  @Builder
  private EntryCard(entry: FaceSearchLibraryItem) {
    Row({ space: 12 }) {
      FacePhotoThumbnail({ faceId: entry.faceId })
      Column({ space: 5 }) {
        Text(entry.faceId)
          .fontSize(16).fontWeight(FontWeight.Bold).fontColor(DemoTheme.textOnDark)
          .maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).width('100%')
        Text(DemoL10n.text("分组：{0}", [String(entry.group.length === 0 ? DemoL10n.text("未分组") : entry.group)]) +
          (entry.tag.length === 0 ? '' : DemoL10n.text(" · 标签：{0}", [String(entry.tag)])))
          .fontSize(12).fontColor(DemoTheme.textOnDarkSecondary)
          .maxLines(1).textOverflow({ overflow: TextOverflow.Ellipsis }).width('100%')
      }
      .alignItems(HorizontalAlign.Start).layoutWeight(1)
      Button(DemoL10n.text("删除"))
        .enabled(!this.busy && this.database !== undefined).height(36).fontSize(12).fontColor(DemoTheme.searchError)
        .backgroundColor('#3A2430')
        .accessibilityText(DemoL10n.text("删除人脸 {0}", [String(entry.faceId)]))
        .onClick(() => this.confirmDelete(entry.faceId))
    }
    .padding(13).backgroundColor(DemoTheme.searchSurface)
    .borderRadius(12).width('100%')
  }

  /** 每次进入页面打开独立管理连接；连续搜索使用 SDK 自己的连接。 */
  private async openAndLoad(lifecycle: number): Promise<void> {
    this.busy = true;
    this.failed = false;
    this.stateText = DemoL10n.text("正在打开人脸库…");
    try {
      await this.importCleanup;
      if (!this.active || lifecycle !== this.lifecycleToken) return;
      const context: common.UIAbilityContext =
        this.getUIContext().getHostContext() as common.UIAbilityContext;
      const opened: HiFaceResult<FaceSearchDatabase> = await HiFaceSdk.openSearchDatabase(context);
      if (lifecycle !== this.lifecycleToken) {
        if (opened.isSuccess()) opened.requireValue().close();
        return;
      }
      if (opened.isFailure()) {
        this.failed = true;
        this.stateText = DemoL10n.text("打开失败：{0}", [String(DemoErrorUi.describe(opened.requireError()))]);
        return;
      }
      this.database = opened.requireValue();
      this.busy = false;
      this.lookup();
    } catch (error) {
      if (lifecycle === this.lifecycleToken) {
        this.failed = true;
        this.stateText = DemoL10n.text("打开失败：{0}", [String(error)]);
      }
    } finally {
      if (lifecycle === this.lifecycleToken && this.database === undefined) this.busy = false;
    }
  }

  /** 清空旧列表并读取前 100 条。 */
  private async loadFirstPage(): Promise<void> {
    if (this.database === undefined) return;
    const token: number = ++this.taskToken;
    this.lookupMode = false;
    this.failed = false;
    this.nextOffset = 0;
    this.canLoadMore = false;
    this.entries = [];
    await this.loadPage(0, token);
  }

  /** 每页重新统计总数并按原始页长推进偏移；按 ID 合并，避免跨连接更新产生重复卡片。 */
  private async loadPage(offset: number, token: number): Promise<void> {
    const database: FaceSearchDatabase | undefined = this.database;
    if (database === undefined || this.busy) return;
    this.busy = true;
    if (offset === 0) this.stateText = DemoL10n.text("正在读取人脸库…");
    try {
      const counted: HiFaceResult<number> = await database.count();
      if (!this.isTaskActive(token)) return;
      if (counted.isFailure()) {
        this.showFailure(DemoL10n.text("计数失败"), counted.requireError(), offset === 0);
        return;
      }
      const total: number = counted.requireValue();
      if (offset >= total) {
        this.canLoadMore = false;
        this.stateText = DemoL10n.text("共 {0} 条人脸记录", [String(total)]);
        return;
      }
      const listed: HiFaceResult<ReadonlyArray<FaceSearchMetadata>> =
        await database.listRecent('', '', offset, LOAD_SIZE);
      if (!this.isTaskActive(token)) return;
      if (listed.isFailure()) {
        this.showFailure(DemoL10n.text("读取失败"), listed.requireError(), offset === 0);
        return;
      }
      const loaded: FaceSearchLibraryItem[] = listed.requireValue().map(
        (entry: FaceSearchMetadata): FaceSearchLibraryItem => new FaceSearchLibraryItem(entry));
      this.nextOffset = offset + loaded.length;
      this.canLoadMore = loaded.length > 0 && this.nextOffset < total;
      this.entries = offset === 0 ? loaded : this.mergeEntries(loaded);
      this.failed = false;
      this.stateText = DemoL10n.text("共 {0} 条人脸记录", [String(total)]);
    } catch (error) {
      if (this.isTaskActive(token)) {
        this.failed = true;
        this.canLoadMore = false;
        if (offset === 0) this.entries = [];
        this.stateText = DemoL10n.text("读取失败：{0}", [String(error)]);
      }
    } finally {
      if (this.isTaskActive(token)) this.busy = false;
    }
  }

  /** 第 90、190、290…条进入可见范围时提前加载下一批。 */
  private loadMoreIfNeeded(lastVisible: number): void {
    if (this.busy || this.lookupMode || this.entries.length === 0 || !this.canLoadMore) return;
    if (lastVisible >= this.entries.length - PREFETCH_REMAINING - 1) {
      const token: number = ++this.taskToken;
      this.loadPage(this.nextOffset, token);
    }
  }

  /**
   * Run exact Face ID lookup or restore the first page for an empty query. Token checks keep late query
   * responses from replacing rows after another lookup, refresh, or page exit.
   *
   * 按 Face ID 精确查询，空查询恢复首批列表；标记检查阻止晚到查询在再次查询、刷新或离页后覆盖展示行。
   */
  private async lookup(): Promise<void> {
    const database: FaceSearchDatabase | undefined = this.database;
    const query: string = this.faceId.trim();
    if (this.busy || !this.active) return;
    if (database === undefined) { this.openAndLoad(this.lifecycleToken); return; }
    if (query.length === 0) {
      this.loadFirstPage();
      return;
    }
    const token: number = ++this.taskToken;
    this.busy = true;
    this.failed = false;
    this.canLoadMore = false;
    this.lookupMode = true;
    this.nextOffset = 0;
    this.stateText = DemoL10n.text("正在查找 {0}…", [String(query)]);
    try {
      const found: HiFaceResult<FaceSearchEntry> = await database.get(query);
      if (!this.isTaskActive(token)) return;
      if (found.isSuccess()) {
        this.entries = [new FaceSearchLibraryItem(found.requireValue())];
        this.stateText = DemoL10n.text("查找结果");
      } else if (found.requireError().code === HiFaceErrorCode.NOT_FOUND) {
        this.entries = [];
        this.stateText = DemoL10n.text("查找结果");
      } else {
        this.showFailure(DemoL10n.text("查找失败"), found.requireError(), true);
      }
    } catch (error) {
      if (this.isTaskActive(token)) {
        this.failed = true;
        this.entries = [];
        this.stateText = DemoL10n.text("查找失败：{0}", [String(error)]);
      }
    } finally {
      if (this.isTaskActive(token)) this.busy = false;
    }
  }

  private onFaceIdChange(value: string): void {
    this.faceId = value;
    if (value.trim().length === 0 && this.lookupMode && !this.busy) this.loadFirstPage();
  }

  private async pickPhotos(): Promise<void> {
    if (!this.active || this.busy || this.database === undefined) return;
    const token = ++this.taskToken;
    this.busy = true;
    try {
      const photos = await FacePhotoPicker.selectUris(LOCAL_PHOTO_LIMIT);
      if (!this.isTaskActive(token) || photos.length === 0) return;
      if (photos.length > LOCAL_PHOTO_LIMIT) {
        this.showToast(DemoL10n.text("一次最多选择 100 张图片"));
        return;
      }
      this.photoFolder = '';
      this.selectedPhotos = photos;
    } catch (_) {
      if (this.isTaskActive(token)) this.showToast(DemoL10n.text("图片读取失败，请重新选择"));
    } finally {
      if (this.isTaskActive(token)) this.busy = false;
    }
  }

  private confirmImport(images: boolean): void {
    if (this.busy || this.database === undefined) return;
    const lifecycle: number = this.lifecycleToken;
    this.getUIContext().showAlertDialog({
      title: images ? DemoL10n.text("导入网络人脸图") : DemoL10n.text("导入人脸特征编码"),
      message: images ?
        DemoL10n.text("联网导入 200 张图片，覆盖同 Face ID 记录；已保存批次保留。") :
        DemoL10n.text("离线导入 1 万条内置人脸特征编码，覆盖相同 Face ID 的记录。"),
      primaryButton: { value: DemoL10n.text("开始导入"), action: (): void => {
        if (lifecycle === this.lifecycleToken) this.startImport(images);
      } },
      secondaryButton: { value: DemoL10n.text("取消"), action: (): void => {} }
    });
  }

  /**
   * Own one import Promise for this page and coalesce repeated starts onto it. Keep saved-count/error
   * handling attached to the requesting lifecycle and release only the matching import task when it
   * settles.
   *
   * 当前页面仅持有一份导入 Promise，重复启动复用它；成功计数/错误处理归属发起生命周期，结束时仅释放匹配的导入任务。
   */
  private startImport(images: boolean, photos: string[] = [], folder: string = ''): Promise<void> {
    if (this.importTask !== undefined) return this.importTask;
    if (!this.active || this.database === undefined || this.busy) return Promise.resolve();
    const token: number = this.lifecycleToken;
    const operation = this.runImport(images, this.database, photos, folder).catch(async (error: Error): Promise<void> => {
      this.importer = undefined;
      if (!this.active || token !== this.lifecycleToken) return;
      this.busy = false;
      this.stoppingImport = false;
      this.exitAfterImport = false;
      if (this.importSaved > 0) {
        this.faceId = '';
        await this.loadFirstPage();
        if (!this.active || token !== this.lifecycleToken) return;
      }
      this.failed = true;
      this.stateText = DemoL10n.text("导入未完成，已保存 {0} 条：{1}", [String(this.importSaved), String(error.message)]);
      this.showToast(this.stateText);
    });
    this.importTask = operation;
    operation.then((): void => {
      if (this.importTask === operation) this.importTask = undefined;
    });
    return operation;
  }

  private async runImport(images: boolean, database: FaceSearchDatabase, photos: string[], folder: string): Promise<void> {
    const token: number = ++this.taskToken;
    this.busy = true;
    this.failed = false;
    this.canLoadMore = false;
    this.importSaved = 0;
    this.stoppingImport = false;
    this.exitAfterImport = false;
    this.importResultMessage = undefined;
    const total: number = photos.length || (images ? 200 : 10000);
    this.stateText = DemoL10n.text("已处理 0 / {0}，已保存 0 条", [String(total)]);
    const context: common.UIAbilityContext =
      this.getUIContext().getHostContext() as common.UIAbilityContext;
    const importer = new FaceSearchDemoImporter(context, this.sdk, database,
      (): boolean => true);
    this.importer = importer;
    const progress = (value: FaceSearchImportProgress): void => {
      if (this.importer === importer) this.importSaved = value.imported;
      if (this.isTaskActive(token)) this.stateText =
        DemoL10n.text("已处理 {0} / {1}，已保存 {2} 条", [String(value.processed), String(value.total), String(value.imported)]);
    };
    const result: HiFaceResult<FaceSearchImportSummary> = photos.length > 0 ?
      await importer.importPhotos(photos, folder, progress) : images ?
      await importer.importImages(progress) : await importer.importFeatures(progress);
    // 旧任务返回时不能清空新页面导入器。
    if (this.importer === importer) this.importer = undefined;
    if (!this.isTaskActive(token)) return;
    this.busy = false;
    this.stoppingImport = false;
    if (result.isFailure()) throw new Error(DemoErrorUi.describe(result.requireError()));
    const summary: FaceSearchImportSummary = result.requireValue();
    const message: string = DemoL10n.text("{0}：已保存 {1} 条，失败 {2} 条", [String(summary.stopped ? DemoL10n.text("已停止") : DemoL10n.text("导入完成")), String(summary.imported), String(summary.failed)]) +
      (summary.blurry > 0 ? DemoL10n.text("，模糊图片 {0} 张", [String(summary.blurry)]) : "");
    if (this.exitAfterImport) {
      this.importResultMessage = message;
      this.showImportResult();
      return;
    }
    this.showToast(message);
    if (summary.singlePhotoId) {
      this.faceId = summary.singlePhotoId;
      this.lookup();
      return;
    }
    this.lookupMode = false;
    this.faceId = '';
    this.loadFirstPage();
  }

  private showImportResult(): void {
    if (!this.active || this.exitDialogShowing || this.importResultMessage === undefined) return;
    const lifecycle: number = this.lifecycleToken;
    const message: string = this.importResultMessage;
    this.importResultMessage = undefined;
    this.getUIContext().showAlertDialog({ title: DemoL10n.text("导入结果"), message: message, autoCancel: false,
      primaryButton: { value: DemoL10n.text("返回"), action: (): void => {
        if (this.active && lifecycle === this.lifecycleToken) this.onExit();
      } } });
  }

  private dismissImportWait(): void {
    this.exitDialogShowing = false;
    this.showImportResult();
  }

  private requestExit(): void {
    if (this.selectedPhotos?.length) { this.selectedPhotos = []; return; }
    if (this.importer === undefined) { this.onExit(); return; }
    if (this.exitDialogShowing) return;
    if (this.stoppingImport) {
      this.exitDialogShowing = true;
      this.getUIContext().showAlertDialog({ title: DemoL10n.text("任务正在执行"),
        message: DemoL10n.text("正在停止并保存，请稍候…"),
        cancel: (): void => this.dismissImportWait(),
        primaryButton: { value: DemoL10n.text("知道了"), action: (): void => this.dismissImportWait() } });
      return;
    }
    const lifecycle: number = this.lifecycleToken;
    this.exitDialogShowing = true;
    this.getUIContext().showAlertDialog({ title: DemoL10n.text("任务正在执行"),
      message: DemoL10n.text("正在导入。停止后保存已完成结果并退出。"),
      cancel: (): void => { this.exitDialogShowing = false; },
      primaryButton: { value: DemoL10n.text("停止并退出"), action: (): void => {
        if (!this.active || lifecycle !== this.lifecycleToken) return;
        this.exitDialogShowing = false;
        if (this.importer === undefined) { this.onExit(); return; }
        this.exitAfterImport = true;
        this.stoppingImport = true;
        this.stateText = DemoL10n.text("正在停止并保存，请稍候…");
        this.importer.requestStop();
      } },
      secondaryButton: { value: DemoL10n.text("继续导入"), action: (): void => { this.exitDialogShowing = false; } }
    });
  }

  /** 删除是不可恢复的数据操作，先展示当前 ID 再执行。 */
  private confirmDelete(faceId: string): void {
    if (this.busy) return;
    const lifecycle: number = this.lifecycleToken;
    this.getUIContext().showAlertDialog({
      title: DemoL10n.text("删除这条人脸？"),
      message: DemoL10n.text("Face ID：{0}\n\n删除后需重新录入。", [String(faceId)]),
      primaryButton: {
        value: DemoL10n.text("删除"), fontColor: DemoTheme.contentError,
        action: (): void => { if (lifecycle === this.lifecycleToken) this.deleteEntry(faceId); }
      },
      secondaryButton: { value: DemoL10n.text("取消"), action: (): void => {} }
    });
  }

  private async deleteEntry(faceId: string): Promise<void> {
    const database: FaceSearchDatabase | undefined = this.database;
    if (database === undefined || this.busy) return;
    const token: number = ++this.taskToken;
    const lookup: boolean = this.lookupMode;
    this.busy = true;
    try {
      const deleted: HiFaceResult<boolean> = await database.delete(faceId);
      if (deleted.isSuccess()) {
        const context: common.UIAbilityContext = this.getUIContext().getHostContext() as common.UIAbilityContext;
        await FacePhotoStore.remove(context, faceId);
      }
      if (!this.isTaskActive(token)) return;
      if (deleted.isFailure()) {
        this.showFailure(DemoL10n.text("删除失败"), deleted.requireError(), false);
        return;
      }
      this.busy = false;
      if (lookup) this.lookup(); else this.loadFirstPage();
    } catch (error) {
      if (this.isTaskActive(token)) {
        this.failed = true;
        this.stateText = DemoL10n.text("删除失败：{0}", [String(error)]);
      }
    } finally {
      if (this.isTaskActive(token)) this.busy = false;
    }
  }

  private showFailure(action: string, error: HiFaceError, clear: boolean): void {
    this.failed = true;
    this.canLoadMore = false;
    if (clear) this.entries = [];
    this.stateText = `${action}：${DemoErrorUi.describe(error)}`;
  }

  private isTaskActive(token: number): boolean {
    return this.active && this.database !== undefined && token === this.taskToken;
  }

  /** recent 排序会因覆盖记录改变；按 ID 更新元数据，避免分页期间出现重复卡片。 */
  private mergeEntries(page: FaceSearchLibraryItem[]): FaceSearchLibraryItem[] {
    const merged: FaceSearchLibraryItem[] = this.entries.slice();
    const indexes: Map<string, number> = new Map();
    merged.forEach((person: FaceSearchLibraryItem, index: number): void => {
      indexes.set(person.faceId, index);
    });
    page.forEach((person: FaceSearchLibraryItem): void => {
      const found: number | undefined = indexes.get(person.faceId);
      if (found !== undefined) {
        merged[found] = person;
      } else {
        indexes.set(person.faceId, merged.length);
        merged.push(person);
      }
    });
    return merged;
  }

  private stateColor(): string {
    if (this.failed) return DemoTheme.searchError;
    return DemoTheme.textOnDarkSecondary;
  }

  private showToast(message: string): void {
    try { this.getUIContext().getPromptAction().showToast({ message: message }); } catch (_) {}
  }
}
