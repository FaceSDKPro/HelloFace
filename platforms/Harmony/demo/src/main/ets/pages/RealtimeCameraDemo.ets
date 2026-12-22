import { DemoL10n } from '../ui/DemoL10n';
import { FacePhotoStore, FacePhoto } from '../verification/FacePhotoStore';
import { FaceVerificationFlow } from '../verification/FaceVerificationFlow';
import { FaceLivenessFlow } from '../liveness/FaceLivenessFlow';
import { DemoPromptSpeech } from '../ui/DemoPromptSpeech';
import { SearchSettingsDialog } from '../search/SearchSettingsDialog';
import { SearchScreenPresentation } from '../search/SearchScreenPresentation';
import { createDemoFaceSearchConfig } from '../search/DemoFaceSearchConfig';
import { DemoTheme } from '../ui/DemoTheme';
import { RealtimeMode } from '../camera/RealtimeMode';
import { DemoCameraCallbacks, DemoFlowListener, DemoSearchListener, DemoFlowOutcome } from '../camera/DemoCallbacks';
import { FaceDetectionOverlay } from '../detection/FaceDetectionOverlay';
import { FaceCaptureOverlay } from '../ui/FaceCaptureOverlay';
import { FaceSearchOverlay } from '../search/FaceSearchOverlay';
import { FaceSearchOverlayState } from '../search/FaceSearchOverlayState';
import { FaceSearchOverlayExpirySchedule } from '../search/FaceSearchOverlayExpirySchedule';
import { FaceFlowGuidance, FaceFlowUi } from '../ui/FaceFlowUi';
import { FaceSearchStatusUi } from '../search/FaceSearchStatusUi';
import { DemoErrorUi } from '../ui/DemoErrorUi';
import { common } from '@kit.AbilityKit';
import { systemDateTime } from '@kit.BasicServicesKit';
import { image } from '@kit.ImageKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import {
  FaceAction,
  FaceCaptureResult,
  FaceDetectionConfig,
  FaceDetectionResult,
  FaceFlowListener,
  FaceFlowProgress,
  FaceFlowResult,
  FaceFlowStage,
  FaceRealtimeProcessor,
  FaceRequest,
  FaceSearchSessionConfig,
  FaceSearchDatabase,
  FaceSearchFrame,
  FaceSearchListener,
  FaceSearchMode,
  FaceSearchProgress,
  FaceSearchResult,
  FaceSearchSession,
  FaceSearchStage,
  HiFaceError,
  HiFaceErrorCode,
  HiFaceResult,
  HiFaceSdk,
  Yuv420Frame
} from 'hiface';
import { CameraFlowStartQueue } from '../camera/CameraFlowStartQueue';
import { CameraAnalysisResolution, CameraDemoSettings, CameraDemoSettingsStore } from '../camera/CameraDemoSettings';
import { CameraPageLifecycle } from '../camera/CameraPageLifecycle';
import { CameraScreenPresentation } from '../camera/CameraScreenPresentation';
import { FaceChallenge } from '../ui/FaceChallenge';
import { CameraPreviewController } from '../camera/CameraPreviewController';
import { CameraPreviewCallbacks, CameraPreviewState } from '../camera/CameraPreviewCallbacks';
import { CameraPreviewBounds, CameraPreviewLayout } from '../camera/CameraPreviewLayout';
import { PixelMapResource } from '../ui/PixelMapResource';
import { FrameCallback, KeyboardAvoidMode } from '@kit.ArkUI';

const ACTION_TIMEOUT_MILLIS: number = 3000;
const CAPTURE_STABLE_COUNTDOWN_MILLIS: number = 700;
const CAMERA_LOG_DOMAIN: number = 0xFF00;
const CAMERA_LOG_TAG: string = 'HiFaceCamera';
const CAMERA_ICON_SIZE: number = 48;
const CAMERA_TOOLBAR_PADDING: number = 12;
const SEARCH_ACTIVE_FPS: number = 20;
const SEARCH_ACTIVE_ANALYSIS_FPS: number = 20;
const SEARCH_IDLE_FPS: number = 10;
const SEARCH_IDLE_ANALYSIS_FPS: number = 5;

/**
 * ArkUI frame callback forwarding to the current overlay drawing action without owning SDK or camera
 * resources.
 *
 * 转发当前叠加层绘制操作的 ArkUI 帧回调，不持有 SDK 或相机资源。
 */
class OverlayFrameCallback extends FrameCallback {
  private readonly draw: () => void;

  constructor(draw: () => void) {
    super();
    this.draw = draw;
  }

  onFrame(_frameTimeInNano: number): void {
    this.draw();
  }
}

/**
 * Shared CameraKit page for detection, capture, liveness, verification, and search. Borrow the root-owned
 * SDK by reference, own camera/request/search handles locally, and compose overlays and confirmation UI.
 *
 * Surface and flow generations reject results from old camera instances or requests. Pause/leave paths
 * stop input before restoring display policy; only explicit confirmation persists a capture. SDK/Core owns
 * recognition and liveness decisions.
 * Face occlusion detection is in beta testing.
 *
 * 检测、采集、活体、验证与搜索共用的 CameraKit 页面；按引用使用根页面 SDK，本地持有相机/请求/搜索句柄，并组合叠加层与确认 UI。
 *
 * Surface 和业务代次拦截旧相机、旧请求的结果；暂停/离页先停输入再恢复显示策略，只有明确确认才保存采集。识别与活体判定由 SDK/Core 负责。
 * 人脸遮挡检测Beta验证中。
 */
@Component
export struct RealtimeCameraDemo {
  @Require
  // SDK 是共享服务引用；@Prop 会深拷贝内部 Promise，破坏启停队列和会话状态。
  sdk: HiFaceSdk;
  @Prop initialMode: RealtimeMode = RealtimeMode.DETECTION;
  @Prop initialReferenceFeature: string = '';
  albumCandidate: FaceCaptureResult | undefined = undefined;
  onPickAnother: () => void = () => {};
  @Prop flowConfigured: boolean = false;
  @Prop flowActions: FaceAction[] = [];
  @Prop flowSilentLiveness: boolean = true;
  @Prop flowRecordVideo: boolean = false;
  onFaceFlowResult: (message: string, outcome: DemoFlowOutcome,
    frameJpeg?: ArrayBuffer, videoMP4?: ArrayBuffer) => void = () => {};
  @Prop initialSearchConfig: FaceSearchSessionConfig = createDemoFaceSearchConfig();
  @Prop referenceFaceId: string = '';
  private readonly searchScreenPresentation: SearchScreenPresentation = new SearchScreenPresentation();
  private readonly cameraScreenPresentation: CameraScreenPresentation = new CameraScreenPresentation();
  onReferenceConfirmed: (faceId: string, feature: string, photo?: FacePhoto) => Promise<boolean> =
    async (): Promise<boolean> => false;
  onEnroll: () => void = () => {};
  onSearchConfigChanged: (config: FaceSearchSessionConfig) => void = () => {};
  cameraLifecycle: CameraPageLifecycle = new CameraPageLifecycle();
  onExit: (message?: string) => void = () => {};
  onOpenLibrary: () => void = () => {};
  @State private detectedPeople: number = 0;
  @State private searchedPeople: number = 0;
  @State private resultState: string = DemoL10n.text("启动相机后将持续检测人脸");
  @State private guideState: string = DemoL10n.text("实时检测");
  @State private searchResultText: string = '';
  @State private searchMatchCaption: string = '';
  @State private frontCamera: boolean = true;
  private lastOpenedFrontCamera: boolean | undefined = undefined;
  @State private currentMode: RealtimeMode = RealtimeMode.DETECTION;
  @State private detectionPhoto: image.PixelMap | undefined = undefined;
  @State private canTakePhoto: boolean = false;
  private takePhoto: boolean = false;
  // Owned aligned preview for the staged capture. Release it on replacement or exit.
  @State private capturedFace: image.PixelMap | undefined = undefined;
  @State private capturedFaceMirrored: boolean = false;
  @State private flowBusy: boolean = false;
  // A pending SDK start owns flowBusy. Only a running request or search session owns flowActive.
  private flowActive: boolean = false;
  @State private switchingCamera: boolean = false;
  @State private cameraReady: boolean = false;
  @State private cameraFailed: boolean = false;
  @State private cameraError: string = '';
  // A valid preview and feature are staged. The user still has to confirm the save.
  @State private captureAwaitingConfirmation: boolean = false;
  @State private searchConfiguration: FaceSearchSessionConfig = createDemoFaceSearchConfig();
  @State private searchSettingsVisible: boolean = false;
  @State private searchRetryVisible: boolean = false;
  @State private cameraEnrollmentFaceId: string = '';
  @State private resultVisible: boolean = false;
  @State private resultRetryVisible: boolean = false;
  @State private enrollmentError: string = '';
  @State private cameraEnrollmentGroup: string = '';
  @State private libraryBusy: boolean = false;
  @State private dialogViewportHeight: number = 600;
  private previousKeyboardAvoidMode: KeyboardAvoidMode = KeyboardAvoidMode.OFFSET;
  private readonly xComponentController: XComponentController = new XComponentController();
  private readonly canvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly canvasContext: CanvasRenderingContext2D =
    new CanvasRenderingContext2D(this.canvasSettings);
  private readonly flowDetectionConfig: FaceDetectionConfig = FaceDetectionConfig.defaultConfig();
  // Enable detailed landmarks for the contours and the head pose used by the shutter.
  private readonly detectionConfig: FaceDetectionConfig = new FaceDetectionConfig(10, true);
  private cameraController: CameraPreviewController | undefined = undefined;
  private realtimeProcessor: FaceRealtimeProcessor | undefined = undefined;
  // 页面拥有请求/搜索句柄；切页或退后台先取消业务，再停止相机送帧。
  private activeRequest: FaceRequest | undefined = undefined;
  private promptSpeech: DemoPromptSpeech | undefined = undefined;
  private activeSearchSession: FaceSearchSession | undefined = undefined;
  // Explicit enrollment writes own this connection; camera search manages a separate one.
  private enrollmentDatabaseConnection: FaceSearchDatabase | undefined = undefined;
  private referenceFeature: string | undefined = undefined;
  // Feature paired with capturedFace, for either 1:1 reference or search enrollment.
  private pendingReferenceFeature: string | undefined = undefined;
  private lastDetection: FaceDetectionResult | undefined = undefined;
  private readonly searchOverlayState: FaceSearchOverlayState = new FaceSearchOverlayState();
  @State private previewWidth: number = 0;
  @State private previewHeight: number = 0;
  private visible: boolean = false;
  // SDK callbacks, capture previews, camera surfaces and enrollment writes each have their own lifetime.
  // Advances when the current mode/request is stopped or replaced.
  private flowGeneration: number = 0;
  // Rejects previews and save completions belonging to a replaced capture.
  private captureGeneration: number = 0;
  // Identifies the current Surface/controller binding during camera switches and restarts.
  private cameraSurfaceGeneration: number = 0;
  // Invalidates enrollment database work after the connection or page is replaced.
  private libraryGeneration: number = 0;
  private mirrorCoordinatesCorrection: boolean = false;
  // Remember the session paused by settings so Cancel can resume it.
  private searchPausedForSettings: boolean = false;
  private lastSearchError: HiFaceError | undefined = undefined;
  private surfaceAvailable: boolean = false;
  // Binding ID for safely unregistering this page’s lifecycle callbacks.
  private lifecycleBinding: number = 0;
  @State private previewAspect: number = 0.75;
  private countdownTimer: number = -1;
  // Uptime milliseconds; remaining is a 1-to-0 display fraction, independent of SDK outcome decisions.
  private countdownStart: number = 0;
  private countdownDuration: number = 0;
  private countdownRemaining: number = 1;
  private searchOverlayExpiryTimer: number = -1;
  private readonly searchOverlayExpirySchedule: FaceSearchOverlayExpirySchedule =
    new FaceSearchOverlayExpirySchedule();
  // One pending Canvas repaint can consume the latest detection or search state.
  private overlayFramePending: boolean = false;
  private searchCameraIdle: boolean = false;
  private readonly overlayFrameCallback: FrameCallback =
    new OverlayFrameCallback((): void => this.drawOverlayFrame());

