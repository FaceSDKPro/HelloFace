package com.hiface.sdk.demo.recognition;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.widget.Toast;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.lifecycle.ViewModel;
import androidx.lifecycle.ViewModelProvider;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.camera.CameraFlowActivity;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.flow.FaceFlowListener;
import com.hiface.sdk.flow.FaceFlowProgress;
import com.hiface.sdk.flow.FaceFlowResult;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Base Activity for the Demo's one-shot liveness and 1:1 verification flows.
 *
 * Subclasses configure/start the SDK request and format its message. This class returns the SDK outcome
 * and optionally saves the read-only MP4 after the user chooses a document destination.
 *
 * Demo 的单次活体与 1:1 验证流程共用的 Activity 基类。
 *
 * 子类负责配置、启动 SDK 请求和格式化结果文案；本类返回 SDK 业务终态，并在用户选择文档位置后按需保存只读 MP4。
 */
public abstract class BaseFaceFlowActivity extends CameraFlowActivity implements FaceFlowListener {
    private long actionTimeoutMillis;
    private PendingVideo pendingVideo;
    private final ActivityResultLauncher<String> saveVideo = registerForActivityResult(
            new ActivityResultContracts.CreateDocument("video/mp4"), this::onVideoDestination);

    /**
     * Retain the read-only descriptor and pending result across configuration changes while the picker is open.
     *
     * The descriptor is not persisted here; only the result Intent is restored after process death.
     *
     * 文档选择器打开期间，通过 ViewModel 保留只读句柄和待返回结果，以应对屏幕旋转等配置变更。
     *
     * 此处不持久化文件句柄；进程被回收后，仅恢复结果 Intent，不恢复该句柄。
     */
    public static final class PendingVideo extends ViewModel {
        private ParcelFileDescriptor video;
        private Intent result;
        @Override protected void onCleared() { closeVideo(video); }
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
     * Restore a pending picker result before starting another camera/SDK request.
     *
     * 先恢复尚待文档选择器返回的结果，避免页面重建时重复启动相机与 SDK 请求。
     */
    @Override
    protected void onCreate(@Nullable Bundle state) {
        super.onCreate(state);
        pendingVideo = new ViewModelProvider(this).get(PendingVideo.class);
        if (pendingVideo.result == null && state != null) pendingVideo.result = state.getParcelable("pendingVideoResult");
        if (pendingVideo.result != null) return;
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
     * Persist the result Intent, whose JPEG is bounded by RecognitionFlowContract; never persist the MP4 handle.
     *
     * 仅保存结果 Intent，其中 JPEG 大小由 RecognitionFlowContract 限制；不把 MP4 句柄写入状态 Bundle。
     */
    @Override
    protected void onSaveInstanceState(@NonNull Bundle state) {
        super.onSaveInstanceState(state);
        if (pendingVideo.result != null) state.putParcelable("pendingVideoResult", pendingVideo.result);
    }

    /**
     * Camera readiness may trigger this repeatedly; the parent admits one request, and picker state blocks a new run.
     *
     * 相机就绪事件可能多次触发；父类只接纳一个活动请求，等待文档选择器期间也不会重新识别。
     */
    @Override
    protected final void startCameraFlow() {
        if (pendingVideo != null && pendingVideo.result == null) startCameraFlowRequest(this::startFlow);
    }

    /**
     * Validate this run's inputs and return the action timeout used by the progress UI.
     *
     * 校验本轮识别参数，并返回进度 UI 展示动作倒计时所需的超时时间。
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
        renderVerificationProgress(progress, actionTimeoutMillis);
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
        complete(RecognitionFlowContract.result(message, RecognitionFlowContract.ERROR));
    }

    /**
     * End the active request and pause analysis before returning a result or opening the optional save picker.
     *
     * 先终结活动请求并暂停送帧，再返回结果或打开可选的视频保存位置选择器。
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
        Intent data = RecognitionFlowContract.result(message, result);
        if (video == null) {
            complete(data);
            return;
        }
        // Keep the descriptor out of the return Intent/Bundle; the ViewModel owns it until picker completion.
        //
        // 不将句柄放入返回 Intent 或 Bundle；在选择器结束前由 ViewModel 持有。
        pendingVideo.video = video;
        pendingVideo.result = data;
        try {
            saveVideo.launch("HiFace-" + System.currentTimeMillis() + ".mp4");
        } catch (ActivityNotFoundException unavailable) {
            onVideoDestination(null);
        }
    }

    /**
     * Close the handle on cancellation or transfer it once to a background copy task after a destination is chosen.
     *
     * After process death the handle may be absent, so skip saving and return the restored outcome.
     *
     * 用户取消时关闭句柄；选定目标后，将句柄的所有权一次性交给后台复制任务。
     *
     * 进程被回收后可能没有句柄，此时跳过视频保存并返回已恢复的业务结果。
     */
    private void onVideoDestination(@Nullable Uri destination) {
        ParcelFileDescriptor video = pendingVideo.video;
        Intent result = pendingVideo.result;
        // Clear retained ownership before finish(), so ViewModel cleanup cannot close the worker's handle.
        //
        // 在结束页面前清空 ViewModel 的持有关系，避免其清理时关闭后台任务正在读取的句柄。
        pendingVideo.video = null;
        pendingVideo.result = null;
        if (destination == null || video == null) {
            closeVideo(video);
        } else {
            // Capture only the application Context; the save task may outlive this Activity.
            //
            // 仅持有 Application Context，避免后台保存任务延长 Activity 的生命周期。
            Context app = getApplicationContext();
            new Thread(() -> {
                try (InputStream in = new ParcelFileDescriptor.AutoCloseInputStream(video);
                     OutputStream out = app.getContentResolver().openOutputStream(destination, "w")) {
                    if (out == null) throw new IOException("Cannot open selected document");
                    byte[] buffer = new byte[16384];
                    int n;
                    while ((n = in.read(buffer)) != -1) out.write(buffer, 0, n);
                } catch (IOException | RuntimeException failed) {
                    ContextCompat.getMainExecutor(app).execute(() -> Toast.makeText(app, R.string.recognition_video_save_failed, Toast.LENGTH_SHORT).show());
                }
            }, "HiFace-Demo-SaveVideo").start();
        }
        // Return immediately; a storage failure only shows a notice and does not change the SDK outcome.
        //
        // 立即返回识别结果；后续保存失败仅提示用户，不改变 SDK 的业务终态。
        complete(result);
    }

    /**
     * RESULT_OK means a result was returned; callers must inspect STATUS to distinguish pass, rejection, and error.
     *
     * RESULT_OK 仅表示已返回结果；调用方仍须读取 STATUS，区分通过、业务拒绝与技术错误。
     */
    private void complete(@Nullable Intent result) {
        if (result != null) setResult(RESULT_OK, result);
        finish();
    }
}
