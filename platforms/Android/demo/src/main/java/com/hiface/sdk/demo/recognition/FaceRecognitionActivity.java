package com.hiface.sdk.demo.recognition;

import android.app.Dialog;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import android.widget.VideoView;
import androidx.activity.result.ActivityResult;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.widget.SwitchCompat;
import androidx.core.content.ContextCompat;
import androidx.core.view.OneShotPreDrawListener;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.ViewModel;
import androidx.lifecycle.ViewModelProvider;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.comparison.FacePhotoPicker;
import com.hiface.sdk.demo.liveness.FaceLivenessActivity;
import com.hiface.sdk.demo.storage.FacePhotoStore;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import com.hiface.sdk.demo.verification.FaceEnrollmentActivity;
import com.hiface.sdk.demo.verification.FaceFeatureStore;
import com.hiface.sdk.demo.verification.FaceVerificationActivity;
import com.hiface.sdk.demo.verification.ReferenceConfirmation;
import com.hiface.sdk.flow.FaceAction;
import java.io.File;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Recognition-menu UI holding separate verification/liveness option drafts, confirmed references, and
 * inline results. Launch camera flows in child Activities; album extraction stages a sample for explicit
 * confirmation.
 *
 * 识别主页，保存独立的验证/活体选项草稿、已确认基准及行内结果；相机流程交给子 Activity，相册提取仅暂存样本供明确确认。
 */
