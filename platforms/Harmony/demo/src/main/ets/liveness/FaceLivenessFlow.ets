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
    // Standalone liveness always checks RGB after any selected actions. The last argument
    // sets the passive threshold for this run (0.80–0.99 inclusive, default 0.88).
    //
    // 独立活体始终执行 RGB 静默检测，有动作时先完成动作。最后一个参数设置本轮的
    // 静默活体阈值，默认 0.88，范围 0.80–0.99，含边界。
    const rgbLivenessThreshold: number = 0.88;
    return new FaceLivenessConfig(actions, 3000, 10000, false, recordVideo, rgbLivenessThreshold);
  }
}
