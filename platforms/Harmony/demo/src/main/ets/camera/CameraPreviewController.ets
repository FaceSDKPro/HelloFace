import { DemoL10n } from '../ui/DemoL10n';
import { abilityAccessCtrl, common, Permissions } from '@kit.AbilityKit';
import { display } from '@kit.ArkUI';
import { BusinessError, systemDateTime } from '@kit.BasicServicesKit';
import { camera } from '@kit.CameraKit';
import { image } from '@kit.ImageKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { DEBUG } from 'BuildProfile';
import { Yuv420Frame } from 'hiface';
import { CameraFrameAdapter } from './CameraFrameAdapter';
import { CameraFrameRatePolicy, CameraFrameRateRange } from './CameraFrameRatePolicy';
import { CameraDemoSettings } from './CameraDemoSettings';
import { CameraProfileSelector } from './CameraProfileSelector';
import { CameraPreviewCallbacks, CameraPreviewState } from './CameraPreviewCallbacks';

const CAMERA_PERMISSION: Permissions = 'ohos.permission.CAMERA';
const RECEIVER_CAPACITY: number = 3;
const FRAME_CLOCK_TOLERANCE_MILLIS: number = 2;

/**
 * Supported zoom limits for one camera.
 *
 * 单个相机支持的最小/最大倍率。
 */
export interface CameraZoomRange {
  min: number;
  max: number;
}

// Keep both probes so switching the default lens does not reopen either camera.
export class CameraZoomRanges {
  readonly front: CameraZoomRange | undefined;
  readonly back: CameraZoomRange | undefined;

  constructor(front: CameraZoomRange | undefined, back: CameraZoomRange | undefined) {
    this.front = front;
    this.back = back;
  }

  forLens(prefersBackCamera: boolean): CameraZoomRange | undefined {
    return prefersBackCamera ? (this.back ?? this.front) : (this.front ?? this.back);
  }
}

/**
 * Host CameraKit adapter owning the camera session, Surface outputs, and ImageReceiver. Copy YUV input for
 * the SDK consumer, keep at most one read/consumer in flight plus the newest pending frame, and drain them
 * before hardware release.
 *
 * Hardware lifecycle is serialized across controller instances. This layer owns
 * permission/orientation/cadence handling; SDK/Core owns face decisions. The camera must produce clear
 * images; face search recommends a wide dynamic range above 105 dB.
 *
 * 宿主 CameraKit 适配层，持有相机会话、Surface 输出和 ImageReceiver；复制 YUV 供 SDK 消费，最多一份读取/消费任务及最新待处理帧，释放硬件前先排空。
 *
 * 控制器实例之间串行启停硬件；本层负责权限、方向和送帧节奏，人脸判定由 SDK/Core 负责。相机须清晰成像，人脸搜索建议宽动态大于 105 dB。
 */
export class CameraPreviewController {
  private readonly context: common.UIAbilityContext;
  private readonly callbacks: CameraPreviewCallbacks;
  private readonly settings: CameraDemoSettings;
  private readonly limitDisplayFrameRate: boolean;
  // 构造值是活跃上限；搜索待机预览可降至 10 FPS，分析独立降至 5 FPS。
  private readonly sessionFrameRate: number;
  private targetSessionFrameRate: number;
  private targetAnalysisFrameRate: number;
  private analysisOutputRateLimited: boolean = false;
  // Target cadence in uptime milliseconds; preserve its phase when camera outputs share another rate.
  //
  // 单调毫秒目标节奏；双路输出共享其他帧率时仍保留调度相位。
  private applicationFrameInterval: number = 0;
  private cameraDevice: camera.CameraDevice | undefined = undefined;
  private cameraInput: camera.CameraInput | undefined = undefined;
  private session: camera.VideoSession | undefined = undefined;
  private displayOutput: camera.PreviewOutput | undefined = undefined;
  private analysisOutput: camera.PreviewOutput | undefined = undefined;
  private receiver: image.ImageReceiver | undefined = undefined;
  private surfaceId: string = '';
  private active: boolean = false;
  private frontCamera: boolean = true;
  private previewAspect: number = 0.75;
  private rotationDegrees: number = 0;
  // Invalidate old camera callbacks on restart and stop.
  private generation: number = 0;
  // A pause invalidates the frame being read even if analysis resumes before the copy finishes.
  private analysisGeneration: number = 0;
  // Reading/copying a camera image and consuming its copied frame have separate completion tasks.
  private frameTask: Promise<void> | undefined = undefined;
  private consumerTask: Promise<void> | undefined = undefined;
  // Keep only the newest copied frame while the previous SDK submission is still running.
  private pendingFrame: Yuv420Frame | undefined = undefined;
  // Serialize hardware startup/teardown across controller instances that share the same camera.
  private static lifecycleTask: Promise<void> = Promise.resolve();
  private droppedFrames: number = 0;
  private consecutiveFrameErrors: number = 0;
  private frameWatchdog: number = -1;
  // Uptime milliseconds for camera-stall detection and the next independent analysis deadline.
  private lastFrameAt: number = 0;
  private nextAnalysisFrameAt: number = -1;
  private analysisPaused: boolean = false;
  private frameTimingSamples: number = 0;