  /**
   * Restore entry options and bind foreground/back/leave handlers before starting work. Album confirmation
   * bypasses camera setup; live modes wait for the XComponent Surface and camera readiness.
   *
   * 先恢复入口选项并绑定前后台、返回和离页回调；相册确认不建立相机，实时模式等待 XComponent Surface 与相机就绪后启动。
   */
  aboutToAppear(): void {
    this.previousKeyboardAvoidMode = this.getUIContext().getKeyboardAvoidMode();
    this.getUIContext().setKeyboardAvoidMode(KeyboardAvoidMode.RESIZE_WITH_CARET);
    this.visible = true;
    this.lastSearchError = undefined;
    this.switchingCamera = false;
    this.cameraReady = false;
    this.lastOpenedFrontCamera = undefined;
    this.flowActive = false;
    this.captureAwaitingConfirmation = false;
    this.pendingReferenceFeature = undefined;
    this.searchOverlayState.clear();
    this.currentMode = this.initialMode;
    this.searchConfiguration = this.initialSearchConfig;
    this.referenceFeature = this.initialReferenceFeature.length > 0 ?
      this.initialReferenceFeature : undefined;
    this.searchSettingsVisible = false;
    this.searchRetryVisible = false;
    this.searchCameraIdle = false;
    if (this.albumCandidate !== undefined) {
      // Album and camera share the confirmation dialog. A photo needs no camera session.
      this.lifecycleBinding = this.cameraLifecycle.bind(() => {}, () => {}, () => this.libraryBusy,
        () => { this.visible = false; });
      const sample = this.albumCandidate;
      if (sample.alignedRgba !== undefined && sample.feature !== undefined) {
        this.stageEnrollmentCandidate(sample.feature, sample.alignedRgba, sample.alignedSide, false, ++this.captureGeneration);
      }
      return;
    }
    this.updateModeGuidance(this.currentMode);
    if (this.isSearchMode()) {
      this.searchScreenPresentation.onIdleStateChanged = (idle: boolean): void =>
        this.setSearchCameraIdle(idle);
    }
    this.realtimeProcessor = this.sdk.createRealtimeProcessor();
    this.lifecycleBinding = this.cameraLifecycle.bind(() => {
      // 先停帧和流程，避免迟到回调覆盖已恢复的亮度。
      this.suspendCamera();
      this.deactivateCameraPresentation();
    }, () => {
      if (!this.visible) return;
      // 回到前台时重新记录用户当前值，应用当前相机页显示策略后再恢复相机。
      this.activateCameraPresentation();
      if (this.surfaceAvailable) this.onSurfaceReady();
    }, () => {
      if (this.searchSettingsVisible) {
        this.cancelSearchSettings();
        return true;
      }
      return this.resultVisible || this.captureAwaitingConfirmation;
    }, () => {
      this.leaveCameraPage();
    });
    if (this.cameraLifecycle.isActive()) this.activateCameraPresentation();
  }

  /**
   * Unbind this page, invalidate late work, and release flow, preview, processor, and camera resources.
   * Restore the prior keyboard avoidance mode after page-owned cleanup has been initiated.
   *
   * 解除本页绑定、作废晚到任务并释放流程、预览、处理器和相机资源；启动页面资源清理后恢复先前键盘避让模式。
   */
  aboutToDisappear(): void {
    this.cameraLifecycle.unbind(this.lifecycleBinding);
    this.leaveCameraPage();
    this.referenceFeature = undefined;
    this.pendingReferenceFeature = undefined;
    this.captureAwaitingConfirmation = false;
    this.releaseCapturedFace();
    this.realtimeProcessor?.close();
    this.realtimeProcessor = undefined;
    this.getUIContext().setKeyboardAvoidMode(this.previousKeyboardAvoidMode);
  }

  private leaveCameraPage(): void {
    this.visible = false;
    this.suspendCamera();
    this.promptSpeech?.close();
    this.promptSpeech = undefined;
    this.deactivateCameraPresentation();
  }

  private isPageActive(): boolean {
    return this.visible && this.cameraLifecycle.isActive();
  }

  /** 搜索页保留动态亮度，其余相机页每次进入前台固定使用 90% 亮度。 */
  private activateCameraPresentation(): void {
    if (!this.isPageActive()) return;
    const context: common.UIAbilityContext =
      this.getUIContext().getHostContext() as common.UIAbilityContext;
    if (this.isSearchMode()) {
      this.searchScreenPresentation.enter(context);
    } else {
      this.cameraScreenPresentation.enter(context);
    }
  }

  private deactivateCameraPresentation(): void {
    if (this.isSearchMode()) {
      this.searchScreenPresentation.leave();
    } else {
      this.cameraScreenPresentation.leave();
    }
  }

  build() {
    Stack() {
      if (this.albumCandidate === undefined) {
        this.CameraContent()
      }
      if (this.captureAwaitingConfirmation) {
        this.EnrollmentConfirmation()
      }
      if (this.resultVisible) {
        this.CompletionDialog()
      }
      if (this.searchSettingsVisible) {
        SearchSettingsDialog({
          viewportHeight: this.dialogViewportHeight,
          initialConfig: this.searchConfig(this.currentMode === RealtimeMode.SEARCH_MULTI ?
            FaceSearchMode.MULTI_FACE : FaceSearchMode.SINGLE_FACE),
          onCancel: (): void => this.cancelSearchSettings(),
          onApply: (config: FaceSearchSessionConfig): void => this.commitSearchSettings(config)
        })
      }
    }.width('100%').height('100%')
      .onAreaChange((_, area) => { this.dialogViewportHeight = Number.parseFloat(`${area.height}`); })
  }

  @Builder
  private CameraContent() {
    Column() {
      if (!this.isGuidedMode()) {
        this.CameraToolbar()
      }
      Stack({ alignContent: Alignment.TopStart }) {
        Stack({ alignContent: Alignment.Center }) {
          Stack() {
            XComponent({ id: 'hiface-camera-preview', type: XComponentType.SURFACE,
              controller: this.xComponentController })
              .width('100%').height('100%')
              .backgroundColor('#000000')
              .onLoad(() => this.onSurfaceReady())
              .onDestroy(() => this.onSurfaceDestroyed())
            if (!this.isGuidedMode()) {
              Canvas(this.canvasContext).width('100%').height('100%').hitTestBehavior(HitTestMode.None)
                .onReady(() => this.drawOverlay())
            }
            if (this.isSearchMode() && this.detectedPeople > 1) {
              Column() {
                Blank()
                Text(DemoL10n.text("检测到 {0} 人 · ", [String(this.detectedPeople)]) +
                  (this.currentMode === RealtimeMode.SEARCH_SINGLE ? DemoL10n.text("优先识别最大脸") :
                    DemoL10n.text("本次处理 {0} 人", [String(this.searchedPeople)])))
                  .fontSize(11).fontColor(DemoTheme.textOnDark)
                  .padding({ left: 10, right: 10, top: 8, bottom: 8 })
                  .backgroundColor('#D9172233').borderRadius(12).maxLines(2)
              }.width('100%').height('100%').padding(12).alignItems(HorizontalAlign.Start)
              .hitTestBehavior(HitTestMode.None).zIndex(1)
            }
          }.size(this.previewSurfaceSize())
            .translate({ y: this.previewVerticalOffset() })
            .borderRadius(this.isGuidedMode() ? 0 : 18).clip(true)
        }.width('100%').height('100%')
        if (this.isGuidedMode()) {
          Canvas(this.canvasContext).width('100%').height('100%').hitTestBehavior(HitTestMode.None)
            .onReady(() => this.drawOverlay())
        }
        if (this.isGuidedMode()) {
          this.CameraToolbar()
        }
        if (this.cameraFailed) {
          Column({ space: 12 }) {
            Text(DemoL10n.text("相机暂时不可用")).fontSize(16).fontColor(this.isGuidedMode() ? DemoTheme.contentText : DemoTheme.textOnDark)
            Text(this.cameraError).fontSize(12).fontColor(this.isGuidedMode() ? DemoTheme.contentSecondary : DemoTheme.textOnDarkSecondary)
              .textAlign(TextAlign.Center).padding({ left: 20, right: 20 })
            Button(DemoL10n.text("重试")).backgroundColor(DemoTheme.primary).fontColor(DemoTheme.contentText).onClick(() => this.onSurfaceReady())
          }.width('100%').height('100%').justifyContent(FlexAlign.Center).zIndex(1)
        }
      }.layoutWeight(1).width('100%').backgroundColor(this.isGuidedMode() ? '#000000' : DemoTheme.searchBackground).clip(true)
      .onAreaChange((_, area) => {
        this.previewWidth = Number.parseFloat(`${area.width}`);
        this.previewHeight = Number.parseFloat(`${area.height}`);
        this.drawOverlay();
      })
      if (this.currentMode === RealtimeMode.DETECTION) {
        this.DetectionActions()
      }
      if (this.isSearchMode()) {
        Column({ space: 10 }) {
          this.SearchStatus()
          Row({ space: 10 }) {
            this.SearchActionButton($r('app.media.ic_search_add'), DemoL10n.text("录入人脸"), true,
              (): void => this.onEnroll())
            this.SearchActionButton($r('app.media.ic_search_library'), DemoL10n.text("人脸库"), false,
              (): void => this.onOpenLibrary())
          }.width('100%')
        }.padding({ left: 16, right: 16, top: 10, bottom: 12 }).width('100%')
      }
    }.width('100%').height('100%').backgroundColor(DemoTheme.searchBackground)
  }

  // Each shot replaces the in-memory thumbnail. Suspending the camera releases it.
  //
  // 拍照只更新页面内的缩略图，不写入相册。暂停相机时释放图片。
  @Builder
  private DetectionActions() {
    Stack({ alignContent: Alignment.Center }) {
      if (this.detectionPhoto !== undefined) {
        Row() {
          Image(this.detectionPhoto).width(56).height(56).objectFit(ImageFit.Cover).borderRadius(12)
        }.width('100%').padding({ left: 20 }).hitTestBehavior(HitTestMode.None)
      }
      Button({ type: ButtonType.Circle }) {
        Column().width(54).height(54).borderRadius(27)
          .backgroundColor(this.canTakePhoto ? Color.White : Color.Gray)
      }.width(68).height(68).padding(0).backgroundColor(Color.Transparent)
        .border({ width: 3, color: this.canTakePhoto ? Color.White : Color.Gray })
        .accessibilityText(DemoL10n.text("拍照")).enabled(this.canTakePhoto)
        .onClick(() => { this.takePhoto = true; })
    }.width('100%').height(92)
  }

