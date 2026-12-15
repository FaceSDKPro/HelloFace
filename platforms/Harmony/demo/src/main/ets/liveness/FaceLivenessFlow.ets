import { FaceAction, FaceLivenessConfig } from 'hiface';

/**
 * Build standalone-liveness configuration from the caller-selected action list and expose the Demo
 * default challenge count. Random challenge generation belongs to the calling page, not this
 * configuration helper.
 *
 * 根据调用方所选动作列表创建独立活体配置，并提供 Demo 默认挑战数量；随机挑战由调用页面生成，不由本配置助手生成。
 */
export class FaceLivenessFlow {
  static readonly LIVENESS_ACTION_COUNT: number = 3;

  static config(actions: ReadonlyArray<FaceAction>, recordVideo: boolean = false): FaceLivenessConfig {
    return new FaceLivenessConfig(actions, 3000, 10000, false, undefined, recordVideo);
  }
}