  getPreviewAspectRatio(): number { return this.previewAspect; }

  // 每次规格尝试独立绑定事件。off() 前已排队的回调也必须失效。
  private attempt: number = 0;
  private startupError: string | undefined = undefined;
  private inputErrorCallback: ((error: BusinessError) => void) | undefined = undefined;
  private sessionErrorCallback: ((error: BusinessError) => void) | undefined = undefined;
  private previewErrorCallback: ((error: BusinessError) => void) | undefined = undefined;
  private arrivalCallback: (() => void) | undefined = undefined;

  private handleArrival(): void {
    if (!this.active) return;
    if (this.frameTask !== undefined) {
      // 回调重叠时等待下一次真实到帧事件，避免重复读取同一批通知。
      this.recordDroppedFrame();
      return;
    }
    const task: Promise<void> = this.consumeLatestFrame(this.generation);
    this.frameTask = task;
    const finish: () => void = (): void => {
      if (this.frameTask === task) this.frameTask = undefined;
    };
    task.then(finish, finish);
  }

  constructor(context: common.UIAbilityContext, callbacks: CameraPreviewCallbacks,
    settings: CameraDemoSettings = new CameraDemoSettings(), sessionFrameRate: number = 30,
    limitDisplayFrameRate: boolean = false) {
    if (!Number.isInteger(sessionFrameRate) || sessionFrameRate <= 0) {
      throw new Error('Session frame rate must be a positive integer');
    }
    this.context = context;
    this.callbacks = callbacks;
    this.settings = settings;
    this.sessionFrameRate = sessionFrameRate;
    this.targetSessionFrameRate = sessionFrameRate;
    this.targetAnalysisFrameRate = sessionFrameRate;
    this.limitDisplayFrameRate = limitDisplayFrameRate;
  }

  /**
   * Advance the camera generation and enqueue startup behind prior controller lifecycle work. The supplied
   * Surface must remain valid; permission/startup callbacks check their generation before becoming active.
   *
   * 推进相机代次，并将启动排在前一控制器生命周期任务之后；传入 Surface 须保持有效，权限/启动回调核对代次后才可进入活动状态。
   */
  async start(surfaceId: string, preferFrontCamera: boolean | undefined = undefined): Promise<void> {
    const startWithFront: boolean = preferFrontCamera ?? !this.settings.prefersBackCamera;
    const token: number = ++this.generation;
    this.active = false;
    // 串行完成上一轮启动/释放，避免 open() 尚未完成就 close()，或旧启动覆盖新资源。
    const task: Promise<void> = CameraPreviewController.lifecycleTask.then(async (): Promise<void> => {
      await this.stopInternal();
      if (token === this.generation) {
        await this.startInternal(surfaceId, startWithFront, token);
      }
    });
    CameraPreviewController.lifecycleTask = task.catch(() => {});
    await task;
  }

