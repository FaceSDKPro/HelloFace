package com.hiface.sdk.demo.camera;

import android.os.Bundle;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.lifecycle.Lifecycle;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.ui.DemoPromptSpeech;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import com.hiface.sdk.demo.ui.FaceCaptureOverlayView;
import com.hiface.sdk.demo.ui.FaceFlowUi;
import com.hiface.sdk.flow.FaceFlowProgress;
import java.util.Locale;

/**
 * Shared Android camera/request lifecycle for capture, liveness, and verification. This layer binds
 * CameraPreviewFragment to a lifecycle-owned SDK and controls frame admission, prompts, and cancellation;
 * BaseFaceFlowActivity adds the common terminal-result contract.
 *
 * Subclasses prepare their inputs before initializeCameraSdk() and start work through
 * startCameraFlowRequest(). SDK readiness and outcomes remain SDK responsibilities, while this class
 * prevents overlapping page requests.
 *
 * 采集、活体和验证共用的 Android 相机/请求生命周期层；将 CameraPreviewFragment 连接到绑定页面生命周期的 SDK，管理送帧、提示与取消，BaseFaceFlowActivity 再补充统一终态返回协议。
 *
 * 子类先准备参数，再调用 initializeCameraSdk()，并经 startCameraFlowRequest() 启动；SDK 自行处理就绪与终态，本类防止页面请求重叠。
 */
public abstract class CameraFlowActivity extends CameraBrightnessActivity {
    protected CameraPreviewFragment cameraPreview;
    protected FaceCaptureOverlayView captureOverlay;
    protected HiFaceSdk hiFaceSdk;
    private final CameraFlowRequest flow = new CameraFlowRequest();
    private DemoPromptSpeech promptSpeech;
    private String currentSpeechPrompt;
    private boolean resumed;