  @Builder
  private CameraToolbar() {
    Row() {
      this.CameraIcon($r('app.media.ic_navigation_back'), DemoL10n.text("返回"), (): void => this.onExit())
      Blank()
      if (this.isSearchMode()) {
        this.CameraIcon($r('app.media.ic_search_settings'), DemoL10n.text("搜索设置"), (): void => this.openSearchSettings())
      }
      if (this.currentMode === RealtimeMode.DETECTION || this.isSearchMode() ||
        this.currentMode === RealtimeMode.LIVENESS) {
        this.CameraIcon($r('app.media.ic_camera_switch'), DemoL10n.text("切换摄像头"), (): void => { this.switchCamera(); })
      }
    }.width('100%').padding({
      top: this.isSearchMode() ? 6 : CAMERA_TOOLBAR_PADDING,
      left: this.isSearchMode() ? 6 : CAMERA_TOOLBAR_PADDING,
      right: this.isSearchMode() ? 6 : CAMERA_TOOLBAR_PADDING
    }).zIndex(2)
  }

  @Builder
  private CameraIcon(icon: Resource, label: string, action: () => void) {
    Button({ type: ButtonType.Circle }) {
      Stack({ alignContent: Alignment.Center }) {
        if (this.isSearchMode()) {
          Column().width(36).height(36).borderRadius(18).backgroundColor('#D9172233')
        }
        if (this.isGuidedMode()) {
          Image(icon).width(24).height(24).fillColor(DemoTheme.brand)
        } else {
          // Keep the white SVG strokes and the transparent camera outline.
          Image(icon).width(20).height(20)
        }
      }.width(CAMERA_ICON_SIZE).height(CAMERA_ICON_SIZE)
    }.width(CAMERA_ICON_SIZE).height(CAMERA_ICON_SIZE).padding(0).backgroundColor(Color.Transparent)
    .accessibilityText(label).enabled(label === DemoL10n.text("返回") ||
      (!this.switchingCamera && (label !== DemoL10n.text("切换摄像头") || this.cameraReady))).onClick(action)
  }

  /** 与 Android 搜索页按钮保持一致：48dp 高、20dp 图标、13sp 中字重，并关闭平台默认内容边距。 */
  @Builder
  private SearchActionButton(icon: Resource, label: string, primary: boolean, action: () => void) {
    Button({ type: ButtonType.Normal }) {
      Row({ space: 6 }) {
        Image(icon).width(20).height(20)
          .fillColor(primary ? DemoTheme.searchBackground : DemoTheme.textOnDarkSecondary)
        Text(label).fontSize(13).fontWeight(FontWeight.Medium)
          .fontColor(primary ? DemoTheme.searchBackground : DemoTheme.textOnDark)
      }.width('100%').height('100%').justifyContent(FlexAlign.Center).alignItems(VerticalAlign.Center)
    }.height(48).layoutWeight(1).padding(0).borderRadius(16)
      .backgroundColor(primary ? DemoTheme.searchAccent : DemoTheme.searchSurface)
      .border({ width: primary ? 0 : 1, color: primary ? Color.Transparent : DemoTheme.searchBorder })
      .onClick(action)
  }

