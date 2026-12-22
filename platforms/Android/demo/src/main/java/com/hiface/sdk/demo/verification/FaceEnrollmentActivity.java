package com.hiface.sdk.demo.verification;

import android.app.Dialog;
import android.os.Bundle;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import com.hiface.sdk.capture.FaceCaptureListener;
import com.hiface.sdk.capture.FaceCaptureResult;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.camera.CameraFlowActivity;
import com.hiface.sdk.demo.ui.CaptureStatusUi;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.flow.FaceFlowProgress;

/**
 * Guided-capture integration page using the shared camera/request lifecycle. SDK handles model work and
 * capture outcomes; the page stages a confirmation preview and saves a reference only through explicit
 * confirmation.
 *
 * 使用共用相机/请求生命周期的引导采集接入页；SDK 负责模型处理及采集结果，页面生成待确认预览，参考保存仅经明确确认执行。
 */
public final class FaceEnrollmentActivity extends CameraFlowActivity {
    @Nullable
    private Dialog confirmationDialog;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        initializeCameraSdk();
    }

    /**
     * Start one guided capture request; explicitly start a new request on retry after completion.
     *
     * 开始一次 SDK 引导采集；请求完成后，重试时显式启动下一次。
     */
    @Override
    protected void startCameraFlow() {
        if (confirmationDialog != null) {
            return;
        }

        // With includeFeature=true, FaceCaptureResult.getFeature() returns the face feature code from the photo.
        //
        // true 表示从采集的照片中提取人脸特征编码，通过 FaceCaptureResult.getFeature() 返回。
        // false 仍返回对齐图，getFeature() 为 null。
        startCameraFlowRequest(() -> hiFaceSdk.capture().startCameraCapture(true, new FaceCaptureListener() {
            @Override
            public void onProgress(@NonNull FaceFlowProgress progress) {
                if (isCameraFlowRunning()) {
                    CaptureStatusUi.apply(captureOverlay, progress.getStage());
                }
            }

            @Override
            public void onResult(@NonNull FaceCaptureResult capture) {
                if (!finishCameraFlow()) {
                    return;
                }
                handleFaceCaptured(capture);
            }

            /**
             * Invalid parameters or an underlying SDK failure prevented completion, so no business outcome exists.
             *
             * 传入参数错误，SDK底层异常导致无法完成这次请求，没有形成业务结论
             */
            @Override
            public void onError(@NonNull HiFaceError error) {
                if (!finishCameraFlow()) {
                    return;
                }
                handleCaptureFailure(error);
            }
        }));
    }

    /**
     * Leave confirmation state, resume the camera, and start the next guided capture request.
     *
     * 退出确认态并恢复相机，同时开始下一次单次引导采集。
     */
    private void resumeEnrollmentCapture() {
        dismissConfirmation();
        captureOverlay.setStatusText(R.string.capture_face_guide);
        startCameraFlow();
    }

    /**
     * Build a confirmation preview from the immutable capture and enter enrollment confirmation state.
     *
     * 从不可变抓拍样本创建确认预览，并切换到录入确认状态。
     */
    private void handleFaceCaptured(@NonNull FaceCaptureResult capture) {
        // CameraX mirrors front-camera PreviewView like a selfie, while SDK captures remain unmirrored. Mirror
        // only the confirmation display, preserving Bitmap pixels and face features.
        //
        // CameraX 前摄 PreviewView 默认按自拍镜像显示；SDK 抓拍结果保持未镜像坐标。
        // 仅镜像确认页的显示，使其与实时预览一致，不修改 Bitmap 和人脸特征。
        boolean mirrorForDisplay = cameraPreview.isFrontCamera();
        confirmationDialog = ReferenceConfirmation.show(this, capture, mirrorForDisplay,
                this::resumeEnrollmentCapture, () -> {
                    setResult(RESULT_OK);
                    finish();
                });
    }

    /**
     * Host-created dialogs are outside the SDK; the screen closes them and releases preview Bitmaps.
     *
     * 直接创建的宿主 Dialog 不属于 SDK，由页面统一关闭并触发预览 Bitmap 回收。
     */
    private void dismissConfirmation() {
        Dialog dialog = confirmationDialog;
        confirmationDialog = null;
        if (dialog != null && dialog.isShowing()) {
            dialog.dismiss();
        }
    }

    private void handleCaptureFailure(@NonNull HiFaceError error) {
        captureOverlay.setStatusText(R.string.enroll_capture_failed);
        AlertDialog.Builder builder = new AlertDialog.Builder(this)
                .setMessage(DemoErrorUi.messageFor(this, error))
                .setNegativeButton(R.string.verification_close, (dialog, which) -> finish())
                .setCancelable(false);
        if (DemoErrorUi.isRetryable(error)) {
            builder.setPositiveButton(R.string.verification_retry,
                    (dialog, which) -> resumeEnrollmentCapture());
        }
        confirmationDialog = builder.show();
    }

    @Override
    protected void onDestroy() {
        dismissConfirmation();
        super.onDestroy();
    }
}