  private async startInternal(surfaceId: string, preferFrontCamera: boolean,
    token: number): Promise<void> {
    if (surfaceId.length === 0) {
      this.callbacks.onCameraError(DemoL10n.text("预览 Surface 尚未就绪"));
      return;
    }
    this.surfaceId = surfaceId;
    this.frontCamera = preferFrontCamera;
    this.callbacks.onCameraState(CameraPreviewState.REQUESTING_PERMISSION, this.frontCamera, '');
    try {
      if (!await this.requestPermission() || token !== this.generation) {
        if (token === this.generation) {
          this.callbacks.onCameraError(DemoL10n.text("需要相机权限才能运行实时人脸 Demo"));
        }
        return;
      }
      this.callbacks.onCameraState(CameraPreviewState.OPENING, this.frontCamera, '');
      const manager: camera.CameraManager = camera.getCameraManager(this.context);
      const device: camera.CameraDevice = this.selectCamera(
        manager.getSupportedCameras(), preferFrontCamera);
      this.frontCamera = device.cameraPosition === camera.CameraPosition.CAMERA_POSITION_FRONT;
      const capability: camera.CameraOutputCapability =
        manager.getSupportedOutputCapability(device, camera.SceneMode.NORMAL_VIDEO);
      const profiles: camera.Profile[] = CameraProfileSelector.select(
        capability.previewProfiles, this.settings.resolution);
      for (let index: number = 0; index < profiles.length; index++) {
        if (token !== this.generation) return;
        try {
          await this.startProfile(manager, device, profiles[index], surfaceId, token);
          if (token !== this.generation) await this.stopInternal();
          return;
        } catch (error) {
          // 设备单独声明支持某个规格，不代表它支持双输出组合。尝试更小的共享规格前，
          // 必须完整释放本次已经打开的部分资源。
          if (index === profiles.length - 1) throw new Error(`${error}`);
          await this.stopInternal();
          if (token !== this.generation) return;
          this.callbacks.onCameraState(CameraPreviewState.TRYING_PROFILE, this.frontCamera, '');
        }
      }
    } catch (error) {
      await this.stopInternal();
      if (token === this.generation) {
        try { this.callbacks.onCameraError(DemoL10n.text("相机启动失败：{0}", [String(error)])); } catch (_) {}
      }
    }
  }

  private async startProfile(manager: camera.CameraManager, device: camera.CameraDevice,
    profile: camera.Profile, surfaceId: string, token: number): Promise<void> {
    this.cameraDevice = device;
    const attempt: number = ++this.attempt;
    this.startupError = undefined;
    this.inputErrorCallback = (error: BusinessError): void =>
      this.handleRuntimeError(DemoL10n.text("相机输入中断"), error, token, attempt);
    this.sessionErrorCallback = (error: BusinessError): void =>
      this.handleRuntimeError(DemoL10n.text("相机会话异常"), error, token, attempt);
    this.previewErrorCallback = (error: BusinessError): void =>
      this.handleRuntimeError(DemoL10n.text("相机预览异常"), error, token, attempt);
    this.arrivalCallback = (): void => {
      if (token === this.generation && attempt === this.attempt) this.handleArrival();
    };
    const profileLabel: string = `${profile.size.width}×${profile.size.height}`;
    try {
      const receiverSize: image.Size = {
        width: profile.size.width,
        height: profile.size.height
      };
      const receiver: image.ImageReceiver = image.createImageReceiver(
        receiverSize, image.ImageFormat.JPEG, RECEIVER_CAPACITY);
      this.receiver = receiver;
      receiver.on('imageArrival', this.arrivalCallback);
      const analysisSurfaceId: string = await receiver.getReceivingSurfaceId();
      if (!this.canContinueStartup(token)) {
        return;
      }

      const input: camera.CameraInput = manager.createCameraInput(device);
      this.cameraInput = input;
      input.on('error', device, this.inputErrorCallback);
      await input.open();
      if (!this.canContinueStartup(token)) {
        return;
      }

      // Both outputs use the same profile to keep the face overlays aligned.
      const displayOutput: camera.PreviewOutput = manager.createPreviewOutput(profile, surfaceId);
      this.displayOutput = displayOutput;
      const analysisOutput: camera.PreviewOutput = manager.createPreviewOutput(profile, analysisSurfaceId);
      this.analysisOutput = analysisOutput;
      displayOutput.on('error', this.previewErrorCallback);
      analysisOutput.on('error', this.previewErrorCallback);

      const session: camera.VideoSession =
        manager.createSession<camera.VideoSession>(camera.SceneMode.NORMAL_VIDEO);
      this.session = session;
      session.on('error', this.sessionErrorCallback);
      session.beginConfig();
      if (!session.canAddInput(input)) {
        throw new Error(DemoL10n.text("当前设备不允许添加选定相机输入"));
      }
      session.addInput(input);
      if (!session.canAddOutput(displayOutput)) {
        throw new Error(DemoL10n.text("当前设备不支持可见预览输出"));
      }
      session.addOutput(displayOutput);
      if (!session.canAddOutput(analysisOutput)) {
        throw new Error(DemoL10n.text("当前设备不支持预览与分析双路输出"));
      }
      session.addOutput(analysisOutput);
      await session.commitConfig();
      if (!this.canContinueStartup(token)) {
        return;
      }
      if (this.settings.zoomRatio > 0) {
        this.applyZoom(session);
      }
      this.applyFrameRates();
      // PreviewOutput 必须先加入并提交 Session。部分真机会在提交前返回
      // "GetPreviewRotation ... session is nullptr"（7400201）。
      const displayRotation: number = display.getDefaultDisplaySync().rotation;
      const previewRotation: camera.ImageRotation = displayOutput.getPreviewRotation(displayRotation);
      displayOutput.setPreviewRotation(previewRotation, true);
      this.rotationDegrees = analysisOutput.getPreviewRotation(displayRotation);
      this.previewAspect = previewRotation === 90 || previewRotation === 270 ?
        profile.size.height / profile.size.width : profile.size.width / profile.size.height;
      await session.start();
      if (!this.canContinueStartup(token)) {
        return;
      }
      this.active = true;
      this.droppedFrames = 0;
      this.consecutiveFrameErrors = 0;
      this.lastFrameAt = systemDateTime.getUptime(systemDateTime.TimeType.STARTUP);
      this.nextAnalysisFrameAt = -1;
      this.frameWatchdog = setInterval(() => {
        if (token === this.generation && this.active && !this.analysisPaused && this.frameTask === undefined &&
          this.consumerTask === undefined &&
          systemDateTime.getUptime(systemDateTime.TimeType.STARTUP) - this.lastFrameAt >= 8000) {
          this.failCamera(DemoL10n.text("相机未收到分析帧，请重试"));
        }
      }, 1000);
      this.callbacks.onCameraState(CameraPreviewState.RUNNING, this.frontCamera,
        `${profileLabel} · ` +
        DemoL10n.text("相机会话 {0} fps{1} · ", [String(this.targetSessionFrameRate), String(this.analysisOutputRateLimited ? '' : DemoL10n.text("（应用节流）"))]) +
        `rotation ${this.rotationDegrees}° · NV21/BT.709 video`);
    } catch (error) {
      throw new Error(`CameraKit profile ${profileLabel} failed: ${error}`);
    }
  }

