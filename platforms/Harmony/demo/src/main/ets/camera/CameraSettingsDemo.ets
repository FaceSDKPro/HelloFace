import { DemoL10n } from '../ui/DemoL10n';
import { DemoTheme } from '../ui/DemoTheme';
import { DemoPageHeader } from '../ui/DemoPageHeader';
import { common } from '@kit.AbilityKit';
import { CameraPreviewController, CameraZoomRange, CameraZoomRanges } from './CameraPreviewController';
import {
  CAMERA_RESOLUTION_PRESETS, CameraAnalysisResolution, CameraDemoSettings, CameraDemoSettingsStore,
  CameraResolutionPreset, cameraResolutionLabel
} from './CameraDemoSettings';

/**
 * Shared resolution and coordinate-mirroring settings for all real-time Demos.
 *
 * 所有实时 Demo 共用的分辨率与坐标镜像校正设置。
 */
@Component
export struct CameraSettingsDemo {
  onExit: () => void = () => {};
  @State private resolution: CameraAnalysisResolution | undefined = undefined;
  @State private mirrorCoordinates: boolean = false;
  @State private loading: boolean = true;
  @State private saveState: string = DemoL10n.text("正在读取设置…");
  @State private zoomRatio: number = 0;
  @State private prefersBackCamera: boolean = false;
  @State private zoomRanges: CameraZoomRanges | undefined = undefined;
  @State private zoomLoading: boolean = false;
  @State private zoomReadFailed: boolean = false;
  private zoomRequest: number = 0;
  private zoomEdited: boolean = false;
  private visible: boolean = false;
  private lifecycleGeneration: number = 0;
  private savePending: boolean = false;
  private saving: boolean = false;
  private saveTask: Promise<void> | undefined = undefined;

  aboutToAppear(): void {
    this.visible = true;
    this.loading = true;
    this.saveState = DemoL10n.text("正在读取设置…");
    const generation: number = ++this.lifecycleGeneration;
    this.loadSettings(generation);
  }

  aboutToDisappear(): void {
    this.saveZoomEdit();
    this.visible = false;
    this.lifecycleGeneration += 1;
  }

  build() {
    Column() {
      DemoPageHeader({ title: DemoL10n.text("SDK参数设置"), onBack: (): void => this.onExit() })

      Scroll() {
        Column({ space: 18 }) {
          Column({ space: 8 }) {
            Text(DemoL10n.text("默认摄像头"))
              .fontSize(17).fontWeight(FontWeight.Bold).fontColor(DemoTheme.contentText).width('100%')
            Row({ space: 8 }) {
              this.DefaultCameraOption(false, DemoL10n.text("前置"))
              this.DefaultCameraOption(true, DemoL10n.text("后置"))
            }.width('100%')
          }
          .padding(20).backgroundColor('#FFFFFF').borderRadius(16).width('100%')

          Column({ space: 12 }) {
            Text(DemoL10n.text("分析分辨率"))
              .fontSize(17)
              .fontColor(DemoTheme.contentText)
              .fontWeight(FontWeight.Bold)
              .width('100%')
            Text(DemoL10n.text("根据你的业务场景，配置合适的摄像头支持的分辨率。") + '\n' +
              DemoL10n.text("未选择档位时，实时人脸搜索使用高档，其他相机功能使用低档。"))
              .fontSize(13)
              .lineHeight(20)
              .fontColor(DemoTheme.contentSecondary)
              .width('100%')
            ForEach(CAMERA_RESOLUTION_PRESETS, (preset: CameraResolutionPreset) => {
              this.ResolutionOption(preset.tier, cameraResolutionLabel(preset))
            }, (preset: CameraResolutionPreset): string => preset.tier)
          }
          .padding(20)
          .backgroundColor('#FFFFFF')
          .borderRadius(16)
          .width('100%')

          Row({ space: 14 }) {
            Column({ space: 5 }) {
              Text(DemoL10n.text("坐标镜像校正"))
                .fontSize(17)
                .fontColor(DemoTheme.contentText)
                .fontWeight(FontWeight.Bold)
              Text(DemoL10n.text("标记与预览左右相反时开启，不影响识别。"))
                .fontSize(13)
                .lineHeight(20)
                .fontColor(DemoTheme.contentSecondary)
            }
            .alignItems(HorizontalAlign.Start)
            .layoutWeight(1)
            Toggle({ type: ToggleType.Switch, isOn: this.mirrorCoordinates })
              .enabled(!this.loading)
              .selectedColor(DemoTheme.contentAccent)
              .onChange((enabled: boolean) => this.setMirrorCoordinates(enabled))
          }
          .padding(20)
          .backgroundColor('#FFFFFF')
          .borderRadius(16)
          .width('100%')

          this.ZoomControl();

          Text(this.saveState)
            .fontSize(13)
            .fontColor(this.saveState.includes(DemoL10n.text("失败")) ? DemoTheme.contentError : DemoTheme.contentAccent)
            .textAlign(TextAlign.Center)
            .width('100%')
        }
        .padding(20)
        .width('100%')
      }
      .layoutWeight(1)
      .width('100%')
    }
    .width('100%')
    .height('100%')
    .backgroundColor(DemoTheme.contentBackground)
  }

