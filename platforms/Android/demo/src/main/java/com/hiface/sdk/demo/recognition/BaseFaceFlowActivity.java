package com.hiface.sdk.demo.recognition;

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import androidx.activity.OnBackPressedCallback;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.camera.CameraFlowActivity;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.flow.FaceFlowListener;
import com.hiface.sdk.flow.FaceFlowProgress;
import com.hiface.sdk.flow.FaceFlowResult;
import java.io.File;
import java.io.IOException;

/**
 * Base Activity for the Demo's one-shot liveness and 1:1 verification flows.
 *
 * Subclasses configure/start the SDK request and format its message. This class returns the SDK outcome
 * with a private file path when the optional MP4 is saved.
 *
 * BaseFaceFlowActivity 是 Demo 的单次活体与 1:1 验证流程共用的 Activity 基类。
 *
 * 子类负责配置、启动 SDK 请求和格式化结果文案；有录像时保存到应用私有目录并随业务终态返回路径。
 */
public abstract class BaseFaceFlowActivity extends CameraFlowActivity implements FaceFlowListener {
    private long actionTimeoutMillis;
    private final OnBackPressedCallback savingBack = new OnBackPressedCallback(false) {
        @Override public void handleOnBackPressed() {
            // The completed flow will return as soon as the pending write resolves.
        }
    };

    @Override
    protected void onCreate(@Nullable Bundle state) {
        super.onCreate(state);
        captureOverlay.emphasizeStatusText();
        getOnBackPressedDispatcher().addCallback(this, savingBack);
        findViewById(R.id.backButton).setOnClickListener(view -> getOnBackPressedDispatcher().onBackPressed());
        try {
            actionTimeoutMillis = configureFlow();
        } catch (IllegalArgumentException invalidOptions) {
            completeError(getString(R.string.recognition_invalid_options));
            return;
        }
        if (isFinishing()) return;
        preparePromptSpeech();
        initializeCameraSdk();
        startCameraFlow();
    }

    /**
     * Camera readiness may trigger this repeatedly. A completed flow awaiting its save cannot restart.
     *
     * 相机就绪事件可能多次触发；已完成且等待保存的流程不再重新启动。
     */
    @Override
    protected final void startCameraFlow() {
        if (!savingBack.isEnabled()) startCameraFlowRequest(this::startFlow);
    }

    /**
     * Validate this run's inputs and return the action timeout used by the progress UI.
     *
     * 校验本轮流程参数，并返回进度 UI 展示动作倒计时所需的超时时间。
     */
    protected abstract long configureFlow();

    /**
     * Start one SDK request; CameraFlowActivity owns its cancellation and prevents overlapping starts.
     *
     * 启动一次 SDK 请求；CameraFlowActivity 统一持有请求、处理取消并避免重复启动。
     */
    protected abstract FaceRequest startFlow();

    /**
     * Format the SDK outcome for display; scores and optional media do not replace its pass/fail decision.
     *
     * 根据 SDK 业务终态生成展示文案；分数或可选照片、视频不能代替 SDK 的通过与拒绝判定。
     */
    protected abstract String resultMessage(FaceFlowResult result);

    /**
     * Let the parent render progress only while the screen's request is active.
     *
     * 由父类仅在当前页面请求仍活动时更新引导、倒计时与语音提示。
     */
    @Override
    public final void onProgress(@NonNull FaceFlowProgress progress) {
        renderFlowProgress(progress, actionTimeoutMillis);
    }

    /**
     * Return technical failures through the same navigation contract, ignoring callbacks after completion/cancellation.
     *
     * 技术错误通过同一页面结果协议返回；流程已完成或已取消时，忽略后续回调。
     */
    @Override
    public final void onError(@NonNull HiFaceError error) {
        if (finishCameraFlow()) completeError(DemoErrorUi.messageFor(this, error));
    }

    /**
     * Mark a technical failure as ERROR rather than treating it as an SDK business rejection.
     *
     * 将技术失败标记为 ERROR，与 SDK 正常完成但拒绝通过的业务结果区分。
     */
    protected final void completeError(String message) {
        complete(FaceFlowContract.result(message, FaceFlowContract.ERROR));
    }

    /**
     * End the request before saving the optional recording. Recording is off by default.
     *
     * 先终结请求，再保存可选录像。默认不录制。
     */
    @Override
    public final void onResult(@NonNull FaceFlowResult result) {
        ParcelFileDescriptor video = result.getVideo();
        if (!finishCameraFlow(true)) {
            // Late/duplicate callbacks may still carry a descriptor, so discard it explicitly.
            //
            // 过期或重复回调仍可能携带句柄，必须显式释放，避免资源泄漏。
            closeVideo(video);
            return;
        }
        String message = resultMessage(result);
        Float score = result.getLivenessScore();
        // No liveness step means no score; do not display an invented zero.
        //
        // 未执行活体步骤时分数为空，不把缺失分数显示成 0。
        if (score != null) message = getString(R.string.liveness_score_format, message, score);
        Intent data = FaceFlowContract.result(message, result);
        if (!result.isPassed() || !getIntent().getBooleanExtra(FaceFlowContract.RECORD_VIDEO, false)) {
            closeVideo(video);
            complete(data);
        } else if (video == null) {
            complete(FaceFlowContract.withVideoSave(data, null));
        } else {
            saveVideo(data, video);
        }
    }

    /**
     * Save in the background and return the path once the MP4 is readable. This Demo does not carry
     * the result across Activity recreation. Production integrations should handle screen rotation
     * while the video is being saved so the recreated screen can receive the original save result.
     *
     * 后台保存 MP4，文件可读后返回路径。Demo 不跨 Activity 重建保留保存结果。
     * 正式接入时应处理视频正在保存时屏幕旋转的情况，确保重建后的页面能收到原任务的保存结果。
     */
    private void saveVideo(Intent data, ParcelFileDescriptor video) {
        savingBack.setEnabled(true);
        Context app = getApplicationContext();
        new Thread(() -> {
            File target = FaceFlowVideoStore.newDestination(app);
            File saved = FaceFlowVideoStore.save(video, target) ? target : null;
            runOnUiThread(() -> {
                if (!isFinishing() && !isDestroyed()) {
                    complete(FaceFlowContract.withVideoSave(data, saved));
                }
            });
        }, "HiFace-Demo-SaveVideo").start();
    }

    /**
     * Release an unused descriptor without replacing the SDK outcome if closing fails.
     *
     * 释放不再使用的句柄；关闭异常不覆盖 SDK 已形成的业务结果。
     */
    private static void closeVideo(@Nullable ParcelFileDescriptor video) {
        if (video != null) {
            try { video.close(); } catch (IOException ignored) {}
        }
    }

    /**
     * RESULT_OK means a result was returned; callers must inspect STATUS to distinguish pass, rejection, and error.
     *
     * RESULT_OK 仅表示已返回结果；调用方仍须读取 STATUS，区分通过、业务拒绝与技术错误。
     */
    private void complete(@NonNull Intent result) {
        savingBack.setEnabled(false);
        setResult(RESULT_OK, result);
        finish();
    }
}