  async switchCamera(): Promise<void> {
    if (this.surfaceId.length === 0) {
      return;
    }
    await this.start(this.surfaceId, !this.frontCamera);
  }

  /**
   * 更新 SDK 输入目标并请求分析输出帧率；仅启用预览限频时同时请求预览帧率，不重建会话。
   * 设备拒绝动态设置时，分析流仍在像素复制前按目标频率降帧。
   */
  setSessionFrameRate(targetFps: number, analysisFps: number = targetFps): void {
    if (!Number.isInteger(targetFps) || targetFps <= 0 || targetFps > this.sessionFrameRate) {
      throw new Error('Target frame rate must be a positive integer within the session frame rate');
    }
    if (!Number.isInteger(analysisFps) || analysisFps <= 0 || analysisFps > targetFps) {
      throw new Error('Analysis frame rate must be a positive integer within the preview frame rate');
    }
    if (this.targetSessionFrameRate === targetFps && this.targetAnalysisFrameRate === analysisFps) return;
    this.targetSessionFrameRate = targetFps;
    this.targetAnalysisFrameRate = analysisFps;
    this.applyFrameRates();
  }

  /**
   * Keep preview running while rejecting not-yet-submitted SDK frames. Advance the analysis generation and
   * drop the pending copy so a pause/resume cannot accidentally deliver an old read.
   *
   * 保持预览运行，拒绝尚未提交 SDK 的帧；推进分析代次并清除待处理副本，避免暂停后恢复时仍交付旧读取。
   */
  pauseAnalysis(): void {
    this.analysisPaused = true;
    ++this.analysisGeneration;
    this.pendingFrame = undefined;
  }

  /**
   * Reopen the analysis gate and reset cadence/watchdog timestamps. The first new frame can submit
   * immediately instead of inheriting the pause's previous throttling timestamp.
   *
   * 重新开放分析并重置节奏/看门狗时间；新首帧可立即提交，不沿用暂停前的节流时间戳。
   */
  resumeAnalysis(): void {
    this.analysisPaused = false;
    this.nextAnalysisFrameAt = -1;
    this.lastFrameAt = systemDateTime.getUptime(systemDateTime.TimeType.STARTUP);
  }

