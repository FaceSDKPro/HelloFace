import { common } from '@kit.AbilityKit';
import { image } from '@kit.ImageKit';
import { FaceImageCapture, FaceSearchConfig, FaceSearchDatabase, FaceSearchMatch,
  HiFaceErrorCode, HiFaceResult, HiFaceSdk, RgbaImage } from 'hiface';
import { FacePhotoPicker } from '../comparison/FacePhotoPicker';
import { DemoL10n } from '../ui/DemoL10n';
import { DemoPageHeader } from '../ui/DemoPageHeader';
import { DemoTheme } from '../ui/DemoTheme';
import { DemoErrorUi } from '../ui/DemoErrorUi';
import { PixelMapResource } from '../ui/PixelMapResource';

/**
 * Owned per-face result for photo overlays/thumbnails: bounds, labels, match flag, and an explicitly
 * releasable PixelMap crop.
 *
 * 照片叠加/缩略图使用的独立逐脸结果，含位置、标签、匹配标志及须显式释放的 PixelMap 裁剪。
 */
class ImageSearchFace {
  readonly index: number;
  // Drawing needs only the bounds. The SDK feature and aligned RGBA can be released after search.
  readonly x: number;
  readonly y: number;
  readonly width: number;
  readonly height: number;
  readonly label: string;
  readonly matched: boolean;
  readonly crop: image.PixelMap | undefined;
  constructor(index: number, face: FaceImageCapture, label: string, matched: boolean,
    crop: image.PixelMap | undefined) {
    this.index = index; this.label = label;
    this.x = face.x; this.y = face.y; this.width = face.width; this.height = face.height;
    this.matched = matched; this.crop = crop;
  }
}

/**
 * Offline multi-face image-search page using the shared SDK. Own the source preview, per-face PixelMaps,
 * and display labels while SDK APIs perform capture and feature search; requests have a photo generation
 * separate from camera flows.
 *
 * 使用共享 SDK 的离线多脸图片搜索页；本页持有原图预览、逐脸 PixelMap 和展示标签，SDK API 执行采集与特征搜索，图片请求代次独立于相机流程。
 */
@Component
export struct FaceImageSearchDemo {
  @Require sdk: HiFaceSdk;
  onExit: () => void = () => {};
  onOpenLibrary: () => void = () => {};
  @State private preview: image.PixelMap | undefined = undefined;
  @State private faces: ImageSearchFace[] = [];
  @State private status: string = '';
  @State private processing: boolean = false;
  @State private pickerOpen: boolean = false;
  private visible: boolean = false;
  private gallery: Promise<HiFaceResult<FaceSearchDatabase>> | undefined = undefined;
  // Shared by the picker and inference. Leaving the page or replacing a photo invalidates older work.
  private generation: number = 0;
  private imageWidth: number = 0;
  private imageHeight: number = 0;
  @State private selected: number = -1;
  private canvasWidth: number = 0;
  private canvasHeight: number = 0;
  private context: CanvasRenderingContext2D = new CanvasRenderingContext2D(new RenderingContextSettings(true));

  aboutToAppear(): void {
    this.visible = true;
    this.status = DemoL10n.text("选择一张包含人脸的图片");
  }
  aboutToDisappear(): void {
    this.visible = false; this.generation += 1;
    this.pickerOpen = false;
    this.processing = false;
    this.releaseGallery();
    this.releaseImages();
  }