  @Builder
  private SearchStatus() {
    Column({ space: 4 }) {
      Row({ space: 7 }) {
        Column().width(6).height(6).borderRadius(3).backgroundColor(this.statusColor())
        Text(this.searchOptions())
          .fontSize(17).fontWeight(FontWeight.Medium).fontColor(DemoTheme.textOnDark).maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
      }.height(28).width('100%')
      Row({ space: 6 }) {
        Text(this.cameraFailed ? this.cameraError : this.searchMatchCaption.length > 0 ? this.searchMatchCaption :
          this.searchResultText.length > 0 ? this.searchResultText.split('\n')[0] :
            this.resultState.length > 0 ? `${this.guideState} · ${this.resultState}` : this.guideState)
          .fontSize(18).fontWeight(FontWeight.Medium).fontColor(DemoTheme.textOnDark).maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis }).layoutWeight(1)
          .onClick(() => {
            this.getUIContext().showAlertDialog({ message: `${this.searchOptions()}\n${this.guideState}\n${this.resultState}\n${this.searchResultText}`,
              confirm: { value: DemoL10n.text("返回"), action: (): void => {} } });
          })
        if (this.searchRetryVisible) {
          Button(DemoL10n.text("重试")).height(28).fontSize(12).backgroundColor(Color.Transparent)
            .fontColor(DemoTheme.searchAccent).enabled(this.cameraReady && !this.flowBusy)
            .onClick(() => this.resumeSearch())
        }
      }.height(28).width('100%')
    }.height(76).padding({ left: 12, right: 12, top: 8, bottom: 8 }).width('100%')
    .backgroundColor(DemoTheme.searchSurface).border({ width: 1, color: DemoTheme.searchBorder }).borderRadius(20)
  }

  @Builder
  private EnrollmentConfirmation() {
    Stack() {
      Column().width('100%').height('100%').backgroundColor('#9E000000').onClick(() => {})
      Column() {
        Scroll() {
          Column({ space: 14 }) {
            Text(this.isSearchEnrollment() ? DemoL10n.text("确认录入信息") : DemoL10n.text("确认这张人脸照片？"))
              .fontSize(18).fontWeight(FontWeight.Bold).fontColor(this.dialogText()).width('100%')
            if (this.capturedFace !== undefined) {
              Image(this.capturedFace).width(this.isSearchEnrollment() ? 144 : 188)
                .height(this.isSearchEnrollment() ? 144 : 188).borderRadius(16).objectFit(ImageFit.Cover)
                .scale({ x: this.capturedFaceMirrored ? -1 : 1, y: 1 })
            }
            Text(this.isSearchEnrollment() ? 'Face ID' : DemoL10n.text("确认为清晰无遮挡正脸"))
              .fontSize(14).fontColor(this.isSearchEnrollment() ? DemoTheme.textOnDarkSecondary : DemoTheme.contentSecondary).width('100%')
              .textAlign(this.isSearchEnrollment() ? TextAlign.Start : TextAlign.Center)
            TextInput({ text: this.cameraEnrollmentFaceId, placeholder: DemoL10n.text("输入 Face ID") })
              .height(48).maxLength(64).fontSize(14).fontColor(this.dialogText()).backgroundColor(this.dialogField())
              .borderRadius(12).caretColor(this.isSearchEnrollment() ? DemoTheme.searchAccent : DemoTheme.primary)
              .enterKeyType(this.isSearchEnrollment() ? EnterKeyType.Next : EnterKeyType.Done)
              .onSubmit(() => {
                if (this.isSearchEnrollment()) this.getUIContext().getFocusController().requestFocus('enrollmentGroup');
                else this.dismissEnrollmentKeyboard();
              })
              .enabled(!this.libraryBusy).onChange((value: string) => { this.cameraEnrollmentFaceId = value; })
            if (this.isSearchEnrollment()) {
              Text(DemoL10n.text("分组选填，留空为未分组。")).fontSize(12).fontColor(DemoTheme.textOnDarkSecondary).width('100%')
              TextInput({ text: this.cameraEnrollmentGroup, placeholder: DemoL10n.text("分组") })
                .id('enrollmentGroup').height(48).fontSize(14).fontColor(DemoTheme.textOnDark).backgroundColor('#243247')
                .borderRadius(12).caretColor(DemoTheme.searchAccent).enabled(!this.libraryBusy)
                .enterKeyType(EnterKeyType.Done).onSubmit(() => this.dismissEnrollmentKeyboard())
                .onChange((value: string) => { this.cameraEnrollmentGroup = value; })
            }
            if (this.enrollmentError.length > 0) {
              Text(this.enrollmentError).fontSize(12).fontColor(this.isSearchEnrollment() ? DemoTheme.searchError : DemoTheme.contentError)
                .width('100%')
            }
          }.padding({ left: 16, right: 16, top: 20, bottom: 16 }).width('100%')
        }.width('100%').constraintSize({ maxHeight: Math.max(64, this.dialogViewportHeight - 112) })
        .scrollBar(BarState.Auto)
        Row({ space: 10 }) {
          Button(this.isSearchEnrollment() ? DemoL10n.text("重拍") : DemoL10n.text("重试")).layoutWeight(1).height(44).fontSize(16)
            .backgroundColor(this.dialogField()).fontColor(this.dialogText()).enabled(!this.libraryBusy)
            .onClick(() => { this.dismissEnrollmentKeyboard(); this.retryCapture(); })
          Button(this.libraryBusy ? DemoL10n.text("保存中…") : this.isSearchEnrollment() ? DemoL10n.text("保存") : DemoL10n.text("完成"))
            .layoutWeight(1).height(44).fontSize(16).backgroundColor(this.isSearchEnrollment() ? DemoTheme.searchAccent : DemoTheme.primary)
            .fontColor(DemoTheme.contentText).enabled(!this.libraryBusy)
            .onClick(() => { this.dismissEnrollmentKeyboard(); this.confirmEnrollment(); })
        }.width('100%').padding(16)
      }.width(this.isSearchEnrollment() ? 'calc(100% - 34vp)' : '94%').constraintSize({ maxWidth: 560 })
        .backgroundColor(this.isSearchEnrollment() ? DemoTheme.searchSurface : '#FFFFFF')
        .borderRadius(24).clip(true)
    }.width('100%').height('100%')
  }

  private dismissEnrollmentKeyboard(): void {
    this.getUIContext().getFocusController().clearFocus();
  }

  @Builder
  private CompletionDialog() {
    Stack() {
      Column().width('100%').height('100%').backgroundColor('#99000000').onClick(() => {})
      Column({ space: 20 }) {
        Text(this.guideState).fontSize(20).fontColor(DemoTheme.contentText).width('100%')
        Text(this.resultState).fontSize(15).fontColor(DemoTheme.contentSecondary).width('100%')
        Row({ space: 12 }) {
          Button(this.currentMode === RealtimeMode.VERIFICATION ? DemoL10n.text("关闭") : DemoL10n.text("返回"))
            .layoutWeight(1).height(44).fontColor(DemoTheme.contentText).backgroundColor(Color.Transparent)
            .onClick(() => this.onExit())
          if (this.resultRetryVisible) {
            Button(this.currentMode === RealtimeMode.VERIFICATION ? DemoL10n.text("再试一次") : DemoL10n.text("重试"))
              .layoutWeight(1).height(44).backgroundColor(DemoTheme.primary).fontColor(DemoTheme.contentText)
              .onClick(() => {
                this.resultVisible = false;
                this.resultRetryVisible = false;
                if (this.cameraReady) this.startFlow();
                else this.onSurfaceReady();
              })
          }
        }.width('100%')
      }.width('86%').padding(24).borderRadius(24).backgroundColor('#FFFFFF')
    }.width('100%').height('100%')
  }

  /**
   * Rebuild in stop-old/read-settings/create-controller/start order. Recheck the Surface generation after
   * each await so a replaced Surface, page, or lens cannot reconnect an obsolete controller.
   *
   * 按“停止旧会话→读取设置→创建控制器→启动”重建；每次 await 后复核 Surface 代次，防止已替换的 Surface、页面或镜头重新接入旧控制器。
   */
  private async onSurfaceReady(): Promise<void> {
    this.surfaceAvailable = true;
    if (!this.isPageActive()) return;
    const generation: number = ++this.cameraSurfaceGeneration;
    // A replacement surface supersedes an in-flight switch on the previous controller.
    this.switchingCamera = false;
    this.cameraReady = false;
    this.cameraFailed = false;
    this.cameraError = '';
    const previous: CameraPreviewController | undefined = this.cameraController;
    this.cameraController = undefined;
    this.cancelFlow();
    this.resetRealtimeState();
    await previous?.stop();
    if (!this.visible || generation !== this.cameraSurfaceGeneration) return;
    let context: common.UIAbilityContext;
    try {
      context = this.getUIContext().getHostContext() as common.UIAbilityContext;
    } catch (error) {
      if (this.visible && generation === this.cameraSurfaceGeneration) {
        this.cameraFailed = true;
        this.cameraError = DemoL10n.text("无法取得页面上下文，请返回后重新进入");
      }
      return;
    }
    const defaultResolution: CameraAnalysisResolution = this.isSearchMode()
      ? CameraAnalysisResolution.HIGH : CameraAnalysisResolution.LOW;
    let settings: CameraDemoSettings = new CameraDemoSettings(defaultResolution);
    try {
      settings = await CameraDemoSettingsStore.load(context, defaultResolution);
    } catch (_) {
      if (this.visible && generation === this.cameraSurfaceGeneration) {
        this.resultState = DemoL10n.text("设置读取失败，已恢复默认相机参数");
      }
    }
    if (!this.visible || generation !== this.cameraSurfaceGeneration) {
      return;
    }
    this.mirrorCoordinatesCorrection = settings.mirrorCoordinates;
    // 回调只连接页面与相机，并绑定本轮 Surface 代次。
    const callbacks: CameraPreviewCallbacks = new DemoCameraCallbacks(
      (state: CameraPreviewState, frontCamera: boolean, _profile: string): void => {
        if (!this.visible || generation !== this.cameraSurfaceGeneration) {
          return;
        }
        this.cameraReady = state === CameraPreviewState.RUNNING;
        this.cameraFailed = false;
        this.frontCamera = frontCamera;
        if (this.cameraReady) {
          this.lastOpenedFrontCamera = frontCamera;
          this.previewAspect = this.cameraController?.getPreviewAspectRatio() ?? 0.75;
        }
        if (this.cameraReady && (this.resultVisible || this.captureAwaitingConfirmation)) {
          this.cameraController?.pauseAnalysis();
        }
        this.drawOverlay();
        if (this.cameraReady && !this.switchingCamera && !this.flowBusy && !this.flowActive &&
          !this.captureAwaitingConfirmation && !this.resultVisible && !this.searchSettingsVisible) {
          this.startFlow();
        }
      },
      (frame: Yuv420Frame): Promise<void> => {
        if (!this.visible || generation !== this.cameraSurfaceGeneration) return Promise.resolve();
        return this.processFrame(frame);
      },
      (_total: number): void => {},
      (message: string): void => {
        if (this.visible && generation === this.cameraSurfaceGeneration &&
          !this.resultVisible && !this.captureAwaitingConfirmation) {
          this.resultState = message;
        }
      },
      (message: string): void => {
        if (!this.visible || generation !== this.cameraSurfaceGeneration) {
          return;
        }
        this.switchingCamera = false;
        this.cameraReady = false;
        this.cameraFailed = true;
        this.cameraError = message;
        if (this.isSearchMode()) this.guideState = DemoL10n.text("连续搜索已暂停");
        if (!this.resultVisible && !this.captureAwaitingConfirmation) this.resultState = message;
        this.cancelFlow();
        this.resetRealtimeState();
      }
    );
    // Search preview and SDK input have independent frame-rate targets.
    const sessionFps: number = this.isSearchMode() ?
      SEARCH_ACTIVE_FPS :
      (this.currentMode === RealtimeMode.DETECTION ? 30 : 15);
    this.cameraController = new CameraPreviewController(context, callbacks, settings,
      sessionFps, this.isSearchMode());
    if (this.isSearchMode()) {
      this.applySearchFrameRates();
    }
    const surfaceId: string = this.xComponentController.getXComponentSurfaceId();
    this.cameraController.start(surfaceId, this.lastOpenedFrontCamera);
  }

  private onSurfaceDestroyed(): void {
    this.surfaceAvailable = false;
    this.suspendCamera();
  }

  /**
   * Invalidate library and Surface work before closing connections, cancelling flows, and stopping the
   * controller. Keep completed result/confirmation state so a foreground return does not accidentally
   * start another capture.
   *
   * 先作废库任务与 Surface 代次，再关闭连接、取消流程并停止控制器；保留已完成结果/确认状态，避免回前台时意外启动另一轮采集。
   */
  private suspendCamera(): void {
    this.libraryGeneration += 1;
    if (this.isSearchEnrollment()) this.libraryBusy = false;
    this.enrollmentDatabaseConnection?.close();
    this.enrollmentDatabaseConnection = undefined;
    this.cameraSurfaceGeneration += 1;
    this.cameraReady = false;
    this.cameraFailed = false;
    this.cancelFlow();
    this.resetRealtimeState();
    PixelMapResource.release(this.detectionPhoto);
    this.detectionPhoto = undefined;
    this.switchingCamera = false;
    if (!this.resultVisible && !this.captureAwaitingConfirmation) this.resultState = DemoL10n.text("返回前台后自动恢复");
    const controller: CameraPreviewController | undefined = this.cameraController;
    this.cameraController = undefined;
    controller?.stop();
  }

  /**
   * Switch only while this page and controller are usable. Preserve an active liveness challenge or search
   * session where supported, drain old-camera input through the controller, then resume/recreate work only
   * for the unchanged Surface generation.
   *
   * 仅在页面及控制器可用时切摄；按模式保留活体挑战或搜索会话，由控制器隔离旧镜头输入，再仅为未变更的 Surface 代次恢复/重建业务。
   */
  private async switchCamera(): Promise<void> {
    if (this.switchingCamera || this.searchSettingsVisible || !this.cameraReady || this.cameraController === undefined ||
      !this.isPageActive()) return;
    const selectedMode: RealtimeMode = this.currentMode;
    const surfaceGeneration: number = this.cameraSurfaceGeneration;
    const restartFlow: boolean = !this.resultVisible && !this.captureAwaitingConfirmation;
    const preserveRequest: boolean = selectedMode === RealtimeMode.LIVENESS && this.activeRequest !== undefined;
    const preserveSearch: boolean = this.isSearchMode() && this.activeSearchSession !== undefined;
    this.switchingCamera = true;
    this.cameraReady = false;
    if (preserveSearch) {
      // 切镜头作废旧采样，保留搜索连接供新镜头复用。
      this.cameraController.pauseAnalysis();
      this.activeSearchSession?.pause();
      this.flowActive = false;
      this.clearSearchOverlayExpiry();
      this.searchOverlayState.clear();
    } else if (!preserveRequest) this.cancelFlow();
    if (!preserveRequest) {
      this.guideState = this.modeTitle(selectedMode);
      this.resultState = DemoL10n.text("正在切换相机…");
    }
    this.resetRealtimeState();
    try {
      await this.cameraController?.switchCamera();
    } finally {
      if (this.visible && surfaceGeneration === this.cameraSurfaceGeneration) {
        this.switchingCamera = false;
        if (this.resultVisible || this.captureAwaitingConfirmation || (preserveRequest && this.flowActive)) {
          this.drawOverlay();
        } else if (restartFlow && this.cameraReady && !this.resultVisible) {
          if (preserveSearch) this.resumeSearch();
          else this.startFlow();
        } else {
          this.updateModeGuidance(selectedMode);
        }
      }
    }
  }

  /**
   * Single SDK input path for all live modes. tryProcessFrame() drops busy submissions; after awaiting,
   * both flow and Surface generations must still match before errors or detections may update the page.
   *
   * 所有实时模式共用的 SDK 输入入口；tryProcessFrame() 忙时跳帧，await 后须同时匹配业务与 Surface 代次，才能将错误或检测结果更新到页面。
   */
  private async processFrame(frame: Yuv420Frame): Promise<void> {
    const detecting = this.currentMode === RealtimeMode.DETECTION;
    const processor = this.realtimeProcessor;
    if (processor === undefined || !this.visible || this.cameraFailed || this.captureAwaitingConfirmation ||
      this.resultVisible || this.searchSettingsVisible || (!detecting && !this.flowActive)) {
      return;
    }
    const generation = this.flowGeneration;
    const surface = this.cameraSurfaceGeneration;
    const isCurrent = (): boolean =>
      this.visible && generation === this.flowGeneration && surface === this.cameraSurfaceGeneration;
    // Copy the next frame without rechecking pose. Await conversion before releasing the camera buffer.
    //
    // 按下快门后取下一帧，不再复核角度。等转换完成后再归还相机缓冲区。
    if (this.takePhoto) {
      this.takePhoto = false;
      const rgba = await frame.toRgba().catch(() => undefined);
      const photo = rgba ? await PixelMapResource.createRgba(rgba.data, rgba.width, rgba.height) : undefined;
      if (!isCurrent()) {
        await PixelMapResource.release(photo);
        return;
      }
      if (photo !== undefined) {
        PixelMapResource.release(this.detectionPhoto);
        this.detectionPhoto = photo;
      } else {
        try {
          this.getUIContext().getPromptAction().showToast({ message: DemoL10n.text("人脸抓拍失败，请重试") });
        } catch (_) {}
      }
    }
    const task = processor.tryProcessFrame(frame, detecting ? this.detectionConfig : this.flowDetectionConfig);
    if (task === undefined) return;
    let result: HiFaceResult<FaceDetectionResult>;
    try {
      result = await task;
    } catch (error) {
      if (!isCurrent()) return;
      this.resultState = DemoL10n.text("实时推理异常：{0}", [String(error)]);
      if (detecting) {
        this.failDetection(this.resultState);
        return;
      }
      this.guideState = DemoL10n.text("识别失败");
      this.resultVisible = this.isGuidedMode();
      this.resultRetryVisible = false;
      this.searchRetryVisible = this.isSearchMode();
      if (this.resultVisible) this.cameraController?.pauseAnalysis();
      this.cancelFlow();
      return;
    }
    if (!isCurrent()) return;
    if (result.isFailure()) {
      const error: HiFaceError = result.requireError();
      if (detecting) this.canTakePhoto = false;
      if (error.code !== HiFaceErrorCode.NOT_READY &&
        !(this.activeSearchSession !== undefined && error.code === HiFaceErrorCode.BUSY)) {
        hilog.error(CAMERA_LOG_DOMAIN, CAMERA_LOG_TAG,
          'Frame processing failed: code=%{public}d message=%{public}s', error.code, error.message);
        if (detecting) {
          this.failDetection(DemoErrorUi.describe(error));
          return;
        }
        if (this.activeSearchSession === undefined) {
          this.resultState = DemoErrorUi.describe(error);
        }
        if (this.activeRequest !== undefined) {
          this.cancelFlow();
        }
      }
      return;
    }
    if (detecting) {
      const detection = result.requireValue();
      // The primary face comes first. Pitch, yaw and roll must each be strictly between -20° and 20°.
      //
      // 多人时只看第一张脸（主脸）。俯仰、偏航、翻滚角的绝对值都小于 20° 才启用快门。
      const pose = detection.faces[0]?.headPose;
      this.canTakePhoto = pose !== undefined && Math.abs(pose.pitch) < 20 &&
        Math.abs(pose.yaw) < 20 && Math.abs(pose.roll) < 20;
      this.lastDetection = detection;
      this.drawOverlay();
    }
  }

  private failDetection(message: string): void {
    this.cameraController?.pauseAnalysis();
    this.lastDetection = undefined;
    this.canTakePhoto = false;
    this.takePhoto = false;
    this.drawOverlay();
    this.cameraFailed = true;
    this.cameraError = message;
  }

  private updateModeGuidance(mode: RealtimeMode): void {
    this.guideState = this.isGuidedMode() ? DemoL10n.text("平视正对摄像头") : this.modeTitle(mode);
    this.resultState = DemoL10n.text("正在准备相机…");
  }

  /**
   * Gate starts on active-page/camera readiness and absence of a running or pending flow. Dispatch the
   * selected SDK capability, reusing search when possible and preserving nonrecoverable search errors.
   *
   * 仅在页面活动、相机就绪且没有运行中/启动中的流程时放行；分派到所选 SDK 能力，尽量复用搜索，并保留不可恢复的搜索错误。
   */
  private startFlow(): void {
    if (!this.isPageActive() || this.flowBusy || this.flowActive) return;
    if (this.isSearchMode() && this.lastSearchError !== undefined &&
      !FaceSearchStatusUi.canResumeSearch(this.lastSearchError)) return;
    if (!this.cameraReady) {
      this.resultState = DemoL10n.text("请等待相机预览与分析链路就绪");
      return;
    }
    if (this.currentMode === RealtimeMode.DETECTION) {
      this.resultState = DemoL10n.text("实时检测已开启");
      return;
    }
    if (this.currentMode === RealtimeMode.CAPTURE || this.isSearchEnrollment()) {
      this.startCapture();
      return;
    }
    if (this.currentMode === RealtimeMode.VERIFICATION) {
      this.startVerification();
      return;
    }
    if (this.currentMode === RealtimeMode.LIVENESS) {
      this.startLiveness();
      return;
    }
    if (this.activeSearchSession !== undefined) {
      this.resumeSearch();
      return;
    }
    this.startSearch(this.currentMode === RealtimeMode.SEARCH_MULTI ?
      FaceSearchMode.MULTI_FACE : FaceSearchMode.SINGLE_FACE);
  }

  /**
   * Retire the previous request before enabling analysis and marking startup busy. Return the new flow
   * generation for every callback and asynchronous start belonging to this run.
   *
   * 先结束旧请求，再恢复分析并标记启动中；返回本轮业务代次，供所有回调与异步启动绑定检查。
   */
  private prepareFlowStart(): number {
    this.resultVisible = false;
    this.resultRetryVisible = false;
    this.cancelFlow();
    if (this.promptSpeech === undefined &&
      (this.currentMode === RealtimeMode.VERIFICATION || this.currentMode === RealtimeMode.LIVENESS)) {
      this.promptSpeech = new DemoPromptSpeech(DemoL10n.text("zh-CN"));
    }
    this.cameraController?.resumeAnalysis();
    this.flowBusy = true;
    return this.flowGeneration;
  }

  /**
   * Start SDK guided capture with the current mode and a fresh flow generation. A successful callback
   * stages an in-memory confirmation sample; database writes are deferred to explicit confirmation.
   *
   * 以当前模式和新业务代次启动 SDK 引导采集；成功回调仅形成内存中的待确认样本，数据库写入留到明确确认后。
   */
  private async startCapture(): Promise<void> {
    this.libraryGeneration += 1;
    this.libraryBusy = false;
    this.enrollmentError = '';
    const generation: number = this.prepareFlowStart();
    this.guideState = DemoL10n.text("准备人脸采集");
    this.resultState = DemoL10n.text("正在加载所需模型…");
    await this.awaitFlowStart(
      // Pass true to extract the face feature code from the photo and receive it in FaceFlowResult.feature.
      //
      // 第二个参数为 true 时，从照片中提取人脸特征编码，通过 FaceFlowResult.feature 返回。false 时该字段为 undefined。
      () => this.sdk.capture().startCameraCapture(
        this.createFlowListener(this.currentMode, generation), true),
      this.currentMode, generation);
  }

  /**
   * Require a selected reference feature, prepare this run's action list, and start 1:1 verification with
   * the configured silent-liveness option. Recheck mode/generation after asynchronous challenge
   * preparation.
   *
   * 要求已选择参考特征，准备本轮动作列表，并按静默活体选项启动 1:1 验证；异步准备挑战后重新核对模式与代次。
   */
  private async startVerification(): Promise<void> {
    const referenceFeature: string | undefined = this.referenceFeature;
    if (referenceFeature === undefined) {
      this.resultState = DemoL10n.text("请先完成人脸采集");
      this.resultVisible = true;
      this.resultRetryVisible = false;
      this.cameraController?.pauseAnalysis();
      return;
    }
    const generation: number = this.prepareFlowStart();
    this.guideState = DemoL10n.text("准备 1:1 验证");
    this.resultState = DemoL10n.text("正在准备活体与验证…");
    const actions: ReadonlyArray<FaceAction> | undefined = await this.prepareChallengeActions(
      FaceVerificationFlow.VERIFICATION_ACTION_COUNT, RealtimeMode.VERIFICATION, generation);
    if (actions === undefined) {
      return;
    }
    const config = FaceVerificationFlow.config(referenceFeature, actions, this.flowSilentLiveness, this.flowRecordVideo);
    await this.awaitFlowStart(
      () => this.sdk.verification().startCameraVerification(config,
        this.createFlowListener(RealtimeMode.VERIFICATION, generation)),
      RealtimeMode.VERIFICATION, generation);
  }

  /**
   * Start standalone liveness without an identity reference. Use configured actions when supplied,
   * otherwise prepare the Demo challenge, and retain the returned request only while this run is current.
   *
   * 无需身份基准地启动独立活体；提供动作配置时优先使用，否则准备 Demo 挑战，仅在本轮仍有效时接纳返回的请求句柄。
   */
  private async startLiveness(): Promise<void> {
    const generation: number = this.prepareFlowStart();
    this.guideState = DemoL10n.text("准备活体检测");
    this.resultState = DemoL10n.text("正在准备活体检测…");
    const actions: ReadonlyArray<FaceAction> | undefined = await this.prepareChallengeActions(
      FaceLivenessFlow.LIVENESS_ACTION_COUNT, RealtimeMode.LIVENESS, generation);
    if (actions === undefined) {
      return;
    }
    const config = FaceLivenessFlow.config(actions, this.flowRecordVideo);
    await this.awaitFlowStart(
      () => this.sdk.liveness().startCameraLiveness(config,
        this.createFlowListener(RealtimeMode.LIVENESS, generation)),
      RealtimeMode.LIVENESS, generation);
  }

  /** 优先恢复已有会话，保留模型和数据库；相机就绪由平台控制器负责。 */
  private resumeSearch(): void {
    if (!this.isPageActive() || !this.cameraReady || this.flowBusy) return;
    if (this.lastSearchError !== undefined && !FaceSearchStatusUi.canResumeSearch(this.lastSearchError)) return;
    this.lastSearchError = undefined;
    if (this.activeSearchSession === undefined) {
      this.startFlow();
      return;
    }
    this.searchRetryVisible = false;
    this.searchOverlayState.clear();
    this.detectedPeople = 0;
    this.searchedPeople = 0;
    this.guideState = DemoL10n.text("正在准备");
    this.resultState = DemoL10n.text("准备完成后自动开始");
    this.activeSearchSession.resume();
    this.flowActive = true;
    this.cameraController?.resumeAnalysis();
    this.drawOverlay();
  }

  /**
   * Serialize search startup across pages and retain only a session matching the current mode/generation.
   * Close a successful handle returned to a stale page, rather than leaving native search resources
   * orphaned.
   *
   * 跨页面串行启动搜索，仅接纳匹配当前模式/代次的会话；已过期页面收到成功句柄时立即关闭，避免遗留原生搜索资源。
   */
  private async startSearch(mode: FaceSearchMode): Promise<void> {
    this.cancelFlow();
    const generation: number = this.flowGeneration;
    const realtimeMode: RealtimeMode = mode === FaceSearchMode.SINGLE_FACE ?
      RealtimeMode.SEARCH_SINGLE : RealtimeMode.SEARCH_MULTI;
    this.flowBusy = true;
    this.searchRetryVisible = false;
    this.searchSettingsVisible = false;
    this.guideState = DemoL10n.text("正在准备");
    this.resultState = DemoL10n.text("准备完成后自动开始");
    try {
      // Camera search requires the identity score to meet the configured threshold (0.80 by default).
      const config: FaceSearchSessionConfig = this.searchConfig(mode);
      const started: HiFaceResult<FaceSearchSession> | undefined = await CameraFlowStartQueue.run(
        () => this.sdk.search().startCameraSearch(config, this.createSearchListener(generation)),
        (): boolean => this.visible && generation === this.flowGeneration && this.currentMode === realtimeMode,
        (stale: HiFaceResult<FaceSearchSession>): void => { if (stale.isSuccess()) stale.requireValue().close(); });
      if (started === undefined) return;
      if (!this.visible || generation !== this.flowGeneration || this.currentMode !== realtimeMode) {
        if (started.isSuccess()) started.requireValue().close();
        return;
      }
      this.flowBusy = false;
      if (started.isFailure()) {
        this.onSearchError(started.requireError(), generation);
        return;
      }
      this.activeSearchSession = started.requireValue();
      this.flowActive = true;
      this.lastSearchError = undefined;
      this.cameraController?.resumeAnalysis();
      this.guideState = DemoL10n.text("请正对镜头");
      this.resultState = '';
    } catch (error) {
      if (this.visible && generation === this.flowGeneration && this.currentMode === realtimeMode) {
        this.flowBusy = false;
        this.flowActive = false;
        this.searchRetryVisible = true;
        this.guideState = DemoL10n.text("搜索启动失败");
        this.resultState = DemoL10n.text("启动连续搜索异常：{0}", [String(error)]);
      }
    }
  }

  /** 监听器绑定创建时的业务代次，旧会话的回调由各处理函数丢弃。 */
  private createSearchListener(generation: number): FaceSearchListener {
    return new DemoSearchListener(
      (frame: FaceSearchFrame): void => this.onSearchFrame(frame, generation),
      (progress: FaceSearchProgress): void => this.onSearchProgress(progress, generation),
      (result: FaceSearchResult): void => this.onSearchResult(result, generation),
      (error: HiFaceError): void => this.onSearchError(error, generation));
  }

  private onSearchFrame(frame: FaceSearchFrame, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) return;
    // 进度会去重，逐帧同步人脸状态，避免旧状态阻止待机计时。
    this.searchScreenPresentation.updateFacePresence(frame.faces.length > 0);
    const acceptedAt: number = this.monotonicMillis();
    const overlayChanged: boolean = this.searchOverlayState.accept(frame, acceptedAt);
    this.scheduleSearchOverlayExpiry();
    if (overlayChanged) this.drawOverlay();
  }

  private onSearchProgress(progress: FaceSearchProgress, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) return;
    this.searchScreenPresentation.updateFacePresence(progress.detectedCount > 0);
    if (this.searchRetryVisible) this.searchRetryVisible = false;
    let overlayChanged: boolean = this.searchOverlayState.setAssociationEnabled(
      this.currentMode === RealtimeMode.SEARCH_MULTI || progress.detectedCount <= 1);
    if (progress.stage === FaceSearchStage.EMPTY_GALLERY) {
      overlayChanged = this.searchOverlayState.rejectScores() || overlayChanged;
    }
    if (this.detectedPeople !== progress.detectedCount) this.detectedPeople = progress.detectedCount;
    if (this.searchedPeople !== progress.selectedCount) this.searchedPeople = progress.selectedCount;
    const title: string = FaceSearchStatusUi.progressTitle(progress, this.currentMode === RealtimeMode.SEARCH_MULTI);
    const detail: string = FaceSearchStatusUi.progressDetail(progress);
    if (this.guideState !== title) this.guideState = title;
    if (this.resultState !== detail) this.resultState = detail;
    this.scheduleSearchOverlayExpiry();
    if (overlayChanged) this.drawOverlay();
  }

  private onSearchResult(result: FaceSearchResult, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) return;
    if (this.searchRetryVisible) this.searchRetryVisible = false;
    const overlayChanged: boolean = this.searchOverlayState.complete(result, this.monotonicMillis());
    this.scheduleSearchOverlayExpiry();
    if (overlayChanged) this.drawOverlay();
  }

  private onSearchError(error: HiFaceError, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) return;
    this.lastSearchError = error;
    this.cameraController?.pauseAnalysis();
    this.searchScreenPresentation.updateFacePresence(false);
    this.flowBusy = false;
    this.flowActive = false;
    this.searchRetryVisible = FaceSearchStatusUi.canResumeSearch(error);
    this.clearSearchOverlayExpiry();
    this.searchOverlayState.clear();
    this.detectedPeople = 0;
    this.searchedPeople = 0;
    this.guideState = DemoL10n.text("连续搜索已暂停");
    this.resultState = this.searchRetryVisible || DemoErrorUi.isAccessError(error) ? DemoErrorUi.describe(error) :
      DemoL10n.text("搜索恢复失败，请检查配置并重新进入。");
    this.drawOverlay();
  }

  private async prepareChallengeActions(count: number, mode: RealtimeMode,
    generation: number): Promise<ReadonlyArray<FaceAction> | undefined> {
    if (this.flowConfigured) return this.flowActions.slice();
    try {
      const actions: ReadonlyArray<FaceAction> = await FaceChallenge.randomActions(count);
      if (!this.visible || generation !== this.flowGeneration || mode !== this.currentMode) {
        return undefined;
      }
      return actions;
    } catch (error) {
      if (this.visible && generation === this.flowGeneration && mode === this.currentMode) {
        this.flowBusy = false;
        this.flowActive = false;
        this.resultVisible = true;
        this.resultRetryVisible = true;
        this.cameraController?.pauseAnalysis();
        this.guideState = DemoL10n.text("安全挑战生成失败");
        this.resultState = DemoL10n.text("暂时无法准备活体动作，请重试");
      }
      return undefined;
    }
  }

  /**
   * Await the shared SDK-start queue and cancel any successful request returned after ownership changes.
   * Startup exceptions belong to the requesting mode/generation and must not overwrite a newer page.
   *
   * 等待共享 SDK 启动队列，所有权变化后返回的成功请求立即取消；启动异常只归属发起时的模式/代次，不能覆盖新页面。
   */
  private async awaitFlowStart(start: () => Promise<HiFaceResult<FaceRequest>>,
    mode: RealtimeMode, generation: number): Promise<void> {
    try {
      const result: HiFaceResult<FaceRequest> | undefined = await CameraFlowStartQueue.run(start,
        (): boolean => this.visible && generation === this.flowGeneration && mode === this.currentMode,
        (stale: HiFaceResult<FaceRequest>): void => { if (stale.isSuccess()) stale.requireValue().cancel(); });
      if (result !== undefined) this.acceptFlowStart(result, mode, generation);
    } catch (error) {
      if (!this.visible || generation !== this.flowGeneration || mode !== this.currentMode) {
        return;
      }
      this.flowBusy = false;
      this.flowActive = false;
      this.resultVisible = true;
      this.resultRetryVisible = false;
      this.cameraController?.pauseAnalysis();
      this.guideState = DemoL10n.text("流程启动失败");
      this.resultState = DemoL10n.text("启动流程异常：{0}", [String(error)]);
      if (this.returnFaceFlowResult(DemoFlowOutcome.ERROR)) return;
      this.drawOverlay();
    }
  }

  /**
   * Transfer a current successful request into page ownership and end the startup-busy state. A stale
   * success is cancelled; a current failure pauses analysis and reports an error through the page result
   * contract.
   *
   * 将当前成功请求交由页面持有并结束启动中状态；旧成功句柄取消，当前失败则暂停分析并经页面结果协议报告错误。
   */
  private acceptFlowStart(result: HiFaceResult<FaceRequest>,
    mode: RealtimeMode, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration || mode !== this.currentMode) {
      if (result.isSuccess()) {
        result.requireValue().cancel();
      }
      return;
    }
    this.flowBusy = false;
    if (result.isFailure()) {
      this.flowActive = false;
      const error: HiFaceError = result.requireError();
      this.resultState = DemoErrorUi.describe(error);
      this.resultRetryVisible = DemoErrorUi.isRetryable(error);
      this.resultVisible = true;
      this.cameraController?.pauseAnalysis();
      this.returnFaceFlowResult(DemoFlowOutcome.ERROR);
      return;
    }
    this.activeRequest = result.requireValue();
    this.flowActive = true;
    this.guideState = DemoL10n.text("平视正对摄像头");
    this.resultState = DemoL10n.text("流程已启动");
    this.drawOverlay();
  }

  private createFlowListener(mode: RealtimeMode, generation: number): FaceFlowListener {
    return new DemoFlowListener(
      (progress: FaceFlowProgress): void => this.onFlowProgress(mode, progress, generation),
      (result: FaceFlowResult): void => this.onFlowResult(mode, result, generation),
      (error: HiFaceError): void => this.onFlowError(error, generation));
  }

  /**
   * Map current SDK progress to guidance, speech, and a visual countdown. These timers represent the
   * configured budget; SDK/Core alone decides timeout, liveness, and verification outcomes.
   *
   * 将当前 SDK 进度映射为引导、语音和可视倒计时；计时仅展示配置预算，超时、活体和验证结论仍由 SDK/Core 决定。
   */
  private onFlowProgress(mode: RealtimeMode, progress: FaceFlowProgress,
    generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) {
      return;
    }
    const capture: boolean = mode === RealtimeMode.CAPTURE || mode === RealtimeMode.SEARCH_ENROLLMENT;
    const guidance: FaceFlowGuidance = FaceFlowUi.guidance(progress, capture);
    this.guideState = guidance.title;
    this.promptSpeech?.speak(guidance.speech);
    this.resultState = FaceFlowUi.progressDetail(capture, progress);
    if (capture && progress.stage === FaceFlowStage.HOLD_STILL) {
      this.startCountdown(CAPTURE_STABLE_COUNTDOWN_MILLIS);
    } else if (progress.stage === FaceFlowStage.FACE_FORWARD ||
      progress.stage === FaceFlowStage.FACE_NOT_FRONTAL || progress.stage === FaceFlowStage.HOLD_STILL ||
      progress.stage === FaceFlowStage.FACE_UNSTABLE) {
      this.resetCountdown();
    } else if (progress.stage === FaceFlowStage.PERFORM_ACTION || progress.action !== undefined) {
      this.startCountdown(ACTION_TIMEOUT_MILLIS * progress.stepCount);
    } else {
      this.resetCountdown();
    }
    this.drawOverlay();
  }

  /**
   * Accept only the current flow generation. Stage successful capture for confirmation, or display/return
   * the SDK liveness-verification outcome with optional scores and terminal JPEG; receiving a result does
   * not itself enroll a person.
   *
   * 仅接收当前业务代次的结果；成功采集暂存待确认，活体/验证则展示或返回 SDK 终态及可选分数、结束帧 JPEG；收到结果本身不录入人员。
   */
  private onFlowResult(mode: RealtimeMode, result: FaceFlowResult, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) {
      return;
    }
    const captured = (mode === RealtimeMode.CAPTURE || mode === RealtimeMode.SEARCH_ENROLLMENT) && result.isPassed();
    if (captured && (result.feature === undefined || result.alignedRgba === undefined)) {
      this.onFlowError(new HiFaceError(HiFaceErrorCode.PROCESSING_FAILED,
        'Guided capture returned an incomplete result'), generation);
      return;
    }
    this.activeRequest = undefined;
    this.flowBusy = false;
    this.flowActive = false;
    this.resultRetryVisible = true;
    this.cameraController?.pauseAnalysis();
    this.resetCountdown();
    this.countdownRemaining = 0;
    if (captured && result.feature !== undefined && result.alignedRgba !== undefined) {
      this.flowBusy = true;
      this.guideState = DemoL10n.text("正在准备确认预览");
      this.resultState = DemoL10n.text("正在生成预览，完成后确认录入");
      this.stageEnrollmentCandidate(result.feature, result.alignedRgba, result.alignedSide,
        this.shouldMirrorCoordinates(), ++this.captureGeneration);
    } else if (mode === RealtimeMode.VERIFICATION) {
      this.guideState = result.isPassed() ? DemoL10n.text("1:1 验证通过") : DemoL10n.text("1:1 验证未通过");
      const outcomeMessage: string = `Face ID：${this.referenceFaceId}\n${FaceFlowUi.outcomeTitle(result.outcome)}`;
      // 未完成身份比对时没有相似度，只展示 Face ID 和结果原因，不能当作 0 分展示。
      const similarity: number | undefined = result.similarity;
      this.resultState = similarity === undefined
        ? outcomeMessage
        : DemoL10n.text("{0}\n相似度：{1}", [String(outcomeMessage), String(similarity.toFixed(4))]);
      if (result.livenessScore !== undefined) this.resultState = DemoL10n.text("{0}\n静默活体分数：{1}",
        [this.resultState, result.livenessScore.toFixed(4)]);
      this.resultVisible = true;
    } else if (mode === RealtimeMode.LIVENESS) {
      this.guideState = DemoL10n.text("活体检测");
      const outcomeMessage: string = result.isPassed()
        ? DemoL10n.text("活体检测通过")
        : DemoL10n.text("活体检测未通过：{0}", [String(FaceFlowUi.outcomeTitle(result.outcome))]);
      // 通过或检测到非真人时已产生分数；动作超时、丢脸等提前结束时只展示结果原因。
      // undefined 表示未产生静默活体分数，不能当作 0 分展示。
      const livenessScore: number | undefined = result.livenessScore;
      this.resultState = livenessScore === undefined
        ? outcomeMessage
        : DemoL10n.text("{0}\n静默活体分数：{1}", [String(outcomeMessage), String(livenessScore.toFixed(4))]);
      this.resultVisible = true;
    } else {
      this.guideState = FaceFlowUi.outcomeTitle(result.outcome);
      this.resultState = DemoL10n.text("未采集到合格人脸，请重试");
      this.resultVisible = true;
    }
    if (this.returnFaceFlowResult(result.isPassed() ? DemoFlowOutcome.PASSED : DemoFlowOutcome.REJECTED,
      result.frameJpeg, this.flowRecordVideo ? result.videoMP4 : undefined)) return;
    this.promptSpeech?.stop();
    this.drawOverlay();
  }

  /**
   * Validate the user-entered Face ID and commit the displayed sample to the chosen reference/search path.
   * Keep the busy guard during saving and update confirmation UI only if the same capture is still
   * current.
   *
   * 校验用户输入的 Face ID，将当前展示样本提交到对应参考/搜索保存路径；保存期间保持忙状态，仅在同一采集仍有效时更新确认 UI。
   */
  private async confirmEnrollment(): Promise<void> {
    const feature: string | undefined = this.pendingReferenceFeature;
    if (feature === undefined || !this.captureAwaitingConfirmation || this.libraryBusy) return;
    const faceId: string = this.cameraEnrollmentFaceId.trim();
    if (faceId.length === 0) {
      this.enrollmentError = DemoL10n.text("请输入 Face ID");
      return;
    }
    if (this.isSearchEnrollment()) {
      this.enrollReferenceFeature();
      return;
    }
    const captureGeneration: number = this.captureGeneration;
    this.libraryBusy = true;
    this.enrollmentError = DemoL10n.text("正在保存 1:1 基准…");
    const photo: FacePhoto | undefined = FacePhotoStore.capture(this.capturedFace);
    try {
      const saved: boolean = await this.onReferenceConfirmed(faceId, feature, photo);
      if (!this.visible || captureGeneration !== this.captureGeneration) return;
      if (!saved) {
        this.enrollmentError = DemoL10n.text("Face ID 与特征安全保存失败，请重试");
      } else if (this.albumCandidate !== undefined || this.isPageActive()) {
        this.onExit();
      } else {
        // 已确认的安全写入自然完成；后台不触发导航，恢复后展示保存结果。
        this.captureAwaitingConfirmation = false;
        this.pendingReferenceFeature = undefined;
        this.resultVisible = true;
        this.resultRetryVisible = false;
        this.guideState = DemoL10n.text("人脸已保存");
        this.resultState = `Face ID：${faceId}`;
        await this.releaseCapturedFace();
      }
    } catch (_) {
      if (this.visible && captureGeneration === this.captureGeneration) {
        this.enrollmentError = DemoL10n.text("Face ID 与特征安全保存失败，请重试");
      }
    } finally {
      if (photo !== undefined) new Uint8Array(photo.rgba).fill(0);
      if (this.visible && captureGeneration === this.captureGeneration) this.libraryBusy = false;
    }
  }

  private async retryCapture(): Promise<void> {
    if (this.libraryBusy) return;
    this.captureAwaitingConfirmation = false;
    this.pendingReferenceFeature = undefined;
    this.enrollmentError = '';
    this.resultVisible = false;
    const generation: number = this.flowGeneration;
    await this.releaseCapturedFace();
    if (!this.visible || generation !== this.flowGeneration) return;
    if (this.albumCandidate !== undefined) { this.onPickAnother(); return; }
    if (this.cameraReady) this.startFlow();
    else if (this.surfaceAvailable) this.onSurfaceReady();
  }

  private async enrollReferenceFeature(): Promise<void> {
    const feature: string | undefined = this.pendingReferenceFeature;
    const faceId: string = this.cameraEnrollmentFaceId.trim();
    if (feature === undefined || faceId.length === 0 || this.libraryBusy) return;
    const group: string = this.cameraEnrollmentGroup.trim();
    const generation: number = ++this.libraryGeneration;
    this.libraryBusy = true;
    this.enrollmentError = DemoL10n.text("正在保存…");
    let photo: FacePhoto | undefined;
    try {
      const database: FaceSearchDatabase | undefined = await this.enrollmentDatabase(generation);
      if (database === undefined || !this.isCurrentLibraryTask(generation)) return;
      photo = FacePhotoStore.capture(this.capturedFace);
      const context: common.UIAbilityContext = this.getUIContext().getHostContext() as common.UIAbilityContext;
      const saved: HiFaceResult<boolean> = await database.saveFeature(faceId, feature, Date.now(), '', group);
      if (saved.isSuccess()) await FacePhotoStore.save(context, faceId, photo);
      if (!this.isCurrentLibraryTask(generation)) return;
      if (saved.isSuccess()) {
        try { this.getUIContext().getPromptAction().showToast({ message: DemoL10n.text("已录入 {0}", [String(faceId)]) }); } catch (_) {}
        this.libraryBusy = false;
        this.cameraEnrollmentFaceId = '';
        this.cameraEnrollmentGroup = '';
        this.captureAwaitingConfirmation = false;
        this.pendingReferenceFeature = undefined;
        await this.releaseCapturedFace();
        if (this.isCurrentLibraryTask(generation)) this.onExit();
      } else {
        this.enrollmentError = DemoL10n.text("保存失败：{0}", [String(DemoErrorUi.describe(saved.requireError()))]);
      }
    } catch (error) {
      if (this.isCurrentLibraryTask(generation)) this.enrollmentError = DemoL10n.text("保存失败：{0}", [String(error)]);
    } finally {
      if (photo !== undefined) new Uint8Array(photo.rgba).fill(0);
      if (this.isCurrentLibraryTask(generation)) this.libraryBusy = false;
    }
  }

  private async enrollmentDatabase(generation: number): Promise<FaceSearchDatabase | undefined> {
    if (this.enrollmentDatabaseConnection !== undefined) return this.enrollmentDatabaseConnection;
    try {
      const context: common.UIAbilityContext =
        this.getUIContext().getHostContext() as common.UIAbilityContext;
      const opened: HiFaceResult<FaceSearchDatabase> = await HiFaceSdk.openSearchDatabase(context);
      if (!this.isCurrentLibraryTask(generation)) {
        if (opened.isSuccess()) opened.requireValue().close();
        return undefined;
      }
      if (opened.isFailure()) {
        this.enrollmentError = DemoL10n.text("打开失败：{0}", [String(DemoErrorUi.describe(opened.requireError()))]);
        return undefined;
      }
      this.enrollmentDatabaseConnection = opened.requireValue();
      return this.enrollmentDatabaseConnection;
    } catch (error) {
      if (this.isCurrentLibraryTask(generation)) this.enrollmentError = DemoL10n.text("打开失败：{0}", [String(error)]);
      return undefined;
    }
  }

  private isCurrentLibraryTask(generation: number): boolean {
    return this.isPageActive() &&
      generation === this.libraryGeneration;
  }

  private onFlowError(error: HiFaceError, generation: number): void {
    if (!this.visible || generation !== this.flowGeneration) {
      return;
    }
    this.promptSpeech?.stop();
    this.activeRequest = undefined;
    this.flowBusy = false;
    this.flowActive = false;
    this.resetCountdown();
    if (this.currentMode === RealtimeMode.CAPTURE &&
      DemoErrorUi.shouldRestartCapture(error) && this.cameraReady) {
      try { this.getUIContext().getPromptAction().showToast({ message: DemoErrorUi.describe(error) }); } catch (_) {}
      this.guideState = DemoL10n.text("正在恢复人脸采集");
      this.resultState = DemoL10n.text("偶发处理失败，已自动开始下一次采集");
      this.resultVisible = false;
      this.resultRetryVisible = false;
      this.startCapture();
      return;
    }
    this.resultVisible = true;
    this.resultRetryVisible = DemoErrorUi.isRetryable(error);
    this.cameraController?.pauseAnalysis();
    this.guideState = DemoL10n.text("流程执行失败");
    this.resultState = DemoErrorUi.describe(error);
    if (this.returnFaceFlowResult(DemoFlowOutcome.ERROR)) return;
    this.drawOverlay();
  }

  /**
   * Return configured liveness/verification results to the parent menu, including errors. Forward the
   * optional media before parent navigation cleans up this page; false means this page uses its
   * local result UI instead.
   *
   * 将已配置的活体/验证结果（含错误）返回父级主页，在父级导航清理前交付可选媒体；返回 false 表示改由本页结果 UI 展示。
   */
  private returnFaceFlowResult(outcome: DemoFlowOutcome, frameJpeg?: ArrayBuffer, videoMP4?: ArrayBuffer): boolean {
    if (!this.flowConfigured || (this.currentMode !== RealtimeMode.VERIFICATION &&
      this.currentMode !== RealtimeMode.LIVENESS)) return false;
    this.resultVisible = false;
    if ((outcome === DemoFlowOutcome.PASSED || outcome === DemoFlowOutcome.REJECTED) && this.isPageActive()) {
      this.promptSpeech?.finish();
      this.promptSpeech = undefined;
    }
    this.onFaceFlowResult(this.resultState, outcome, frameJpeg, videoMP4);
    return true;
  }

  /**
   * Advance the flow generation before cancelling requests/closing search and clearing countdown/overlay
   * state. This is the full teardown path; temporary search pauses use the retained-session path instead.
   *
   * 先推进业务代次，再取消请求、关闭搜索并清理倒计时/叠加状态；这是完整结束路径，临时暂停搜索使用保留会话的恢复路径。
   */
  private cancelFlow(): void {
    this.promptSpeech?.stop();
    this.resetCountdown();
    this.clearSearchOverlayExpiry();
    this.flowGeneration += 1;
    this.activeRequest?.cancel();
    this.activeRequest = undefined;
    this.activeSearchSession?.close();
    this.activeSearchSession = undefined;
    this.searchPausedForSettings = false;
    this.flowBusy = false;
    this.flowActive = false;
    this.searchOverlayState.clear();
  }

  /**
   * Decode an owned confirmation PixelMap and recheck both flow and capture generations after await.
   * Release obsolete/newly replaced maps explicitly; a failed new preview may leave the previous staged
   * candidate available.
   *
   * 解码独立持有的确认 PixelMap，await 后复核业务与采集代次；显式释放过期或被替换的图，新预览失败时可保留上一份待确认候选。
   */
  private async stageEnrollmentCandidate(feature: string, rgba: ArrayBuffer, side: number,
    mirrored: boolean, captureGeneration: number): Promise<void> {
    const flowGeneration = this.flowGeneration;
    const pixelMap = await PixelMapResource.createRgba(rgba, side, side);
    if (!this.visible || flowGeneration !== this.flowGeneration ||
      captureGeneration !== this.captureGeneration) {
      await PixelMapResource.release(pixelMap);
      return;
    }
    this.flowBusy = false;
    if (pixelMap === undefined) {
      if (this.albumCandidate !== undefined) { this.onExit(DemoL10n.text("录入预览生成失败")); return; }
      this.resultVisible = !this.captureAwaitingConfirmation;
      this.guideState = DemoL10n.text("录入预览生成失败");
      this.resultState = this.captureAwaitingConfirmation ? DemoL10n.text("已保留原样本，可确认或重试") :
        DemoL10n.text("未保存本次样本，请重新录入");
      return;
    }
    const previous: image.PixelMap | undefined = this.capturedFace;
    this.capturedFace = pixelMap;
    this.capturedFaceMirrored = mirrored;
    this.pendingReferenceFeature = feature;
    this.captureAwaitingConfirmation = true;
    this.guideState = DemoL10n.text("请确认录入样本");
    this.resultState = DemoL10n.text("预览 {0}×{1}；确认后替换基准", [String(side), String(side)]);
    await PixelMapResource.release(previous);
  }

  // Invalidate previews still being decoded before releasing the displayed PixelMap.
  private async releaseCapturedFace(): Promise<void> {
    this.captureGeneration += 1;
    const pixelMap: image.PixelMap | undefined = this.capturedFace;
    this.capturedFace = undefined;
    await PixelMapResource.release(pixelMap);
  }

  private resetRealtimeState(): void {
    this.lastDetection = undefined;
    this.canTakePhoto = false;
    this.takePhoto = false;
    this.detectedPeople = 0;
    if (this.isSearchMode()) this.searchScreenPresentation.updateFacePresence(false);
    this.searchedPeople = 0;
    this.realtimeProcessor?.resetStatistics();
    this.drawOverlay();
  }

  private modeTitle(mode: RealtimeMode): string {
    if (mode === RealtimeMode.CAPTURE || mode === RealtimeMode.SEARCH_ENROLLMENT) {
      return DemoL10n.text("人脸采集");
    }
    if (mode === RealtimeMode.VERIFICATION) {
      return DemoL10n.text("1:1 人脸验证");
    }
    if (mode === RealtimeMode.LIVENESS) {
      return DemoL10n.text("活体检测");
    }
    if (mode === RealtimeMode.SEARCH_SINGLE) {
      return DemoL10n.text("1:N 人脸搜索");
    }
    if (mode === RealtimeMode.SEARCH_MULTI) {
      return DemoL10n.text("M:N 人脸搜索");
    }
    return DemoL10n.text("实时检测");
  }

  private isSearchMode(): boolean {
    return this.currentMode === RealtimeMode.SEARCH_SINGLE ||
      this.currentMode === RealtimeMode.SEARCH_MULTI;
  }

  private setSearchCameraIdle(idle: boolean): void {
    if (!this.isSearchMode() || this.searchCameraIdle === idle) return;
    this.searchCameraIdle = idle;
    this.applySearchFrameRates();
  }

  private applySearchFrameRates(): void {
    const idle = this.searchCameraIdle;
    this.cameraController?.setSessionFrameRate(
      idle ? SEARCH_IDLE_FPS : SEARCH_ACTIVE_FPS, idle ? SEARCH_IDLE_ANALYSIS_FPS : SEARCH_ACTIVE_ANALYSIS_FPS);
  }

  private searchConfig(mode: FaceSearchMode): FaceSearchSessionConfig {
    const config: FaceSearchSessionConfig = this.searchConfiguration;
    if (config.mode === mode) return config;
    // 切模式时复用其余配置；C ABI float 的上边界需夹回构造器的有效输入范围。
    return new FaceSearchSessionConfig(mode, config.group, config.tag,
      mode === FaceSearchMode.SINGLE_FACE && config.needsLiveness,
      Math.min(0.85, Math.max(0.75, config.threshold)), config.searchIntervalMillis,
      config.searchTimeoutMillis, config.maxFacesPerFrame, config.rgbLivenessThreshold, config.returnFrameJpeg);
  }

  private openSearchSettings(): void {
    if (this.searchSettingsVisible || this.switchingCamera || this.flowBusy) return;
    const session: FaceSearchSession | undefined = this.activeSearchSession;
    if (session !== undefined) {
      session.pause();
      this.searchPausedForSettings = true;
    }
    this.searchSettingsVisible = true;
  }

  private cancelSearchSettings(): void {
    this.searchSettingsVisible = false;
    if (this.searchPausedForSettings && this.activeSearchSession !== undefined) {
      this.resumeSearch();
      this.searchPausedForSettings = false;
    } else if (this.cameraReady && !this.flowBusy && !this.flowActive) {
      // 后台会关闭旧会话，返回后取消草稿也需恢复搜索。
      this.startFlow();
    }
  }

  private commitSearchSettings(config: FaceSearchSessionConfig): void {
    if (FaceSearchStatusUi.shouldRetryWithoutLiveness(this.lastSearchError, this.searchConfiguration, config)) {
      this.lastSearchError = undefined;
    }
    const mode: RealtimeMode = config.mode === FaceSearchMode.SINGLE_FACE ?
      RealtimeMode.SEARCH_SINGLE : RealtimeMode.SEARCH_MULTI;
    const modeChanged: boolean = this.currentMode !== mode;
    if (modeChanged) {
      this.cancelFlow();
      this.currentMode = mode;
    }
    this.searchConfiguration = config;
    this.onSearchConfigChanged(config);
    this.searchSettingsVisible = false;
    this.searchRetryVisible = false;
    if (modeChanged) {
      if (this.lastSearchError !== undefined && !FaceSearchStatusUi.canResumeSearch(this.lastSearchError)) {
        this.onSearchError(this.lastSearchError, this.flowGeneration);
      } else {
        this.updateModeGuidance(this.currentMode);
        this.drawOverlay();
        if (this.cameraReady) this.startFlow();
      }
      return;
    }
    this.applySearchSettings();
    this.searchPausedForSettings = false;
  }

  private applySearchSettings(): void {
    const session: FaceSearchSession | undefined = this.activeSearchSession;
    if (session === undefined) {
      if (this.lastSearchError !== undefined && !FaceSearchStatusUi.canResumeSearch(this.lastSearchError)) {
        this.onSearchError(this.lastSearchError, this.flowGeneration);
      } else if (this.cameraReady) this.resumeSearch();
      return;
    }
    try {
      const mode: FaceSearchMode = this.currentMode === RealtimeMode.SEARCH_MULTI ?
        FaceSearchMode.MULTI_FACE : FaceSearchMode.SINGLE_FACE;
      session.setConfig(this.searchConfig(mode));
      // 暂停时 setConfig 只保存配置，需要显式恢复有效会话。
      if (this.lastSearchError !== undefined && !FaceSearchStatusUi.canResumeSearch(this.lastSearchError)) {
        this.onSearchError(this.lastSearchError, this.flowGeneration);
        return;
      }
      this.resumeSearch();
    } catch (error) {
      this.searchRetryVisible = true;
      this.guideState = DemoL10n.text("搜索设置应用失败");
      this.resultState = DemoL10n.text("请重试搜索");
    }
  }

  private statusColor(): string {
    return this.searchRetryVisible || this.lastSearchError !== undefined ? DemoTheme.searchError : DemoTheme.searchAccent;
  }

  private isGuidedMode(): boolean {
    return this.currentMode === RealtimeMode.CAPTURE || this.isSearchEnrollment() ||
      this.currentMode === RealtimeMode.VERIFICATION || this.currentMode === RealtimeMode.LIVENESS;
  }

  private isSearchEnrollment(): boolean {
    return this.currentMode === RealtimeMode.SEARCH_ENROLLMENT;
  }

  private dialogText(): string { return this.isSearchEnrollment() ? DemoTheme.textOnDark : DemoTheme.contentText; }
  private dialogField(): string { return this.isSearchEnrollment() ? '#243247' : '#F1EEF3'; }

  private previewSurfaceSize(): SizeOptions {
    if (this.previewWidth <= 0 || this.previewHeight <= 0) return { width: '100%', height: '100%' };
    const bounds = this.previewBounds();
    return { width: bounds.width, height: bounds.height };
  }

  private previewBounds(): CameraPreviewBounds {
    if (this.isGuidedMode()) {
      return CameraPreviewLayout.guidedBounds(this.previewAspect,
        Math.max(1, this.previewWidth), Math.max(1, this.previewHeight));
    }
    return CameraPreviewLayout.centeredBounds(this.previewAspect,
      Math.max(1, this.previewWidth - 24), Math.max(1, this.previewHeight - 16));
  }

  private previewVerticalOffset(): number {
    if (!this.isGuidedMode() || this.previewWidth <= 0 || this.previewHeight <= 0) return 0;
    return CameraPreviewLayout.guideBounds(this.previewWidth, this.previewHeight).centerY - this.previewHeight / 2;
  }

  private searchOptions(): string {
    return this.currentMode === RealtimeMode.SEARCH_MULTI ? DemoL10n.text("M:N · 不检测姿态与活体") :
      DemoL10n.text("1:N · 活体{0}", [String(this.searchConfiguration.needsLiveness ? DemoL10n.text("已开启") : DemoL10n.text("未开启"))]);
  }

  // Animate one action-sequence budget without restarting it for repeated progress callbacks.
  private startCountdown(duration: number): void {
    if (this.countdownStart > 0 || duration <= 0) return;
    this.countdownStart = this.monotonicMillis();
    this.countdownDuration = duration;
    this.countdownTimer = setInterval(() => {
      this.countdownRemaining = Math.max(0, 1 -
        (this.monotonicMillis() - this.countdownStart) / this.countdownDuration);
      this.drawOverlay();
      if (this.countdownRemaining <= 0) {
        clearInterval(this.countdownTimer);
        this.countdownTimer = -1;
      }
    }, 33);
  }

  private resetCountdown(): void {
    if (this.countdownTimer >= 0) clearInterval(this.countdownTimer);
    this.countdownTimer = -1;
    this.countdownStart = 0;
    this.countdownRemaining = 1;
  }

  private scheduleSearchOverlayExpiry(): void {
    const deadline: number = this.visible && this.isSearchMode() ?
      this.searchOverlayState.expiresAt() : 0;
    if (!this.searchOverlayExpirySchedule.replace(deadline)) return;
    if (this.searchOverlayExpiryTimer >= 0) clearTimeout(this.searchOverlayExpiryTimer);
    this.searchOverlayExpiryTimer = -1;
    if (deadline <= 0) return;
    const flowGeneration: number = this.flowGeneration;
    const surfaceGeneration: number = this.cameraSurfaceGeneration;
    this.searchOverlayExpiryTimer = setTimeout(() => {
      if (!this.visible || !this.isSearchMode() || flowGeneration !== this.flowGeneration ||
        surfaceGeneration !== this.cameraSurfaceGeneration) return;
      this.searchOverlayExpiryTimer = -1;
      this.searchOverlayExpirySchedule.clear();
      if (this.searchOverlayState.expire(this.monotonicMillis())) this.drawOverlay();
      this.scheduleSearchOverlayExpiry();
    }, Math.max(1, deadline - this.monotonicMillis()));
  }

  private clearSearchOverlayExpiry(): void {
    if (this.searchOverlayExpiryTimer >= 0) clearTimeout(this.searchOverlayExpiryTimer);
    this.searchOverlayExpiryTimer = -1;
    this.searchOverlayExpirySchedule.clear();
  }

  /**
   * Coalesce SDK callbacks into one repaint. Format result text only when that repaint consumes the
   * latest state, so preview/progress/result callbacks do not repeat UI work in the same display frame.
   *
   * 将 SDK 回调合并为一次绘制；仅在绘制消费最新状态时生成文案，避免预览/进度/结果回调在同一显示帧内重复更新 UI。
   */
  private drawOverlay(): void {
    if (!this.visible || this.overlayFramePending) return;
    this.overlayFramePending = true;
    try {
      this.getUIContext().postFrameCallback(this.overlayFrameCallback);
    } catch (_) {
      this.overlayFramePending = false;
      this.drawOverlayFrame();
    }
  }

  private drawOverlayFrame(): void {
    this.overlayFramePending = false;
    if (!this.visible) return;
    const searching: boolean = this.isSearchMode();
    const now: number = this.monotonicMillis();
    // Expiry and result text must use the same paint time, including delayed UI frames.
    //
    // 到期判断与结果文案使用同一绘制时刻，UI 帧延迟时也同步清除过期身份与评分。
    if (searching) {
      this.searchOverlayState.expire(now);
      const live: boolean = this.currentMode !== RealtimeMode.SEARCH_MULTI && this.searchConfiguration.needsLiveness;
      if (this.searchOverlayState.consumeResultChange(live)) {
        const resultText: string = this.searchOverlayState.resultText();
        const caption: string = this.searchOverlayState.bestScoreCaption(live);
        if (this.searchResultText !== resultText) this.searchResultText = resultText;
        if (this.searchMatchCaption !== caption) this.searchMatchCaption = caption;
      }
    } else {
      if (this.searchResultText.length > 0) this.searchResultText = '';
      if (this.searchMatchCaption.length > 0) this.searchMatchCaption = '';
    }
    if (this.previewWidth <= 0 || this.previewHeight <= 0) return;
    const context: CanvasRenderingContext2D = this.canvasContext;
    if (this.isGuidedMode()) {
      context.clearRect(0, 0, this.previewWidth, this.previewHeight);
      FaceCaptureOverlay.draw(context, this.previewWidth, this.previewHeight, this.guideState, this.countdownRemaining);
      return;
    }
    const bounds = this.previewBounds();
    const width = bounds.width;
    const height = bounds.height;
    context.clearRect(0, 0, width, height);
    if (this.currentMode === RealtimeMode.DETECTION) {
      const detection: FaceDetectionResult | undefined = this.lastDetection;
      if (detection === undefined || detection.imageWidth <= 0 || detection.imageHeight <= 0) return;
      FaceDetectionOverlay.draw(context, detection, width, height, this.shouldMirrorCoordinates());
    } else if (searching) {
      FaceSearchOverlay.draw(context, this.searchOverlayState, width, height,
        this.shouldMirrorCoordinates());
    }
  }

  private shouldMirrorCoordinates(): boolean {
    return this.frontCamera !== this.mirrorCoordinatesCorrection;
  }

  private monotonicMillis(): number {
    return systemDateTime.getUptime(systemDateTime.TimeType.STARTUP);
  }
}