  private applyFrameRates(): void {
    if (this.limitDisplayFrameRate && this.displayOutput !== undefined) {
      this.applyOutputFrameRate(this.displayOutput, this.targetSessionFrameRate);
    }
    this.analysisOutputRateLimited = this.analysisOutput !== undefined &&
      this.applyOutputFrameRate(this.analysisOutput, this.targetAnalysisFrameRate);
    // 预览与分析分开限频时，即使驱动接受请求，也保留 SDK 输入门禁，防止双输出共享帧率。
    this.applicationFrameInterval = this.analysisOutputRateLimited &&
      this.targetAnalysisFrameRate === this.targetSessionFrameRate ?
      0 : 1000 / this.targetAnalysisFrameRate;
    this.nextAnalysisFrameAt = -1;
  }

  /**
   * Invalidate this controller's callbacks immediately and serialize teardown with all camera lifecycle
   * work. Await completion before reusing its hardware or releasing a Surface needed by in-flight reads.
   *
   * 立即作废本控制器回调，并将清理与全部相机生命周期任务串行执行；复用硬件或释放在途读取依赖的 Surface 前应等待完成。
   */
  async stop(): Promise<void> {
    ++this.generation;
    this.active = false;
    const task: Promise<void> = CameraPreviewController.lifecycleTask.then(() => this.stopInternal());
    CameraPreviewController.lifecycleTask = task.catch(() => {});
    await task;
  }

  /**
   * Disable arrival/error callbacks and stop the session before awaiting readers and SDK consumers.
   * Release each remaining camera/receiver resource even when an earlier native stop/release fails.
   *
   * 先禁用到帧/错误回调并停止会话，再等待读取和 SDK 消费完成；即使前一个原生停止/释放失败，也继续释放其余相机与接收器资源。
   */
  private async stopInternal(): Promise<void> {
    ++this.attempt;
    this.startupError = undefined;
    this.active = false;
    this.pendingFrame = undefined;
    if (this.frameWatchdog >= 0) clearInterval(this.frameWatchdog);
    this.frameWatchdog = -1;
    try { this.receiver?.off('imageArrival', this.arrivalCallback); } catch (_) {}
    this.unregisterErrorCallbacks();
    this.arrivalCallback = undefined;
    this.inputErrorCallback = undefined;
    this.sessionErrorCallback = undefined;
    this.previewErrorCallback = undefined;

    // A failed CameraKit release must not strand the other resources.
    try { await this.session?.stop(); } catch (_) {}
    try { await this.frameTask; } catch (_) {}
    try { await this.consumerTask; } catch (_) {}
    try { await this.session?.release(); } catch (_) {}
    try { await this.displayOutput?.release(); } catch (_) {}
    try { await this.analysisOutput?.release(); } catch (_) {}
    try { await this.cameraInput?.close(); } catch (_) {}
    try { await this.receiver?.release(); } catch (_) {}
    this.session = undefined;
    this.displayOutput = undefined;
    this.analysisOutput = undefined;
    this.analysisOutputRateLimited = false;
    this.cameraInput = undefined;
    this.cameraDevice = undefined;
    this.receiver = undefined;
    this.frameTask = undefined;
    this.consumerTask = undefined;
    this.nextAnalysisFrameAt = -1;
  }

  private async requestPermission(): Promise<boolean> {
    try {
      const manager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const result = await manager.requestPermissionsFromUser(this.context, [CAMERA_PERMISSION]);
      return result.authResults.length === 1 &&
        result.authResults[0] === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED;
    } catch (_) {
      return false;
    }
  }

  static async readZoomRange(context: common.UIAbilityContext, settings: CameraDemoSettings,
    requestPermission: boolean, isCurrent: () => boolean): Promise<CameraZoomRanges | undefined> {
    const task: Promise<CameraZoomRanges | undefined> = CameraPreviewController.lifecycleTask.then(
      async (): Promise<CameraZoomRanges | undefined> => {
      if (!isCurrent()) return undefined;
      const access: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const granted: abilityAccessCtrl.GrantStatus = await access.checkAccessToken(
        context.applicationInfo.accessTokenId, CAMERA_PERMISSION);
      if (granted !== abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) {
        if (!requestPermission || !isCurrent()) return undefined;
        const result = await access.requestPermissionsFromUser(context, [CAMERA_PERMISSION]);
        if (result.authResults[0] !== abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) return undefined;
      }
      const manager: camera.CameraManager = camera.getCameraManager(context);
      const devices: camera.CameraDevice[] = manager.getSupportedCameras();
      const positions: camera.CameraPosition[] = [
        camera.CameraPosition.CAMERA_POSITION_FRONT, camera.CameraPosition.CAMERA_POSITION_BACK
      ];
      let front: CameraZoomRange | undefined = undefined;
      let back: CameraZoomRange | undefined = undefined;
      for (const position of positions) {
        if (!isCurrent()) return undefined;
        const device: camera.CameraDevice | undefined = devices.find(
          (candidate: camera.CameraDevice): boolean => candidate.cameraPosition === position);
        if (device === undefined) continue;
        const range: CameraZoomRange | undefined = await CameraPreviewController.probeZoom(
          manager, device, settings, isCurrent);
        if (range !== undefined) {
          if (position === camera.CameraPosition.CAMERA_POSITION_FRONT) front = range;
          else back = range;
        }
      }
      if (front === undefined && back === undefined) return undefined;
      return new CameraZoomRanges(front, back);
    });
    CameraPreviewController.lifecycleTask = task.then((): void => {}, (): void => {});
    return task;
  }