  @Builder
  private ResolutionOption(value: CameraAnalysisResolution, label: string) {
    Row({ space: 8 }) {
      Radio({ value: value, group: 'camera-resolution' })
        .checked(this.resolution === value)
        .enabled(!this.loading)
        .radioStyle({ checkedBackgroundColor: DemoTheme.contentAccent })
        .accessibilityText(label)
        .onChange((checked: boolean): void => { if (checked) this.setResolution(value); })
      Text(label).fontSize(15).fontColor(DemoTheme.contentText).layoutWeight(1)
    }.width('100%').constraintSize({ minHeight: 56 }).padding({ left: 8, right: 8 })
      .enabled(!this.loading).onClick(() => this.setResolution(value))
  }

  private async loadSettings(generation: number): Promise<void> {
    try {
      const pendingSave: Promise<void> | undefined = this.saveTask;
      if (pendingSave !== undefined) {
        await pendingSave;
      }
      if (!this.visible || generation !== this.lifecycleGeneration) {
        return;
      }
      const context: common.UIAbilityContext =
        this.getUIContext().getHostContext() as common.UIAbilityContext;
      const settings: CameraDemoSettings = await CameraDemoSettingsStore.load(context);
      if (!this.visible || generation !== this.lifecycleGeneration) {
        return;
      }
      this.resolution = settings.resolution;
      this.mirrorCoordinates = settings.mirrorCoordinates;
      this.zoomRatio = settings.zoomRatio;
      this.prefersBackCamera = settings.prefersBackCamera;
      this.loadZoomRange(false);
      this.saveState = DemoL10n.text("已加载 · {0} · 坐标校正{1}", [String(settings.resolutionLabel()), String(settings.mirrorCoordinates ? DemoL10n.text("开") : DemoL10n.text("关"))]);
    } catch (error) {
      if (this.visible && generation === this.lifecycleGeneration) {
        this.saveState = DemoL10n.text("读取失败，使用默认设置：{0}", [String(error)]);
      }
    } finally {
      if (this.visible && generation === this.lifecycleGeneration) {
        this.loading = false;
      }
    }
  }

  private setResolution(value: CameraAnalysisResolution): void {
    if (this.loading || this.resolution === value) {
      return;
    }
    this.resolution = value;
    this.requestSave();
    this.loadZoomRange(false);
  }

  private setMirrorCoordinates(enabled: boolean): void {
    if (this.loading || this.mirrorCoordinates === enabled) {
      return;
    }
    this.mirrorCoordinates = enabled;
    this.requestSave();
  }