    @Override
    protected void onCreate(@Nullable Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.activity_face_capture);
        DemoWindowInsets.applyToContent(this);
        findViewById(R.id.backButton).setOnClickListener(v -> finish());
        cameraPreview = CameraPreviewFragment.require(getSupportFragmentManager(), R.id.cameraPreview);
        cameraPreview.enableGuidedPreview();
        captureOverlay = findViewById(R.id.captureOverlay);
        cameraPreview.setCameraReadyListener(this::startCameraFlow);
    }

    /**
     * Create one lifecycle-bound SDK after the subclass has validated inputs, then attach synchronous
     * frame delivery. Do not create another SDK on each camera-ready callback; the lifecycle binding
     * closes this instance on destruction.
     *
     * 子类完成参数校验后创建一份绑定生命周期的 SDK，再连接同步送帧；相机就绪回调不能反复创建 SDK，页面销毁时由生命周期绑定关闭。
     */
    protected final void initializeCameraSdk() {
        if (hiFaceSdk != null) {
            return;
        }
        hiFaceSdk = HiFaceSdk.builder(this).lifecycleOwner(this).build();
        cameraPreview.setFrameListener(hiFaceSdk::processFrame, false);
    }

    /** Called when the camera is ready or the user retries. */
    protected abstract void startCameraFlow();

    protected final void preparePromptSpeech() {
        promptSpeech = new DemoPromptSpeech(this, Locale.forLanguageTag(getString(R.string.liveness_speech_locale)));
    }

    /**
     * Render progress shared by standalone liveness and 1:1 verification while this request is active.
     * The SDK decides the outcome; this method only updates guidance, speech, and the visual countdown.
     *
     * 当前请求活动时展示独立活体与 1:1 验证共用的进度；SDK 决定终态，此方法仅更新引导、语音及可视倒计时。
     */
    protected final void renderFlowProgress(@NonNull FaceFlowProgress progress, long actionTimeoutMillis) {
        if (!isCameraFlowRunning() || isFinishing()) {
            return;
        }
        currentSpeechPrompt = FaceFlowUi.renderFlowProgress(captureOverlay, progress, actionTimeoutMillis);
        if (resumed && promptSpeech != null) {
            promptSpeech.speak(currentSpeechPrompt);
        }
    }

    /**
     * Admit a single request only after SDK creation, camera readiness, and STARTED lifecycle state.
     * CameraFlowRequest reserves ownership during a potentially synchronous SDK callback; enable analysis
     * only if the returned handle still belongs to this start.
     *
     * 仅在 SDK 已创建、相机就绪且生命周期至少 STARTED 时接纳一个请求；CameraFlowRequest 在可能同步回调的 SDK 启动期间预占所有权，仅句柄仍归属本次启动时开启分析。
     */
    protected final void startCameraFlowRequest(CameraFlowRequest.Starter starter) {
        if (hiFaceSdk == null || flow.isActive() || isFinishing() || !cameraPreview.isCameraReady()
                || !getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.STARTED)) {
            return;
        }
        try {
            if (flow.start(() -> {
                captureOverlay.resetCountdown();
                return starter.start();
            })) {
                cameraPreview.resumeAnalysis();
            }
        } catch (RuntimeException | Error error) {
            if (!flow.isActive()) {
                stopCameraFlow();
            }
            throw error;
        }
    }

    protected final boolean isCameraFlowRunning() {
        return flow.isActive();
    }

    /** Ignore duplicate callbacks and pause frames before showing the result. */
    protected final boolean finishCameraFlow() {
        return finishCameraFlow(false);
    }

    /**
     * Pause SDK input and consume active-request ownership once before showing a terminal result. Return
     * false for an already finished/cancelled callback; finishSpeech allows a foreground terminal prompt
     * to finish before speech ownership is released.
     *
     * 展示终态前暂停 SDK 输入，并仅消费一次活动请求所有权；已完成/取消的回调返回 false，finishSpeech 允许前台的结束语音完成后释放语音持有关系。
     */
    protected final boolean finishCameraFlow(boolean finishSpeech) {
        cameraPreview.pauseAnalysis();
        if (!flow.finish()) {
            return false;
        }
        captureOverlay.finishCountdown();
        if (finishSpeech && resumed && !isFinishing() && promptSpeech != null) {
            promptSpeech.finish();
            promptSpeech = null;
        }
        clearSpeechPrompt();
        return true;
    }

    /**
     * Stop analysis before cancelling the request and clearing prompt/countdown state. Camera preview has
     * its own fragment lifecycle; cancelling business work does not by itself release that fragment.
     *
     * 先停止分析，再取消请求并清除提示/倒计时；相机预览有独立 Fragment 生命周期，取消业务不等于释放该 Fragment。
     */
    private void stopCameraFlow() {
        cameraPreview.pauseAnalysis();
        flow.cancel();
        clearSpeechPrompt();
        captureOverlay.resetCountdown();
    }

    private void clearSpeechPrompt() {
        currentSpeechPrompt = null;
        if (promptSpeech != null) {
            promptSpeech.stop();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        resumed = true;
        // Progress is delivered on stage changes, so an already visible prompt may not be sent again.
        if (promptSpeech != null && isCameraFlowRunning() && !isFinishing()) {
            promptSpeech.speak(currentSpeechPrompt);
        }
    }

    @Override
    protected void onPause() {
        resumed = false;
        if (promptSpeech != null) {
            promptSpeech.stop();
        }
        super.onPause();
    }

    /**
     * Cancel background business work while leaving completed result/confirmation state in the screen.
     * Foreground camera readiness may start a fresh request only when the subclass permits it.
     *
     * 退后台取消业务任务，页面保留已完成结果/确认状态；回前台后仍须由子类允许，才能在相机就绪时启动新请求。
     */
    @Override
    protected void onStop() {
        stopCameraFlow();
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        if (promptSpeech != null) {
            promptSpeech.close();
        }
        super.onDestroy();
    }
}