  private static async probeZoom(manager: camera.CameraManager, device: camera.CameraDevice,
    settings: CameraDemoSettings, isCurrent: () => boolean): Promise<CameraZoomRange | undefined> {
    try {
      const capability: camera.CameraOutputCapability =
        manager.getSupportedOutputCapability(device, camera.SceneMode.NORMAL_VIDEO);
      const profiles: camera.Profile[] = CameraProfileSelector.select(capability.previewProfiles, settings.resolution);
      for (const profile of profiles) {
        if (!isCurrent()) return undefined;
        const range: CameraZoomRange | undefined = await CameraPreviewController.probeZoomProfile(
          manager, device, profile, isCurrent);
        if (range !== undefined) return range;
      }
    } catch (_) {}
    return undefined;
  }

  private static async probeZoomProfile(manager: camera.CameraManager, device: camera.CameraDevice,
    profile: camera.Profile, isCurrent: () => boolean): Promise<CameraZoomRange | undefined> {
    let input: camera.CameraInput | undefined = undefined;
    let session: camera.VideoSession | undefined = undefined;
    let output: camera.PreviewOutput | undefined = undefined;
    let receiver: image.ImageReceiver | undefined = undefined;
    try {
      receiver = image.createImageReceiver(profile.size, image.ImageFormat.JPEG, 2);
      const surface: string = await receiver.getReceivingSurfaceId();
      if (!isCurrent()) return undefined;
      input = manager.createCameraInput(device);
      await input.open();
      if (!isCurrent()) return undefined;
      session = manager.createSession<camera.VideoSession>(camera.SceneMode.NORMAL_VIDEO);
      output = manager.createPreviewOutput(profile, surface);
      session.beginConfig();
      session.addInput(input);
      session.addOutput(output);
      await session.commitConfig();
      // A configured session can report zoom capabilities before starting image delivery.
      return CameraPreviewController.sessionZoomRange(session);
    } catch (_) {
      return undefined;
    } finally {
      if (session !== undefined) { try { await session.release(); } catch (_) {} }
      if (output !== undefined) { try { await output.release(); } catch (_) {} }
      if (input !== undefined) { try { await input.close(); } catch (_) {} }
      if (receiver !== undefined) { try { await receiver.release(); } catch (_) {} }
    }
  }

  private static sessionZoomRange(session: camera.VideoSession): CameraZoomRange | undefined {
    const range: number[] = session.getZoomRatioRange();
    if (range.length < 2 || !Number.isFinite(range[0]) || !Number.isFinite(range[1]) ||
      range[0] <= 0 || range[0] > range[1]) return undefined;
    return {
      min: CameraDemoSettings.boundedZoom(CameraDemoSettings.MIN_ZOOM, range[0], range[1]),
      max: CameraDemoSettings.boundedZoom(CameraDemoSettings.MAX_ZOOM, range[0], range[1])
    };
  }

  private applyZoom(session: camera.VideoSession): void {
    try {
      const range: CameraZoomRange | undefined = CameraPreviewController.sessionZoomRange(session);
      if (range !== undefined) {
        session.setZoomRatio(CameraDemoSettings.boundedZoom(this.settings.zoomRatio, range.min, range.max));
      }
    } catch (error) {
      hilog.warn(0xD003900, 'HiFaceDemo', 'Camera zoom unavailable: %{public}s', String(error));
    }
  }

