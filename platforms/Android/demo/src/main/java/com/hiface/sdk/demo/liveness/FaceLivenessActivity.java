package com.hiface.sdk.demo.liveness;

import android.view.View;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.recognition.RecognitionCameraActivity;
import com.hiface.sdk.demo.recognition.RecognitionFlowContract;
import com.hiface.sdk.demo.ui.FaceFlowUi;
import com.hiface.sdk.flow.FaceFlowResult;
import com.hiface.sdk.liveness.FaceLivenessConfig;

/** Independent passive liveness with the optional ordered challenges selected on the previous page. */
public final class FaceLivenessActivity extends RecognitionCameraActivity {
    private FaceLivenessConfig config;

    @Override
    protected long configureRecognition() {
        View switchCameraButton = findViewById(R.id.switchCameraButton);
        switchCameraButton.setVisibility(View.VISIBLE);
        switchCameraButton.setOnClickListener(view -> cameraPreview.switchCamera());
        config = FaceLivenessConfig.builder().actions(RecognitionFlowContract.actions(getIntent()))
                .allowMultipleFaces(false).build();
        return config.getActionTimeoutMillis();
    }

    @Override
    protected FaceRequest startRecognition() {
        return hiFaceSdk.liveness().startCameraLiveness(config, this);
    }

    @Override
    protected String resultMessage(FaceFlowResult result) {
        return result.isPassed() ? getString(R.string.liveness_result_passed)
                : FaceFlowUi.rejectionMessage(this, result.getOutcome());
    }
}