  build() {
    Column({ space: 12 }) {
      DemoPageHeader({ title: DemoL10n.text("图片人脸搜索识别"), titleSize: 17,
        onBack: (): void => this.onExit(), actionTitle: DemoL10n.text("人脸库"),
        onAction: (): void => this.onOpenLibrary() })
      Text(DemoL10n.text("最多检测 10 张脸 · 匹配阈值 0.80 · 不检测活体"))
        .fontSize(12).fontColor(DemoTheme.contentSecondary).width('calc(100% - 40vp)')
      Stack() {
        if (this.preview !== undefined) {
          Image(this.preview).width('100%').height('100%').objectFit(ImageFit.Contain)
        } else {
          Column({ space: 12 }) {
            Image($r('app.media.ic_compare_photo')).width(40).height(40)
            Text(DemoL10n.text("选择照片")).fontSize(14).fontColor(DemoTheme.contentSecondary)
          }
        }
        Canvas(this.context).width('100%').height('100%')
          .onReady(() => this.draw())
          .onAreaChange((_old: Area, area: Area) => {
            this.canvasWidth = Number(area.width); this.canvasHeight = Number(area.height); this.draw();
          })
        if (this.processing) {
          LoadingProgress().width(40).height(40).color(DemoTheme.contentAccent)
        }
      }.layoutWeight(1).width('calc(100% - 40vp)').backgroundColor('#FFFFFF').borderRadius(18).border({ width: 1, color: '#E1E7E4' }).clip(true)
      if (this.faces.length > 0) {
        Scroll() {
          Row({ space: 12 }) {
            ForEach(this.faces, (result: ImageSearchFace) => {
              Column({ space: 6 }) {
                if (result.crop !== undefined) {
                  Image(result.crop).width(72).height(72).objectFit(ImageFit.Contain).borderRadius(10)
                } else {
                  Text('—').fontSize(28).fontColor(DemoTheme.contentSecondary).width(72).height(72).textAlign(TextAlign.Center)
                }
                Text(result.label).fontSize(11).maxLines(2).height(32).textAlign(TextAlign.Center)
                  .fontColor(DemoTheme.contentText).width(96)
              }.padding(8).borderRadius(14).backgroundColor('#FFFFFF')
                .border({ width: 1, color: this.selected === result.index ? DemoTheme.contentAccent : '#E1E7E4' })
                .onClick(() => { this.selected = result.index; this.draw(); })
            }, (result: ImageSearchFace): string => `${result.index}`)
          }
        }.scrollable(ScrollDirection.Horizontal).scrollBar(BarState.Off).height(128)
          .width('calc(100% - 40vp)')
      }
      Text(this.status).fontSize(13).textAlign(TextAlign.Center).fontColor(DemoTheme.contentText)
        .padding({ left: 20, right: 20 })
      Button(DemoL10n.text("相册添加")).width('calc(100% - 40vp)').height(56).borderRadius(16)
        .backgroundColor(DemoTheme.contentAccent).fontColor(DemoTheme.textOnDark)
        .enabled(!this.pickerOpen).margin({ bottom: 16 }).onClick(() => this.pick())
    }.width('100%').height('100%').backgroundColor(DemoTheme.contentBackground)
  }

  private async pick(): Promise<void> {
    if (!this.visible || this.pickerOpen) return;
    this.pickerOpen = true;
    const token: number = this.generation;
    let input: RgbaImage | undefined = undefined;
    try {
      input = await FacePhotoPicker.select(FacePhotoPicker.IMAGE_SEARCH_MAX_SIDE, () => {
        if (this.current(token)) this.prepareGallery();
      });
    } catch (_) {
      if (this.current(token)) {
        this.status = DemoL10n.text("图片读取失败，请重新选择");
        this.processing = false;
        this.pickerOpen = false;
        this.generation++;
      }
      return;
    }
    if (!this.current(token)) return;
    this.pickerOpen = false;
    if (input !== undefined) await this.load(input);
  }

  // Share the in-flight open across selections. A late open still belongs to the original visit.
  private prepareGallery(): Promise<HiFaceResult<FaceSearchDatabase>> {
    if (this.gallery === undefined) this.gallery = this.openGallery();
    return this.gallery;
  }

  private async openGallery(): Promise<HiFaceResult<FaceSearchDatabase>> {
    let db: FaceSearchDatabase | undefined = undefined;
    try {
      const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const opened = await HiFaceSdk.openSearchDatabase(context);
      if (opened.isFailure()) return opened;
      db = opened.requireValue();
      const warmed = await db.warmUp();
      if (!warmed.isFailure()) return opened;
      db.close();
      return HiFaceResult.fromError<FaceSearchDatabase>(warmed.requireError());
    } catch (_) {
      db?.close();
      return HiFaceResult.failure<FaceSearchDatabase>(HiFaceErrorCode.PROCESSING_FAILED, 'Unable to prepare image search');
    }
  }

  private releaseGallery(): void {
    const pending = this.gallery;
    this.gallery = undefined;
    pending?.then((result: HiFaceResult<FaceSearchDatabase>) => {
      if (!result.isFailure()) result.requireValue().close();
    });
  }

