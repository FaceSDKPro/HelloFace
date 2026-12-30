package com.hiface.sdk.demo.detection;

import android.graphics.Bitmap;
import android.os.Bundle;
import android.view.View;
import android.widget.ImageView;
import androidx.annotation.Nullable;
import androidx.lifecycle.MutableLiveData;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.camera.CameraBrightnessActivity;
import com.hiface.sdk.demo.camera.CameraPreviewFragment;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import com.hiface.sdk.detection.DetectedFace;
import com.hiface.sdk.detection.FaceDetectionConfig;
import com.hiface.sdk.detection.FaceDetectionResult;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Live detection keeps only the latest photo in memory for the thumbnail. The preview stays live.
 * Face occlusion detection is in beta testing.
 *
 * 实时检测页只在内存中保留最近一张照片供缩略图显示，拍照后继续预览，不写入相册。
 * 人脸遮挡检测Beta验证中。
 */
public final class FaceDetectionActivity extends CameraBrightnessActivity {
    private CameraPreviewFragment cameraPreview;
    private FaceDetectionOverlayView overlay;
    private View shutter;
    private ImageView photo;
    private final AtomicBoolean takePhoto = new AtomicBoolean();

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_face_detection);
        DemoWindowInsets.applyToContent(this);
        cameraPreview = CameraPreviewFragment.require(getSupportFragmentManager(), R.id.cameraPreview);
        cameraPreview.enableOverlayPreview();
        overlay = findViewById(R.id.detectionOverlay);
        photo = findViewById(R.id.detectionPhoto);
        shutter = findViewById(R.id.detectionShutter);
        shutter.setOnClickListener(view -> takePhoto.set(true));
        findViewById(R.id.backButton).setOnClickListener(view -> finish());
        findViewById(R.id.switchCameraButton).setOnClickListener(view -> {
            if (cameraPreview.switchCamera()) clearDetection();
        });

        HiFaceSdk sdk = HiFaceSdk.builder(this).lifecycleOwner(this).build();
        // Detailed landmarks provide both the contours and the head pose used by the shutter.
        FaceDetectionConfig config = FaceDetectionConfig.builder()
                .maxFaces(10).detailedLandmarks(true).build();
        // postValue keeps only the latest result while the UI thread is busy.
        MutableLiveData<HiFaceResult<FaceDetectionResult>> results = new MutableLiveData<>();
        results.observe(this, this::showDetection);
        DetectionUpdates updates = new DetectionUpdates();
        cameraPreview.setFrameListener(frame -> {
            // A tap copies the next frame before CameraX releases it, without checking pose again.
            //
            // 按下快门后取下一帧，不再复核角度。须在 CameraX 释放该帧前完成转换。
            if (takePhoto.getAndSet(false)) {
                Bitmap image = frame.toBitmap();
                runOnUiThread(() -> {
                    if (cameraPreview.isCameraReady()) photo.setImageBitmap(image);
                });
            }
            HiFaceResult<FaceDetectionResult> result = sdk.processFrame(frame, config);
            if (updates.shouldPost(result)) {
                results.postValue(result);
            }
        });
    }

    // Only the serial camera analyzer uses this state. Keep the first empty result to erase old boxes.
    //
    // 仅在相机串行分析线程使用。第一帧空结果负责清掉旧框，跳过的帧不能覆盖待绘制的结果。
    static final class DetectionUpdates {
        private boolean lastEmpty;

        boolean shouldPost(HiFaceResult<FaceDetectionResult> result) {
            if (result.isFailure()) {
                return DemoErrorUi.isAccessError(result.requireError());
            }
            boolean empty = result.requireValue().getFaces().isEmpty();
            boolean post = !empty || !lastEmpty;
            lastEmpty = empty;
            return post;
        }
    }

    static boolean isFrontal(@Nullable DetectedFace.HeadPose pose) {
        return pose != null && Math.abs(pose.getPitch()) < 20
                && Math.abs(pose.getYaw()) < 20 && Math.abs(pose.getRoll()) < 20;
    }

    private void showDetection(HiFaceResult<FaceDetectionResult> result) {
        if (!cameraPreview.isCameraReady()) return;
        if (result.isFailure()) {
            if (DemoErrorUi.isAccessError(result.requireError())) {
                cameraPreview.pauseAnalysis();
                clearDetection();
                overlay.setContentDescription(DemoErrorUi.messageFor(this, result.requireError()));
            }
            return;
        }
        FaceDetectionResult detection = result.requireValue();
        // The primary face comes first. Pitch, yaw and roll must each be strictly between -20° and 20°.
        //
        // 多人时只看第一张脸（主脸）。俯仰、偏航、翻滚角的绝对值都小于 20° 才启用快门。
        boolean hasFace = !detection.getFaces().isEmpty();
        shutter.setEnabled(hasFace && isFrontal(detection.getFaces().get(0).getHeadPose()));
        // The result's frame dimensions map detection coordinates onto the preview.
        overlay.updateFaces(detection, hasFace
                ? cameraPreview.analysisToPreview(detection.getImageWidth(), detection.getImageHeight()) : null);
    }

    private void clearDetection() {
        takePhoto.set(false);
        shutter.setEnabled(false);
        overlay.clear();
    }

    @Override
    protected void onStop() {
        clearDetection();
        photo.setImageDrawable(null);
        super.onStop();
    }
}