  @Builder
  private DefaultCameraOption(back: boolean, label: string) {
    Row({ space: 8 }) {
      Radio({ value: back ? 'back' : 'front', group: 'default-camera' })
        .checked(this.prefersBackCamera === back)
        .radioStyle({ checkedBackgroundColor: DemoTheme.contentAccent })
        .accessibilityText(label)
        .onChange((checked: boolean): void => { if (checked) this.setDefaultCamera(back); })
      Text(label).fontSize(15).fontColor(DemoTheme.contentText).layoutWeight(1)
    }.layoutWeight(1).constraintSize({ minHeight: 48 })
      .enabled(!this.loading).onClick((): void => this.setDefaultCamera(back))
  }

  private setDefaultCamera(back: boolean): void {
    if (this.loading || this.prefersBackCamera === back) return;
    this.prefersBackCamera = back;
    this.requestSave();
  }

  private get zoomRange(): CameraZoomRange | undefined {
    return this.zoomRanges?.forLens(this.prefersBackCamera);
  }

  private boundedZoom(range: CameraZoomRange): number {
    const requested: number = this.zoomRatio > 0 ? this.zoomRatio : 1;
    return CameraDemoSettings.boundedZoom(requested, range.min, range.max);
  }

  private zoomSteps(range: CameraZoomRange): number {
    return Math.max(1, Math.round((range.max - range.min) * 100));
  }

  private zoomProgress(range: CameraZoomRange): number {
    return Math.round((this.boundedZoom(range) - range.min) / (range.max - range.min) * this.zoomSteps(range));
  }

  private updateZoom(progress: number, mode: SliderChangeMode, range: CameraZoomRange): void {
    const steps: number = this.zoomSteps(range);
    const ratio: number = progress >= steps ? range.max : range.min + (range.max - range.min) * progress / steps;
    if (Math.round(progress) !== this.zoomProgress(range)) {
      this.zoomRatio = ratio;
      this.zoomEdited = true;
    }
    if (mode === SliderChangeMode.End || mode === SliderChangeMode.Click) this.saveZoomEdit();
  }

  private saveZoomEdit(): void {
    if (!this.zoomEdited) return;
    this.zoomEdited = false;
    this.requestSave();
  }

  private lensZoomLabel(): string {
    const front: CameraZoomRange | undefined = this.zoomRanges?.front;
    const back: CameraZoomRange | undefined = this.zoomRanges?.back;
    if (front === undefined || back === undefined || front.min === back.min && front.max === back.max) return '';
    return DemoL10n.text("前摄 {0} · 后摄 {1}", [
      `${this.boundedZoom(front).toFixed(2)}×`, `${this.boundedZoom(back).toFixed(2)}×`
    ]);
  }

  @Builder
  private ZoomControl() {
    Column({ space: 10 }) {
      Text(DemoL10n.text("变焦倍率"))
        .fontSize(17).fontWeight(FontWeight.Bold).fontColor(DemoTheme.contentText).width('100%')
      if (this.zoomLoading) {
        Text(DemoL10n.text("正在读取镜头变焦范围…"))
          .fontSize(14).fontColor(DemoTheme.contentSecondary).width('100%')
      } else if (this.zoomRange !== undefined) {
        Text(this.zoomRange.min === this.zoomRange.max ?
          DemoL10n.text("固定倍率 {0}", [`${this.zoomRange.min.toFixed(2)}×`]) :
          `${this.boundedZoom(this.zoomRange).toFixed(2)}× · ${this.zoomRange.min.toFixed(2)}×–${this.zoomRange.max.toFixed(2)}×`)
          .fontSize(14).fontColor(DemoTheme.contentSecondary).width('100%')
        if (this.zoomRange.min < this.zoomRange.max) {
          Slider({ value: this.zoomProgress(this.zoomRange), min: 0, max: this.zoomSteps(this.zoomRange), step: 1 })
            .selectedColor(DemoTheme.contentAccent)
            .accessibilityText(DemoL10n.text("变焦倍率"))
            .accessibilityDescription(`${this.boundedZoom(this.zoomRange).toFixed(2)}×`)
            .onChange((value: number, mode: SliderChangeMode): void => {
              if (this.zoomRange !== undefined) this.updateZoom(value, mode, this.zoomRange);
            })
          if (this.lensZoomLabel() !== '') {
            Text(this.lensZoomLabel())
              .fontSize(13).fontColor(DemoTheme.contentSecondary).width('100%')
          }
          Button(DemoL10n.text("恢复默认倍率"))
            .enabled(this.zoomRatio !== 0)
            .onClick((): void => {
              this.zoomRatio = 0;
              this.zoomEdited = true;
              this.saveZoomEdit();
            })
        }
      } else {
        if (this.zoomReadFailed) {
          Text(DemoL10n.text("无法读取镜头变焦范围"))
            .fontSize(14).fontColor(DemoTheme.contentSecondary).width('100%')
        }
        Button(DemoL10n.text("读取镜头变焦范围"))
          .enabled(!this.loading && !this.zoomLoading)
          .onClick((): void => { this.loadZoomRange(true); })
      }
    }
    .padding(20).backgroundColor('#FFFFFF').borderRadius(16).width('100%')
  }

