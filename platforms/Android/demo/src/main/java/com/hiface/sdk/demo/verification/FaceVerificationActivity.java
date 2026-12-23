package com.hiface.sdk.demo.verification;

import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.recognition.BaseFaceFlowActivity;
import com.hiface.sdk.demo.recognition.FaceFlowContract;
import com.hiface.sdk.demo.ui.FaceFlowUi;
import com.hiface.sdk.flow.FaceFlowResult;
import com.hiface.sdk.verification.FaceVerificationConfig;
import java.util.Locale;

/**
 * Run the selected reference/options once, then return the result to the recognition page.
 *
 * Demo inheritance: FaceVerificationActivity -> BaseFaceFlowActivity -> CameraFlowActivity
 * -> CameraBrightnessActivity -> AppCompatActivity.
 *
 * These layers reuse Demo UI behavior; SDK integration does not require following this inheritance chain.
 * You can use an AI Agent to help reduce the extends depth by merging shared Activity logic or composing helpers.
 * Preserve camera readiness/permissions, request cancellation, SDK lifecycle cleanup,
 * speech/brightness behavior, and MP4 descriptor ownership when simplifying the hierarchy.
 *
 * 根据选定的参考人脸和选项执行一次验证，再将结果返回人脸识别主页。
 *
 * Demo 继承链如上：本类配置验证，BaseFaceFlowActivity 处理结果与视频，CameraFlowActivity 管理相机流程，
 * CameraBrightnessActivity 管理前台亮度，AppCompatActivity 提供 AndroidX 页面基础能力。
 *
 * 这些层级仅用于复用 Demo UI 逻辑，接入 SDK 时无需照搬这套继承结构。
 * 可以使用 AI Agent 协助减少 extends 继承层级，例如合并共享 Activity 逻辑，或通过组合方式复用辅助类。
 * 精简时须保留相机就绪与权限处理、请求取消、SDK 生命周期释放、语音和亮度行为，以及 MP4 句柄所有权。
 */
public final class FaceVerificationActivity extends BaseFaceFlowActivity {
    // Display identity loaded from the Demo's 1:1 store; the SDK receives its feature in config.
    //
    // 从 Demo 的 1:1 参考库读取用于展示的身份；SDK 通过配置中的特征完成比对。
    private String faceId;
    // Snapshot the selected reference and options for this camera run.
    //
    // 固定本次相机流程使用的参考特征和选项，避免过程中跟随页面选项变化。
    private FaceVerificationConfig config;

    /**
     * Read the selected reference from the Demo store and snapshot this camera run's verification options.
     * Return its action timeout for display; report a missing feature through the common error contract
     * before camera/SDK startup.
     *
     * 从 Demo 参考库读取所选基准，并固定本轮验证选项；返回动作超时供 UI 展示，缺失特征时在相机/SDK 启动前经共用错误协议返回。
     */
    @Override
    protected long configureFlow() {
        faceId = getIntent().getStringExtra(FaceFlowContract.FACE_ID);
        String feature = faceId == null ? null : new FaceFeatureStore().getFeature(faceId);
        if (feature == null || feature.trim().isEmpty()) {
            completeError(getString(R.string.verification_feature_missing));
            return 0;
        }
        // Identity requires 0.80. When passive liveness is enabled, its RGB score must also reach
        // 0.88 (default, adjustable from 0.80 to 0.99 inclusive). The threshold leaves the switch unchanged.
        //
        // 1:1 相似度须达到 0.80。开启静默活体后，RGB 活体分数也须达到阈值。
        // 活体阈值默认 0.88，可设为 0.80–0.99，含边界。设置阈值不会开启静默活体。
        config = FaceVerificationConfig.builder().referenceFeature(feature)
                .threshold(FaceVerificationConfig.DEFAULT_THRESHOLD)
                .actions(FaceFlowContract.actions(getIntent()))
                .enableSilentLiveness(getIntent().getBooleanExtra(FaceFlowContract.SILENT, true))
                .rgbLivenessThreshold(0.88f)
                .recordVideo(getIntent().getBooleanExtra(FaceFlowContract.RECORD_VIDEO, false))
                // resultEncryption (Beta) uses public test values in this Demo.
                // In production, request a fresh session ID and key from the backend for each verification.
                //.resultEncryption("AAECAwQFBgcICQoLDA0ODw","EBESExQVFhcYGRobHB0eHyAhIiMkJSYnKCkqKywtLi8", "reserved")
                .allowMultipleFaces(false)
                .build();
        return config.getActionTimeoutMillis();
    }

    /**
     * Start the configured SDK verification after the base class admits camera readiness. Return the
     * handle to the base owner, which controls cancellation and frame analysis.
     *
     * 父类确认相机可用后启动已配置的 SDK 验证；句柄交回父类持有，统一控制取消与分析送帧。
     */
    @Override
    protected FaceRequest startFlow() {
        return hiFaceSdk.verification().startCameraVerification(config, this);
    }

    @Override
    protected String resultMessage(FaceFlowResult result) {
        switch (result.getOutcome()) {
            case PASSED:
            case NOT_MATCHED:
                Float similarity = result.getSimilarity();
                String score = similarity == null ? "—" : String.format(Locale.getDefault(), "%.2f%%",
                        similarity * 100f);
                return getString(result.isPassed() ? R.string.verification_match : R.string.verification_mismatch,
                        faceId, score);
            default:
                return faceId + "\n" + FaceFlowUi.rejectionMessage(this, result.getOutcome());
        }
    }
}