public final class FaceRecognitionActivity extends AppCompatActivity {
    // Independent drafts for 1:1 verification and standalone liveness.
    private Options verification, liveness;
    private FacePhotoPicker picker;
    // Create the photo SDK on first selection and bind it to this Activity's lifecycle.
    private HiFaceSdk photoSdk;
    // Cancel a pending extraction when this screen stops.
    private FaceRequest photoRequest;
    // The shared confirmation holds the album sample until the user saves or dismisses it.
    private Dialog photoConfirmation;
    private AlertDialog videoDialog;
    private RecyclerView references;
    private TextView referenceHint;
    private FaceReferenceAdapter referenceAdapter;
    private final FaceFeatureStore referenceStore = new FaceFeatureStore();
    private View resultCard;
    private ImageView resultFrame;
    // Keep the XML limits in physical pixels after the view is resized to fit the image.
    private int resultFrameMaxWidth, resultFrameMaxHeight;
    private ResultPreview resultPreview;
    private String resultMessage, resultStatus;
    private final ActivityResultLauncher<Intent> cameraFlow = registerForActivityResult(
            new ActivityResultContracts.StartActivityForResult(), this::onCameraResult);
    private final ActivityResultLauncher<Intent> enrollment = registerForActivityResult(
            new ActivityResultContracts.StartActivityForResult(), ignored -> refreshReferences(true));

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.activity_face_recognition);
        DemoWindowInsets.applyToContent(this);
        findViewById(R.id.recognitionContent).requestFocus();
        findViewById(R.id.backButton).setOnClickListener(view -> finish());
        resultCard = findViewById(R.id.recognitionResult);
        resultFrame = findViewById(R.id.resultFrame);
        resultFrameMaxWidth = resultFrame.getLayoutParams().width;
        resultFrameMaxHeight = resultFrame.getLayoutParams().height;
        resultPreview = new ViewModelProvider(this).get(ResultPreview.class);
        verification = new Options(findViewById(R.id.verificationOptions), false, state, "verification.");
        liveness = new Options(findViewById(R.id.livenessOptions), true, state, "liveness.");
        picker = new FacePhotoPicker(this, FacePhotoPicker.IMAGE_SEARCH_MAX_DIMENSION_PX);
        findViewById(R.id.albumReference).setOnClickListener(view -> pickReference());
        references = findViewById(R.id.referenceList);
        referenceHint = findViewById(R.id.referenceHint);
        references.setLayoutManager(new LinearLayoutManager(this, RecyclerView.HORIZONTAL, false));
        referenceAdapter = new FaceReferenceAdapter(id -> launchCameraFlow(
                new Intent(this, FaceVerificationActivity.class).putExtra(FaceFlowContract.FACE_ID, id),
                verification), this::confirmDeleteReference);
        references.setAdapter(referenceAdapter);
        findViewById(R.id.addReference).setOnClickListener(
                view -> enrollment.launch(new Intent(this, FaceEnrollmentActivity.class)));
        findViewById(R.id.startLiveness).setOnClickListener(view -> launchCameraFlow(
                new Intent(this, FaceLivenessActivity.class), liveness));
        if (state != null) {
            resultMessage = state.getString("resultMessage");
            resultStatus = state.getString("resultStatus");
        }
        renderResult();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshReferences(false);
    }

    // Allow thumbnail reload on confirmed writes, including updates that keep the same Face ID.
    private void refreshReferences(boolean reloadPhotos) {
        if (references == null || isDestroyed()) {
            return;
        }
        List<String> ids = referenceStore.getFaceIds();
        if (referenceAdapter.update(ids, reloadPhotos)) {
            references.scrollToPosition(0);
        }
        references.setVisibility(ids.isEmpty() ? View.GONE : View.VISIBLE);
        referenceHint.setText(defaultReferenceHint());
    }

    private String defaultReferenceHint() {
        return getString(referenceAdapter.getItemCount() == 0
                ? R.string.recognition_no_reference : R.string.recognition_tap_reference);
    }

    // Disable repeat album selection until the picker or extraction resolves.
    private void pickReference() {
        findViewById(R.id.albumReference).setEnabled(false);
        picker.pick(new FacePhotoPicker.Callback() {
            @Override
            public void onPicked(Bitmap photo) {
                try {
                    if (getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.STARTED)) {
                        extractReference(photo);
                    } else {
                        finishPhotoSelection(defaultReferenceHint());
                    }
                } finally {
                    photo.recycle(); // The SDK snapshots the pixels before returning the request.
                }
            }

            @Override
            public void onCanceled() {
                finishPhotoSelection(defaultReferenceHint());
            }

            @Override
            public void onError(Throwable error) {
                finishPhotoSelection(getString(R.string.face_compare_photo_failed));
            }
        });
    }

    /**
     * Extract an album candidate through the page-owned SDK, require exactly one detection, and show
     * ReferenceConfirmation only for a successful sample. Extraction does not save the feature; the
     * confirmation component owns that explicit action.
     *
     * 通过页面持有的 SDK 提取相册候选，要求检测结果恰有一张脸，且仅成功样本进入 ReferenceConfirmation；提取不保存特征，保存由确认组件明确执行。
     */
    private void extractReference(Bitmap photo) {
        if (photoSdk == null) {
            photoSdk = HiFaceSdk.builder(this).lifecycleOwner(this).build();
        }
        referenceHint.setText(R.string.image_search_processing);
        photoRequest = photoSdk.capture().facesFromBitmap(photo, result -> {
            photoRequest = null;
            if (result.isFailure()) {
                finishPhotoSelection(DemoErrorUi.messageFor(this, result.requireError()));
                return;
            }
            var faces = result.requireValue();
            // Count all detections before inspecting their individual extraction results.
            if (faces.size() != 1) {
                finishPhotoSelection(getString(R.string.enroll_single_photo));
                return;
            }
            var captured = faces.get(0).getCapture();
            if (captured.isFailure()) {
                finishPhotoSelection(DemoErrorUi.messageFor(this, captured.requireError()));
                return;
            }
            finishPhotoSelection(defaultReferenceHint());
            photoConfirmation = ReferenceConfirmation.show(this, captured.requireValue(), false,
                    this::pickReference, () -> refreshReferences(true));
            photoConfirmation.setCancelable(true);
        });
    }

    private void finishPhotoSelection(String message) {
        findViewById(R.id.albumReference).setEnabled(true);
        referenceHint.setText(message);
    }

    @Override
    protected void onStop() {
        if (videoDialog != null) {
            videoDialog.dismiss();
        }
        if (photoRequest != null) {
            photoRequest.cancel();
            photoRequest = null;
            finishPhotoSelection(defaultReferenceHint());
        }
        super.onStop();
    }

    /**
     * Validate the selected draft before clearing the old result, then snapshot actions/silent-liveness
     * options into the camera Intent. The launched child owns its camera request and returns through
     * FaceFlowContract.
     *
     * 先校验所选草稿，再清除旧结果，将动作/静默活体选项固定到相机 Intent；子页持有相机请求，并经 FaceFlowContract 返回。
     */
    private void launchCameraFlow(Intent intent, Options options) {
        List<FaceAction> actions = options.actionsForLaunch();
        if (actions == null) {
            return;
        }
        resultMessage = resultStatus = null;
        resultPreview.bitmap = null;
        renderResult();
        cameraFlow.launch(FaceFlowContract.configure(intent, actions, options.silentEnabled()));
    }

    /**
     * Read the returned display text, explicit status, and bounded optional JPEG; RESULT_OK is transport
     * success rather than recognition acceptance. A back/cancelled child without payload becomes CANCELED,
     * then the page scrolls to the latest result after layout.
     *
     * 读取返回文案、明确状态及受限的可选 JPEG；RESULT_OK 表示页面返回成功，不等于识别通过。子页返回/取消且无数据时记为 CANCELED，待布局完成再滚动到最新结果。
     */
    private void onCameraResult(ActivityResult result) {
        Intent data = result.getData();
        String savedVideoPath = null;
        if (result.getResultCode() == RESULT_OK && data != null) {
            resultMessage = data.getStringExtra(FaceFlowContract.MESSAGE);
            resultStatus = data.getStringExtra(FaceFlowContract.STATUS);
            resultPreview.bitmap = FaceFlowContract.readPreview(data, resultFrameMaxWidth, resultFrameMaxHeight);
            String videoStatus = data.getStringExtra(FaceFlowContract.VIDEO_SAVE_STATUS);
            if (FaceFlowContract.VIDEO_SAVED.equals(videoStatus)) {
                // The host can open this file for an upload as soon as the result arrives.
                savedVideoPath = data.getStringExtra(FaceFlowContract.VIDEO_PATH);
            } else if (FaceFlowContract.VIDEO_SAVE_FAILED.equals(videoStatus)) {
                Toast.makeText(this, R.string.recognition_video_save_failed, Toast.LENGTH_SHORT).show();
            }
        } else {
            resultMessage = getString(R.string.recognition_canceled);
            resultStatus = FaceFlowContract.CANCELED;
            resultPreview.bitmap = null;
        }
        renderResult();
        findViewById(R.id.recognitionContent).requestFocus();
        ScrollView scroll = findViewById(R.id.main);
        // Wait for the image layout and bring the result into view on short screens.
        OneShotPreDrawListener.add(scroll, () -> {
            if (resultCard.isShown()) {
                scroll.smoothScrollTo(0, resultCard.getTop());
            }
        });
        if (savedVideoPath != null) {
            askToPreviewVideo(savedVideoPath);
        }
    }

    private void askToPreviewVideo(String path) {
        AlertDialog prompt = new AlertDialog.Builder(this)
                .setMessage(R.string.recognition_video_saved_prompt)
                .setNegativeButton(R.string.recognition_video_skip, null)
                .setPositiveButton(R.string.recognition_video_preview, (dialog, which) -> previewVideo(path))
                .create();
        prompt.setOnDismissListener(dialog -> {
            if (videoDialog == prompt) videoDialog = null;
        });
        videoDialog = prompt;
        prompt.show();
    }

    private void previewVideo(String path) {
        if (!new File(path).isFile()) {
            Toast.makeText(this, R.string.recognition_video_preview_failed, Toast.LENGTH_SHORT).show();
            return;
        }
        FrameLayout container = new FrameLayout(this);
        container.setBackgroundColor(Color.BLACK);
        VideoView player = new VideoView(this);
        int heightDp = Math.min(300, getResources().getConfiguration().screenHeightDp / 2);
        int height = Math.round(heightDp * getResources().getDisplayMetrics().density);
        container.addView(player, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                height, Gravity.CENTER));

        AlertDialog preview = new AlertDialog.Builder(this)
                .setTitle(R.string.recognition_video_preview)
                .setView(container)
                .setPositiveButton(android.R.string.ok, null)
                .create();
        preview.setOnDismissListener(dialog -> {
            player.stopPlayback();
            if (videoDialog == preview) videoDialog = null;
        });
        player.setOnErrorListener((media, what, extra) -> {
            Toast.makeText(this, R.string.recognition_video_preview_failed, Toast.LENGTH_SHORT).show();
            preview.dismiss();
            return true;
        });
        videoDialog = preview;
        preview.show();
        player.setVideoPath(path);
        player.start();
    }

    private void confirmDeleteReference(String faceId) {
        new AlertDialog.Builder(this)
                .setTitle(R.string.search_ui_delete_title)
                .setMessage(getString(R.string.search_ui_delete_message, faceId))
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.search_ui_delete_confirm, (dialog, which) -> {
                    FacePhotoStore.execute(() -> {
                        boolean removed = referenceStore.remove(getApplicationContext(), faceId);
                        runOnUiThread(() -> {
                            refreshReferences(true);
                            if (!removed && !isDestroyed()) {
                                Toast.makeText(this, R.string.reference_delete_failed, Toast.LENGTH_SHORT).show();
                            }
                        });
                    });
                })
                .show();
    }

    private void renderResult() {
        Bitmap frame = resultMessage == null ? null : resultPreview.bitmap;
        if (frame != null) {
            // Size the view to the fitted photo so the card padding reaches the visible image edge.
            float scale = Math.min((float) resultFrameMaxWidth / frame.getWidth(),
                    (float) resultFrameMaxHeight / frame.getHeight());
            ViewGroup.LayoutParams size = resultFrame.getLayoutParams();
            size.width = Math.max(1, Math.round(frame.getWidth() * scale));
            size.height = Math.max(1, Math.round(frame.getHeight() * scale));
            resultFrame.setLayoutParams(size);
        }
        resultFrame.setImageDrawable(frame == null ? null : new BitmapDrawable(getResources(), frame));
        resultFrame.setVisibility(frame == null ? View.GONE : View.VISIBLE);
        resultCard.setVisibility(resultMessage == null ? View.GONE : View.VISIBLE);
        if (resultMessage == null) {
            return;
        }
        TextView summary = findViewById(R.id.resultSummary);
        boolean passed = FaceFlowContract.PASSED.equals(resultStatus);
        boolean canceled = FaceFlowContract.CANCELED.equals(resultStatus);
        summary.setTextColor(ContextCompat.getColor(this, passed ? R.color.content_accent
                : canceled ? R.color.content_text_secondary : R.color.content_error));
        summary.setText(resultMessage);
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        verification.save(state);
        liveness.save(state);
        state.putString("resultMessage", resultMessage);
        state.putString("resultStatus", resultStatus);
        super.onSaveInstanceState(state);
    }

    @Override
    protected void onDestroy() {
        picker.close();
        if (photoConfirmation != null) {
            photoConfirmation.dismiss();
        }
        if (referenceAdapter != null) {
            referenceAdapter.close();
        }
        super.onDestroy();
    }

    /**
     * Retain a decoded terminal-frame preview in memory across Activity recreation without putting its
     * Bitmap into saved-state Bundles.
     *
     * Activity 重建期间仅在内存保留解码后的结束帧预览，不将 Bitmap 写入状态 Bundle。
     */
    public static final class ResultPreview extends ViewModel {
        private Bitmap bitmap;
    }

    private static final FaceAction[] ACTION_ORDER = {
            FaceAction.BLINK, FaceAction.MOUTH_OPEN, FaceAction.SHAKE_HEAD, FaceAction.NOD_HEAD
    };

    /**
     * One mode's editable action/silent-liveness controls and saved draft prefix. Validate actions
     * before creating the immutable next-run Intent payload.
     *
     * 单个模式的动作/静默活体控件及状态草稿前缀；先校验动作，再创建固定的下一轮 Intent 参数。
     */
    private final class Options {
        final SwitchCompat silent, enabled;
        final CheckBox[] choices;
        final View root;
        final boolean standalone;
        final String statePrefix;

        Options(View root, boolean standalone, Bundle state, String prefix) {
            this.root = root;
            this.standalone = standalone;
            statePrefix = prefix;
            silent = root.findViewById(R.id.silentSwitch);
            enabled = root.findViewById(R.id.actionsSwitch);
            choices = new CheckBox[]{root.findViewById(R.id.blinkChoice), root.findViewById(R.id.mouthChoice),
                    root.findViewById(R.id.shakeChoice), root.findViewById(R.id.nodChoice)};
            if (standalone) {
                silent.setVisibility(View.GONE);
                TextView description = root.findViewById(R.id.silentDescription);
                description.setText(R.string.recognition_standalone_silent_hint);
            }
            if (state != null) {
                silent.setChecked(state.getBoolean(prefix + "silent", true));
                enabled.setChecked(state.getBoolean(prefix + "enabled", enabled.isChecked()));
                for (int i = 0; i < choices.length; i++) {
                    choices[i].setChecked(state.getBoolean(prefix + i, i == 0 || i == 3));
                }
            }
            silent.setOnCheckedChangeListener((button, checked) -> render());
            enabled.setOnCheckedChangeListener((button, checked) -> render());
            for (CheckBox choice : choices) {
                choice.setOnCheckedChangeListener((button, checked) -> render());
            }
            render();
        }

        boolean silentEnabled() {
            return standalone || silent.isChecked();
        }

        // Snapshot the ordered challenge. An enabled but empty challenge blocks launch.
        @Nullable
        List<FaceAction> actionsForLaunch() {
            if (!enabled.isChecked()) {
                return Collections.emptyList();
            }
            List<FaceAction> selected = new ArrayList<>();
            for (int i = 0; i < choices.length; i++) {
                if (choices[i].isChecked()) {
                    selected.add(ACTION_ORDER[i]);
                }
            }
            if (!selected.isEmpty()) {
                return selected;
            }
            root.findViewById(R.id.actionValidation).requestFocus();
            return null;
        }

        void render() {
            boolean actionsEnabled = enabled.isChecked();
            boolean hasSelection = false;
            for (CheckBox choice : choices) {
                hasSelection |= choice.isChecked();
            }
            root.findViewById(R.id.actionChoices).setVisibility(actionsEnabled ? View.VISIBLE : View.GONE);
            root.findViewById(R.id.actionValidation)
                    .setVisibility(actionsEnabled && !hasSelection ? View.VISIBLE : View.GONE);
            TextView hint = root.findViewById(R.id.optionsHint);
            hint.setVisibility(actionsEnabled ? View.GONE : View.VISIBLE);
            if (!actionsEnabled) {
                hint.setText(silentEnabled() ? R.string.recognition_passive_hint : R.string.recognition_identity_hint);
            }
        }

        void save(Bundle state) {
            state.putBoolean(statePrefix + "silent", silent.isChecked());
            state.putBoolean(statePrefix + "enabled", enabled.isChecked());
            for (int i = 0; i < choices.length; i++) {
                state.putBoolean(statePrefix + i, choices[i].isChecked());
            }
        }
    }
}
