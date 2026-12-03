import { FaceFlowListener, FaceFlowProgress, FaceFlowResult, FaceSearchFrame,
  FaceSearchListener, FaceSearchProgress, FaceSearchResult, HiFaceError, Yuv420Frame } from 'hiface';
import { CameraPreviewCallbacks, CameraPreviewState } from './CameraPreviewCallbacks';

/**
 * Demo navigation status, including technical errors and cancellation; not an SDK business outcome.
 *
 * Demo 页面返回状态，包含技术错误与取消，不等同于 SDK 的业务终态。
 */
export enum DemoFlowOutcome { PASSED, REJECTED, ERROR, CANCELED }

/**
 * Concrete ArkTS implementation storing flow callbacks only; object literals cannot implement these
 * method-bearing interfaces. SDK rules and state stay in the SDK/page owner.
 *
 * 仅保存流程回调的 ArkTS 具体实现；对象字面量无法实现此类带方法接口，SDK 规则与状态仍由 SDK/页面持有者管理。
 */
export class DemoFlowListener implements FaceFlowListener {
  readonly onProgress: (progress: FaceFlowProgress) => void;
  readonly onResult: (result: FaceFlowResult) => void;
  readonly onError: (error: HiFaceError) => void;

  constructor(onProgress: (progress: FaceFlowProgress) => void,
    onResult: (result: FaceFlowResult) => void, onError: (error: HiFaceError) => void) {
    this.onProgress = onProgress;
    this.onResult = onResult;
    this.onError = onError;
  }
}

/**
 * Concrete callback bridge for search frames, progress, terminal results, and errors; no separate search
 * state machine is added here.
 *
 * 连续搜索帧、进度、终态及错误的具体回调桥接，此处不另加搜索状态机。
 */
export class DemoSearchListener implements FaceSearchListener {
  readonly onFrame: (frame: FaceSearchFrame) => void;
  readonly onProgress: (progress: FaceSearchProgress) => void;
  readonly onResult: (result: FaceSearchResult) => void;
  readonly onError: (error: HiFaceError) => void;

  constructor(onFrame: (frame: FaceSearchFrame) => void,
    onProgress: (progress: FaceSearchProgress) => void,
    onResult: (result: FaceSearchResult) => void, onError: (error: HiFaceError) => void) {
    this.onFrame = onFrame;
    this.onProgress = onProgress;
    this.onResult = onResult;
    this.onError = onError;
  }
}

/**
 * Forward camera readiness, copied-frame consumption, and camera/frame errors to page-owned handlers.
 * The onFrame Promise participates in controller backpressure.
 *
 * 向页面处理器转交相机就绪、帧副本消费及相机/帧错误，onFrame Promise 参与控制器背压。
 */
export class DemoCameraCallbacks implements CameraPreviewCallbacks {
  readonly onCameraState: (state: CameraPreviewState, frontCamera: boolean, profile: string) => void;
  readonly onFrame: (frame: Yuv420Frame) => Promise<void>;
  readonly onFrameDropped: (total: number) => void;
  readonly onFrameError: (message: string) => void;
  readonly onCameraError: (message: string) => void;

  constructor(onCameraState: (state: CameraPreviewState, frontCamera: boolean, profile: string) => void,
    onFrame: (frame: Yuv420Frame) => Promise<void>, onFrameDropped: (total: number) => void,
    onFrameError: (message: string) => void, onCameraError: (message: string) => void) {
    this.onCameraState = onCameraState;
    this.onFrame = onFrame;
    this.onFrameDropped = onFrameDropped;
    this.onFrameError = onFrameError;
    this.onCameraError = onCameraError;
  }
}