  private selectCamera(devices: Array<camera.CameraDevice>, preferFront: boolean): camera.CameraDevice {
    if (devices.length === 0) {
      throw new Error(DemoL10n.text("没有可用相机"));
    }
    const preferred: camera.CameraPosition = preferFront ?
      camera.CameraPosition.CAMERA_POSITION_FRONT : camera.CameraPosition.CAMERA_POSITION_BACK;
    const opposite: camera.CameraPosition = preferFront ?
      camera.CameraPosition.CAMERA_POSITION_BACK : camera.CameraPosition.CAMERA_POSITION_FRONT;
    return devices.find((device: camera.CameraDevice): boolean => device.cameraPosition === preferred)
      ?? devices.find((device: camera.CameraDevice): boolean => device.cameraPosition === opposite)
      ?? devices[0];
  }

  private canDeliverFrame(token: number, analysisToken: number): boolean {
    return this.active && !this.analysisPaused &&
      token === this.generation && analysisToken === this.analysisGeneration;
  }

  private async consumeLatestFrame(token: number): Promise<void> {
    const analysisToken: number = this.analysisGeneration;
    const analysisAllowed: boolean = !this.analysisPaused;
    const readStartedAt: number = DEBUG ? systemDateTime.getUptime(systemDateTime.TimeType.STARTUP) : 0;
    try {
      const receiver: image.ImageReceiver | undefined = this.receiver;
      if (receiver === undefined || token !== this.generation || !this.active) {
        return;
      }
      // 每个 imageArrival 只取一个缓冲。readLatestImage 会在部分真机上额外扫描并
      // 丢弃队列，持续产生 “no dirty buffer ready” 诊断日志。
      const source: image.Image = await receiver.readNextImage();
      if (source === undefined) return;
      const readFinishedAt: number = DEBUG ? systemDateTime.getUptime(systemDateTime.TimeType.STARTUP) : 0;
      let frame: Yuv420Frame | undefined = undefined;
      let copiedAt: number = readFinishedAt;
      let analysisAt: number = -1;
      try {
        if (!analysisAllowed || !this.canDeliverFrame(token, analysisToken)) return;
        // 与 CameraX KEEP_ONLY_LATEST 一致：推理忙时仅保留一份最新帧，覆盖中间帧。
        // 推理完成立即消费它，避免丢弃所有到帧后再空等一个相机周期。
        const now: number = systemDateTime.getUptime(systemDateTime.TimeType.STARTUP);
        if (this.nextAnalysisFrameAt < 0 ||
          now + FRAME_CLOCK_TOLERANCE_MILLIS >= this.nextAnalysisFrameAt) {
          frame = await CameraFrameAdapter.read(source, this.rotationDegrees, this.frontCamera);
          copiedAt = DEBUG ? systemDateTime.getUptime(systemDateTime.TimeType.STARTUP) : 0;
          analysisAt = now;
        } else {
          this.recordDroppedFrame();
        }
      } finally {
        // 适配器已复制 Y/U/V 数据，推理期间无需继续占用相机缓冲区。
        await source.release();
      }
      this.lastFrameAt = systemDateTime.getUptime(systemDateTime.TimeType.STARTUP);
      // Copy and release both yield to the UI; recheck before advancing the throttle or submitting.
      if (frame === undefined || !this.canDeliverFrame(token, analysisToken)) return;
      // Advance the target deadline instead of restarting the interval at a late camera arrival.
      // Otherwise a shared 20 FPS stream feeds a 15 FPS consumer at only 10 FPS. After a stall,
      // discard accumulated credit so repeated arrivals cannot create a catch-up burst.
      //
      // 推进目标截止时间，不从偏晚的到帧时间重新计时，否则共享 20 FPS 输入会将 15 FPS 分析降为 10 FPS。
      // 停顿后丢弃累计额度，避免连续到帧触发补偿突发。
      const interval: number = this.applicationFrameInterval;
      if (interval <= 0) this.nextAnalysisFrameAt = -1;
      else if (this.nextAnalysisFrameAt < 0 || analysisAt - this.nextAnalysisFrameAt >= interval) {
        this.nextAnalysisFrameAt = analysisAt + interval;
      } else this.nextAnalysisFrameAt += interval;
      if (DEBUG && this.frameTimingSamples < 12) {
        hilog.info(0xFF00, 'HiFaceCamera',
          'Camera timing read=%{public}dms copy=%{public}dms release=%{public}dms',
          readFinishedAt - readStartedAt, copiedAt - readFinishedAt, this.lastFrameAt - copiedAt);
        this.frameTimingSamples++;
      }
      if (this.consumerTask !== undefined) {
        if (this.pendingFrame !== undefined) this.recordDroppedFrame();
        this.pendingFrame = frame;
      } else {
        this.startConsumerTask(frame, token);
      }
    } catch (error) {
      this.recordFrameError(error, token);
    }
  }