  // Keep each photo's identity and thumbnails scoped to its selection.
  private async load(input: RgbaImage): Promise<void> {
    const token: number = ++this.generation;
    const preview: image.PixelMap | undefined = await PixelMapResource.createRgba(input.data, input.width, input.height);
    if (!this.current(token)) { await PixelMapResource.release(preview); return; }
    if (preview === undefined) {
      this.status = DemoL10n.text("图片读取失败，请重新选择");
      this.processing = false;
      return;
    }
    this.releaseImages();
    this.preview = preview; this.imageWidth = input.width; this.imageHeight = input.height;
    this.selected = -1; this.draw();
    this.processing = true;
    this.status = DemoL10n.text("正在检测、矫正并搜索…");
    const results: ImageSearchFace[] = [];
    // Until published to ArkUI, the task owns all thumbnails and releases them on early exit.
    let committed: boolean = false;
    try {
      const extracted: HiFaceResult<FaceImageCapture[]> = await this.sdk.capture().facesFromRgba(input, true);
      if (!this.current(token)) return;
      if (extracted.isFailure()) { this.status = DemoErrorUi.describe(extracted.requireError()); return; }
      const faces: FaceImageCapture[] = extracted.requireValue();
      if (faces.length === 0) { this.status = DemoL10n.text("未检测到人脸，请更换清晰图片"); return; }
      const opened = await this.prepareGallery();
      if (!this.current(token)) return;
      if (opened.isFailure()) {
        this.releaseGallery();
        this.status = DemoErrorUi.describe(opened.requireError());
        return;
      }
      const database = opened.requireValue();
      const counted = await database.count();
      if (!this.current(token)) return;
      if (counted.isFailure()) {
        this.releaseGallery();
        this.status = DemoErrorUi.describe(counted.requireError());
        return;
      }
      const emptyLibrary: boolean = counted.requireValue() === 0;
      for (let i: number = 0; i < faces.length; i++) {
        if (!this.current(token)) return;
        const face: FaceImageCapture = faces[i];
        let crop: image.PixelMap | undefined = undefined;
        let matched: boolean = false;
        let label: string = DemoL10n.text("未匹配");
        if (face.capture.isFailure()) {
          const error = face.capture.requireError();
          label = error.code === HiFaceErrorCode.IMAGE_FACE_TOO_SMALL ?
            DemoL10n.text("人脸太小") : DemoErrorUi.describe(error);
        }
        else {
          const capture = face.capture.requireValue();
          if (capture.feature === undefined) throw new Error('Missing feature');
          if (!emptyLibrary) {
            // The default query returns the best match in the entire library if its score is at least 0.80.
            const found: HiFaceResult<ReadonlyArray<FaceSearchMatch>> = await database.search(
              capture.feature, FaceSearchConfig.defaultConfig());
            if (!this.current(token)) return;
            if (found.isFailure()) label = DemoErrorUi.describe(found.requireError());
            else if (found.requireValue().length > 0) {
              const match: FaceSearchMatch = found.requireValue()[0];
              matched = true; label = `${match.entry.faceId},${match.score.toFixed(2)}`;
            }
          }
          // 查询完成后才创建缩略图，随后立即交给 results，避免异常时留下无人持有的 PixelMap。
          if (capture.alignedRgba !== undefined) crop = await PixelMapResource.createRgba(
            capture.alignedRgba, capture.alignedSide, capture.alignedSide);
        }
        results.push(new ImageSearchFace(i, face, label, matched, crop));
      }
      if (!this.current(token)) return;
      this.faces = results; committed = true;
      this.status = DemoL10n.text("检测到 {0} 个人脸，搜索匹配成功 {1} 个",
        [`${results.length}`, `${results.filter((face: ImageSearchFace): boolean => face.matched).length}`]);
      if (emptyLibrary) this.status += '\n' + DemoL10n.text("人脸库为空，请先到人脸库录入");
      this.draw();
    } catch (_) {
      if (this.current(token)) {
        this.releaseGallery();
        this.status = DemoL10n.text("人脸处理未能完成，请重试");
      }
    } finally {
      if (!committed) results.forEach((result: ImageSearchFace) => { PixelMapResource.release(result.crop); });
      if (this.current(token)) this.processing = false;
    }
  }

  private current(token: number): boolean { return this.visible && token === this.generation; }
  private releaseImages(): void {
    PixelMapResource.release(this.preview); this.preview = undefined;
    this.faces.forEach((face: ImageSearchFace) => { PixelMapResource.release(face.crop); }); this.faces = [];
  }
  private draw(): void {
    const c = this.context;
    c.clearRect(0, 0, this.canvasWidth, this.canvasHeight);
    if (this.imageWidth === 0 || this.imageHeight === 0) return;
    const scale: number = Math.min(this.canvasWidth / this.imageWidth, this.canvasHeight / this.imageHeight);
    const dx: number = (this.canvasWidth - this.imageWidth * scale) / 2;
    const dy: number = (this.canvasHeight - this.imageHeight * scale) / 2;
    // 与原图 ImageFit.Contain 共用同一缩放/留白偏移；标签固定 10vp。
    c.font = '10vp sans-serif';
    this.faces.forEach((result: ImageSearchFace) => {
      const x: number = dx + result.x * scale; const y: number = dy + result.y * scale;
      c.strokeStyle = result.matched ? '#20B946' : '#CF7E14';
      c.lineWidth = this.selected === result.index ? 4 : 2;
      c.strokeRect(x, y, result.width * scale, result.height * scale);
      let label: string = result.label;
      const maxLabelWidth: number = Math.min(this.canvasWidth - 12, Math.max(result.width * scale, 96));
      while (c.measureText(label).width > maxLabelWidth && label.length > 2)
        label = label.substring(0, label.length - 2) + '…';
      const w: number = c.measureText(label).width + 8;
      const lx: number = Math.max(0, Math.min(x, this.canvasWidth - w));
      const ly: number = Math.max(16, y);
      c.fillStyle = '#CC111111'; c.fillRect(lx, ly - 16, w, 16);
      c.fillStyle = '#FFFFFF'; c.fillText(label, lx + 4, ly - 4);
    });
  }
}
