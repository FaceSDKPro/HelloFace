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

/** Both recognition screens return the SDK outcome and optionally save its read-only MP4. */
public abstract class RecognitionCameraActivity extends CameraFlowActivity implements FaceFlowListener {
    private long actionTimeoutMillis;
    private PendingVideo pendingVideo;
    private final ActivityResultLauncher<String> saveVideo = registerForActivityResult(
            new ActivityResultContracts.CreateDocument("video/mp4"), this::onVideoDestination);

    /** Retain only the read-only handle while the system document picker is open. */
    public static final class PendingVideo extends ViewModel {
        private ParcelFileDescriptor video;
        private Intent result;
        @Override protected void onCleared() { closeVideo(video); }
    }

    private static void closeVideo(@Nullable ParcelFileDescriptor video) {
        if (video != null) {
            try { video.close(); } catch (IOException ignored) {}
        }
    }

    @Override
    protected void onCreate(@Nullable Bundle state) {
        super.onCreate(state);
        pendingVideo = new ViewModelProvider(this).get(PendingVideo.class);
        if (pendingVideo.result == null && state != null) pendingVideo.result = state.getParcelable("pendingVideoResult");
        if (pendingVideo.result != null) return;
        try {
            actionTimeoutMillis = configureRecognition();
        } catch (IllegalArgumentException invalidOptions) {
            completeError(getString(R.string.recognition_invalid_options));
            return;
        }
        if (isFinishing()) return;
        preparePromptSpeech();
        initializeCameraSdk();
        startCameraFlow();
    }

    @Override
    protected void onSaveInstanceState(@NonNull Bundle state) {
        super.onSaveInstanceState(state);
        if (pendingVideo.result != null) state.putParcelable("pendingVideoResult", pendingVideo.result);
    }

    @Override
    protected final void startCameraFlow() {
        if (pendingVideo != null && pendingVideo.result == null) startCameraFlowRequest(this::startRecognition);
    }

    protected abstract long configureRecognition();
    protected abstract FaceRequest startRecognition();
    protected abstract String resultMessage(FaceFlowResult result);

    @Override
    public final void onProgress(@NonNull FaceFlowProgress progress) {
        renderVerificationProgress(progress, actionTimeoutMillis);
    }

    @Override
    public final void onError(@NonNull HiFaceError error) {
        if (finishCameraFlow()) completeError(DemoErrorUi.messageFor(this, error));
    }

    protected final void completeError(String message) {
        complete(RecognitionFlowContract.result(message, RecognitionFlowContract.ERROR));
    }

    @Override
    public final void onResult(@NonNull FaceFlowResult result) {
        ParcelFileDescriptor video = result.getVideo();
        if (!finishCameraFlow(true)) {
            closeVideo(video);
            return;
        }
        String message = resultMessage(result);
        Float score = result.getLivenessScore();
        if (score != null) message = getString(R.string.liveness_score_format, message, score);
        Intent data = RecognitionFlowContract.result(message, result);
        if (video == null) {
            complete(data);
            return;
        }
        pendingVideo.video = video;
        pendingVideo.result = data;
        try {
            saveVideo.launch("HiFace-" + System.currentTimeMillis() + ".mp4");
        } catch (ActivityNotFoundException unavailable) {
            onVideoDestination(null);
        }
    }

    private void onVideoDestination(@Nullable Uri destination) {
        ParcelFileDescriptor video = pendingVideo.video;
        Intent result = pendingVideo.result;
        pendingVideo.video = null;
        pendingVideo.result = null;
        if (destination == null || video == null) {
            closeVideo(video);
        } else {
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
        complete(result);
    }

    private void complete(@Nullable Intent result) {
        if (result != null) setResult(RESULT_OK, result);
        finish();
    }
}
