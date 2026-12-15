import { DemoErrorUi } from '../ui/DemoErrorUi';
import { DemoL10n } from '../ui/DemoL10n';
import { FaceAction, FaceCaptureResult, FaceVerificationConfig, HiFaceSdk, RgbaImage } from 'hiface';

/**
 * Build a verification configuration from a confirmed reference, selected actions, and silent-liveness
 * option. Album reference extraction separately requires exactly one detection and a successful capture
 * result.
 *
 * 根据已确认基准、所选动作及静默活体选项创建验证配置；相册基准提取另行要求恰好一个检测及成功采集结果。
 */
export class FaceVerificationFlow {
  static readonly VERIFICATION_ACTION_COUNT: number = 2;

  /**
   * Require exactly one detection before accepting its successful capture. A second detected face still
   * counts when alignment/extraction failed, and no persistence occurs here.
   *
   * 接纳成功采集前要求恰有一个检测，第二张脸即使对齐/提取失败也计数，此处不执行持久化。
   */
  static async referenceFromPhoto(sdk: HiFaceSdk, image: RgbaImage): Promise<FaceCaptureResult> {
    const result = await sdk.capture().facesFromRgba(image);
    if (result.isFailure()) throw new Error(DemoErrorUi.describe(result.requireError()));
    const faces = result.requireValue();
    if (faces.length !== 1) throw new Error(DemoL10n.text("请选择只有一张人脸的照片。"));
    const sample = faces[0].capture;
    if (sample.isFailure()) throw new Error(DemoErrorUi.describe(sample.requireError()));
    return sample.requireValue();
  }

  static config(referenceFeature: string, actions: ReadonlyArray<FaceAction>, silent: boolean = true,
    recordVideo: boolean = false): FaceVerificationConfig {
    // Use the SDK default of 0.80 for the 1:1 identity check. Scores at or above it meet the similarity requirement.
    return new FaceVerificationConfig(referenceFeature,
      FaceVerificationConfig.DEFAULT_THRESHOLD, silent, actions, 3000, 10000, false, undefined, recordVideo);
  }
}
