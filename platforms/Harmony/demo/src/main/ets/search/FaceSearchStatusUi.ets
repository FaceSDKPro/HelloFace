import { DemoL10n } from '../ui/DemoL10n';
import { FaceSearchProgress, FaceSearchSessionConfig, FaceSearchStage, HiFaceError, HiFaceErrorCode } from 'hiface';

/**
 * Single mapping from SDK search stages to Demo titles/instructions; screens do not reinterpret enums.
 *
 * SDK 搜索阶段到 Demo 标题/说明的唯一映射，页面不重复解释枚举。
 */
export class FaceSearchStatusUi {
  /**
   * Match Android: resume only valid sessions with transient failures.
   *
   * 与 Android 一致：仅恢复暂时失败的有效会话。
   */
  static canResumeSearch(error: HiFaceError): boolean {
    return error.code === HiFaceErrorCode.NOT_READY || error.code === HiFaceErrorCode.PROCESSING_FAILED ||
      error.code === HiFaceErrorCode.DATABASE_ERROR;
  }

  // Only an explicit change to search without liveness warrants a new access check.
  static shouldRetryWithoutLiveness(error: HiFaceError | undefined, current: FaceSearchSessionConfig,
    next: FaceSearchSessionConfig): boolean {
    return error?.code === HiFaceErrorCode.LICENSE_UNAVAILABLE && current.needsLiveness && !next.needsLiveness;
  }

  static progressTitle(progress: FaceSearchProgress, multi: boolean): string {
    if (progress.stage === FaceSearchStage.WAITING_FOR_FACE) return DemoL10n.text("请正对镜头");
    if (progress.stage === FaceSearchStage.FACE_TOO_LARGE) return DemoL10n.text("请后退一点");
    if (progress.stage === FaceSearchStage.FACE_TOO_SMALL) return DemoL10n.text("请靠近摄像头");
    if (progress.stage === FaceSearchStage.EMPTY_GALLERY) return DemoL10n.text("当前范围内暂无已录入人脸");
    if (progress.stage === FaceSearchStage.SUCCESS_INTERVAL) {
      return !multi && progress.detectedCount > 1 ? DemoL10n.text("请确保仅一人入镜") : DemoL10n.text("搜索成功");
    }
    return DemoL10n.text("正在搜索");
  }

  static progressDetail(progress: FaceSearchProgress): string {
    if (progress.stage === FaceSearchStage.EMPTY_GALLERY) return DemoL10n.text("请录入人脸或调整搜索设置");
    if (progress.stage === FaceSearchStage.FACE_TOO_LARGE) return DemoL10n.text("人脸太大，请离摄像头远一点");
    if (progress.stage === FaceSearchStage.FACE_TOO_SMALL) return DemoL10n.text("人脸太小，请靠近一些");
    return '';
  }
}