  private startConsumerTask(frame: Yuv420Frame, token: number): void {
    let task: Promise<void>;
    try {
      task = this.callbacks.onFrame(frame);
    } catch (error) {
      this.recordFrameError(error, token);
      return;
    }
    this.consumerTask = task;
    task.then(() => this.completeConsumerTask(task, token),
      (error: Error) => this.failConsumerTask(task, token, error));
  }

  private completeConsumerTask(task: Promise<void>, token: number): void {
    if (this.consumerTask !== task) return;
    this.consumerTask = undefined;
    if (token === this.generation && this.active) {
      this.consecutiveFrameErrors = 0;
      this.consumePendingFrame(token);
    }
  }

  private failConsumerTask(task: Promise<void>, token: number, error: Error): void {
    if (this.consumerTask !== task) return;
    this.consumerTask = undefined;
    this.recordFrameError(error, token);
    this.consumePendingFrame(token);
  }

  private consumePendingFrame(token: number): void {
    if (token !== this.generation || !this.active || this.consumerTask !== undefined) return;
    const frame: Yuv420Frame | undefined = this.pendingFrame;
    this.pendingFrame = undefined;
    if (frame !== undefined) this.startConsumerTask(frame, token);
  }

  private recordDroppedFrame(): void {
    this.droppedFrames += 1;
    try { this.callbacks.onFrameDropped(this.droppedFrames); } catch (_) {}
  }

  private recordFrameError(error: Object, token: number): void {
    if (token !== this.generation || !this.active) return;
    this.consecutiveFrameErrors += 1;
    if (this.consecutiveFrameErrors >= 3) {
      this.failCamera(DemoL10n.text("相机分析帧不可用，请重试"));
    } else {
      try { this.callbacks.onFrameError(DemoL10n.text("处理相机分析帧失败：{0}", [String(error)])); } catch (_) {}
    }
  }

  private applyOutputFrameRate(output: camera.PreviewOutput, targetFps: number): boolean {
    try {
      const selected: CameraFrameRateRange | undefined =
        CameraFrameRatePolicy.select(output.getSupportedFrameRates(), targetFps);
      if (selected === undefined) return false;
      output.setFrameRate(selected.min, selected.max);
      // 设置成功不等于达到目标；例如硬件 10 FPS 回退必须继续在复制前限到 5 FPS。
      return selected.max <= targetFps;
    } catch (_) {
      // 个别设备会拒绝动态或双路帧率设置；应用侧仍保留同样的最新帧节流。
      return false;
    }
  }

  private unregisterErrorCallbacks(): void {
    const input: camera.CameraInput | undefined = this.cameraInput;
    const device: camera.CameraDevice | undefined = this.cameraDevice;
    if (input !== undefined && device !== undefined) {
      try {
        input.off('error', device, this.inputErrorCallback);
      } catch (_) {
      }
    }
    try {
      this.session?.off('error', this.sessionErrorCallback);
    } catch (_) {
    }
    try {
      this.displayOutput?.off('error', this.previewErrorCallback);
    } catch (_) {
    }
    try {
      this.analysisOutput?.off('error', this.previewErrorCallback);
    } catch (_) {
    }
  }

  private failCamera(message: string): void {
    if (!this.active) return;
    // 先排队释放并使旧请求失效，再通知页面，允许错误回调立即发起重试。
    this.stop();
    try { this.callbacks.onCameraError(message); } catch (_) {}
  }

  private canContinueStartup(token: number): boolean {
    if (token !== this.generation) return false;
    if (this.startupError !== undefined) throw new Error(this.startupError);
    return true;
  }

  private handleRuntimeError(label: string, error: BusinessError, token: number, attempt: number): void {
    if (token !== this.generation || attempt !== this.attempt) return;
    hilog.error(0xFF00, 'HiFaceDemo', 'Camera error: %{public}s code=%{public}d message=%{public}s', label, error.code, error.message);
    const message: string = `${label}: ${error.code}`;
    if (this.active) {
      this.failCamera(message);
    } else if (this.startupError === undefined) {
      // open/commitConfig/start 尚未完成时的事件不能丢弃，也不能并发释放正在创建的资源。
      this.startupError = message;
    }
  }
}
