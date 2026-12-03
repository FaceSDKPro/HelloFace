import { Yuv420Frame } from 'hiface';

/**
 * Camera-adapter readiness stages used for page decisions; SDK flow outcomes are separate.
 *
 * 页面判断使用的相机适配层就绪阶段，与 SDK 流程终态分离。
 */
export enum CameraPreviewState {
  REQUESTING_PERMISSION = 'requesting_permission',
  OPENING = 'opening',
  TRYING_PROFILE = 'trying_profile',
  RUNNING = 'running'
}

/**
 * Page-facing camera callbacks. Frame planes are copied independently of ImageReceiver; controller
 * backpressure bounds submissions until the consumer Promise settles.
 *
 * 面向页面的相机回调；帧平面独立于 ImageReceiver 复制，消费者 Promise 完成前由控制器背压限制提交。
 */
export interface CameraPreviewCallbacks {
  onCameraState(state: CameraPreviewState, frontCamera: boolean, profile: string): void;
  /** 帧的平面数据独立于 ImageReceiver；Promise 未完成时仍排空相机缓冲，但不再投递 Native。 */
  onFrame(frame: Yuv420Frame): Promise<void>;
  onFrameDropped(total: number): void;
  onFrameError(message: string): void;
  onCameraError(message: string): void;
}