  private async loadZoomRange(requestPermission: boolean): Promise<void> {
    const generation: number = this.lifecycleGeneration;
    const request: number = ++this.zoomRequest;
    const isCurrent = (): boolean => this.visible && generation === this.lifecycleGeneration && request === this.zoomRequest;
    this.zoomLoading = true;
    this.zoomReadFailed = false;
    try {
      const context: common.UIAbilityContext = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const range: CameraZoomRanges | undefined = await CameraPreviewController.readZoomRange(
        context, new CameraDemoSettings(this.resolution), requestPermission, isCurrent);
      if (isCurrent()) {
        this.zoomRanges = range;
        this.zoomReadFailed = range === undefined && requestPermission;
      }
    } catch (_) {
      if (isCurrent()) {
        this.zoomRanges = undefined;
        this.zoomReadFailed = requestPermission;
      }
    } finally {
      if (isCurrent()) this.zoomLoading = false;
    }
  }

  private requestSave(): void {
    this.savePending = true;
    this.saveState = DemoL10n.text("正在保存…");
    if (!this.saving) {
      const task: Promise<void> = this.persistPendingSettings();
      this.saveTask = task;
      CameraDemoSettingsStore.trackSave(task);
      task.then((): void => this.clearSaveTask(task), (error: Error): void => {
        this.saving = false;
        this.clearSaveTask(task);
        if (this.visible) {
          this.saveState = DemoL10n.text("保存失败：{0}", [String(error)]);
        }
      });
    }
  }

  private clearSaveTask(task: Promise<void>): void {
    if (this.saveTask === task) {
      this.saveTask = undefined;
    }
  }

  private async persistPendingSettings(): Promise<void> {
    this.saving = true;
    let context: common.UIAbilityContext;
    try {
      context = this.getUIContext().getHostContext() as common.UIAbilityContext;
    } catch (error) {
      this.savePending = false;
      this.saving = false;
      if (this.visible) {
        this.saveState = DemoL10n.text("保存失败：{0}", [String(error)]);
      }
      return;
    }
    while (this.savePending) {
      this.savePending = false;
      const settings = new CameraDemoSettings(this.resolution, this.mirrorCoordinates,
        this.zoomRatio, this.prefersBackCamera);
      try {
        await CameraDemoSettingsStore.save(context, settings);
        if (this.visible) {
          this.saveState = DemoL10n.text("已保存 · {0} · 坐标校正{1}", [String(settings.resolutionLabel()), String(settings.mirrorCoordinates ? DemoL10n.text("开") : DemoL10n.text("关"))]);
        }
      } catch (error) {
        if (this.visible) {
          this.saveState = DemoL10n.text("保存失败：{0}", [String(error)]);
        }
      }
    }
    this.saving = false;
  }
}
