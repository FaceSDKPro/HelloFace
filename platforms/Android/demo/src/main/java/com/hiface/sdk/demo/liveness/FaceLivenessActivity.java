package com.hiface.sdk.demo.liveness;

import android.view.View;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.recognition.BaseFaceFlowActivity;
import com.hiface.sdk.demo.recognition.FaceFlowContract;
import com.hiface.sdk.demo.ui.FaceFlowUi;
import com.hiface.sdk.flow.FaceFlowResult;
import com.hiface.sdk.liveness.FaceLivenessConfig;

/**
 * Standalone passive/action-liveness example using the shared face-flow base. Supply configuration and
 * result wording here; camera lifecycle, cancellation, optional media, and navigation results are handled
 * by the base classes.
 *
 * 使用共用人脸流程基类的独立静默/动作活体示例；本类提供配置及文案，相机生命周期、取消、可选媒体和页面返回由父类处理。
 */
public final class FaceLivenessActivity extends BaseFaceFlowActivity {
    private FaceLivenessConfig config;

    /**
     * Snapshot the selected action sequence, reject multiple faces, and connect the Demo lens-switch
     * button. The returned timeout drives presentation; the SDK determines whether liveness passes.
     *
     * 固定所选动作顺序、拒绝多人，并连接 Demo 镜头切换按钮；返回超时用于展示，是否通过活体仍由 SDK 判定。
     */
    @Override
    protected long configureFlow() {
        View switchCameraButton = findViewById(R.id.switchCameraButton);
        switchCameraButton.setVisibility(View.VISIBLE);
        switchCameraButton.setOnClickListener(view -> cameraPreview.switchCamera());
        // To encrypt results independently of recording, call resultEncryption(sessionId, encryptionKey, site)
        // with a backend-issued session ID and key. The reserved site parameter accepts "reserved".
        config = FaceLivenessConfig.builder().actions(FaceFlowContract.actions(getIntent()))
                // Standalone liveness always checks RGB, after any actions. The default is 0.88 (0.80–0.99 inclusive).
                //
                // 独立活体始终执行静默检测，有动作时先完成动作。阈值默认 0.88，范围 0.80–0.99，含边界。
                .rgbLivenessThreshold(0.88f)
                .recordVideo(getIntent().getBooleanExtra(FaceFlowContract.RECORD_VIDEO, false))
                .allowMultipleFaces(false).build();
        return config.getActionTimeoutMillis();
    }

    /**
     * Start standalone liveness without an identity feature and transfer the request handle to
     * BaseFaceFlowActivity. Reuse this Activity as a UI example rather than duplicating SDK liveness
     * rules.
     *
     * 不传身份特征地启动独立活体，将请求句柄交给 BaseFaceFlowActivity；接入时复用 UI 示例即可，活体规则由 SDK 执行。
     */
    @Override
    protected FaceRequest startFlow() {
        return hiFaceSdk.liveness().startCameraLiveness(config, this);
    }

    @Override
    protected String resultMessage(FaceFlowResult result) {
        return result.isPassed() ? getString(R.string.liveness_result_passed)
                : FaceFlowUi.rejectionMessage(this, result.getOutcome());
    }
}
