import { DemoErrorUi } from '../ui/DemoErrorUi';
import { FaceAction, FaceCaptureResult, FaceVerificationConfig, HiFaceSdk, RgbaImage } from 'hiface';

/** Build verification from a confirmed reference. */
export class FaceVerificationFlow {
  static readonly VERIFICATION_ACTION_COUNT: number = 2;

  /** Let the SDK select and qualify the largest face before staging the reference. */
  static async referenceFromPhoto(sdk: HiFaceSdk, image: RgbaImage): Promise<FaceCaptureResult> {
    const result = await sdk.capture().captureImage(image);
    if (result.isFailure()) throw new Error(DemoErrorUi.describe(result.requireError()));
    return result.requireValue();
  }

  static config(referenceFeature: string, actions: ReadonlyArray<FaceAction>, silent: boolean = true,
    recordVideo: boolean = false): FaceVerificationConfig {
    // Identity requires 0.80 by default. Only silent enables the additional RGB check.
    // The last argument sets its threshold (0.80–0.99 inclusive, default 0.88).
    //
    // 1:1 相似度默认须达到 0.80。仅在 silent 开启时检查 RGB 静默活体。
    // 最后一个参数设置活体阈值，默认 0.88，范围 0.80–0.99，含边界。
    const rgbLivenessThreshold: number = 0.88;
    return new FaceVerificationConfig(referenceFeature,
      FaceVerificationConfig.DEFAULT_THRESHOLD, silent, actions, 3000, 10000, false, recordVideo, rgbLivenessThreshold);
  }
}
