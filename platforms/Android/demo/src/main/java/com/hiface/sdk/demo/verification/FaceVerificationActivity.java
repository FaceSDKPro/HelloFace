package com.hiface.sdk.demo.verification;

import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.recognition.RecognitionCameraActivity;
import com.hiface.sdk.demo.recognition.RecognitionFlowContract;
import com.hiface.sdk.demo.ui.FaceFlowUi;
import com.hiface.sdk.flow.FaceFlowResult;
import com.hiface.sdk.verification.FaceVerificationConfig;
import java.util.Locale;

/** Run the selected reference/options once, then return the result to the recognition page. */
public final class FaceVerificationActivity extends RecognitionCameraActivity {
    // Display identity loaded from the Demo's 1:1 store; the SDK receives its feature in config.
    private String faceId;
    // Snapshot the selected reference and options for this camera run.
    private FaceVerificationConfig config;

    @Override
    protected long configureRecognition() {
        faceId = getIntent().getStringExtra(RecognitionFlowContract.FACE_ID);
        String feature = faceId == null ? null : new FaceFeatureStore().getFeature(faceId);
        if (feature == null || feature.trim().isEmpty()) {
            completeError(getString(R.string.verification_feature_missing));
            return 0;
        }
        config = FaceVerificationConfig.builder().referenceFeature(feature)
                .threshold(FaceVerificationConfig.DEFAULT_THRESHOLD)
                .actions(RecognitionFlowContract.actions(getIntent()))
                .enableSilentLiveness(getIntent().getBooleanExtra(RecognitionFlowContract.SILENT, true))
                .allowMultipleFaces(true)
                .build();
        return config.getActionTimeoutMillis();
    }

    @Override
    protected FaceRequest startRecognition() {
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
