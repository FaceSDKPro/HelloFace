package com.hiface.sdk.demo.recognition;

import android.app.Dialog;
import android.content.ActivityNotFoundException;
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
 * 「1:1人脸比对和活体检测」主页，保存独立的验证/活体选项草稿、已确认基准及行内结果；相机流程交给子 Activity，相册提取仅暂存样本供明确确认。
 */
public final class FaceRecognitionActivity extends AppCompatActivity {
    private static final String STATE_RESULT_MESSAGE = "resultMessage";
    private static final String STATE_RESULT_STATUS = "resultStatus";
    // Matches the checkbox order in both option cards and sets the SDK challenge order.
    private static final FaceAction[] ACTION_ORDER = {
            FaceAction.BLINK, FaceAction.MOUTH_OPEN, FaceAction.SHAKE_HEAD, FaceAction.NOD_HEAD
    };

    // Independent drafts for 1:1 verification and standalone liveness.
    private Options verificationOptions;
    private Options livenessOptions;

    private final FaceFeatureStore referenceStore = new FaceFeatureStore();
    private RecyclerView references;
    private TextView referenceHint;
    private FaceReferenceAdapter referenceAdapter;

    private FacePhotoPicker picker;
    // Create the photo SDK on first selection and bind it to this Activity's lifecycle.
    private HiFaceSdk photoSdk;
    // Cancel a pending extraction when this screen stops.
    private FaceRequest photoRequest;
    // The shared confirmation holds the album sample until the user saves or dismisses it.
    private Dialog photoConfirmation;
    // Holds either the recording actions or the video player so onStop can dismiss the active dialog.
    private AlertDialog videoDialog;

    private View resultCard;
    private ImageView resultFrame;
    // Keep the XML limits in physical pixels after the view is resized to fit the image.
    private int resultFrameMaxWidth;
    private int resultFrameMaxHeight;
    private ResultPreview resultPreview;
    private String resultMessage;
    // FaceFlowContract business/UI status returned by the child Activity.
    private String resultStatus;

    private final ActivityResultLauncher<Intent> recognitionLauncher = registerForActivityResult(
            new ActivityResultContracts.StartActivityForResult(), this::onCameraResult);
    private final ActivityResultLauncher<Intent> enrollmentLauncher = registerForActivityResult(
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
        verificationOptions = new Options(findViewById(R.id.verificationOptions), false, state, "verification.");
        livenessOptions = new Options(findViewById(R.id.livenessOptions), true, state, "liveness.");

        picker = new FacePhotoPicker(this, FacePhotoPicker.IMAGE_SEARCH_MAX_DIMENSION_PX);
        findViewById(R.id.albumReference).setOnClickListener(view -> pickReference());
        references = findViewById(R.id.referenceList);
        referenceHint = findViewById(R.id.referenceHint);
        references.setLayoutManager(new LinearLayoutManager(this, RecyclerView.HORIZONTAL, false));
        referenceAdapter = new FaceReferenceAdapter(id -> launchCameraFlow(
                new Intent(this, FaceVerificationActivity.class).putExtra(FaceFlowContract.FACE_ID, id),
                verificationOptions), this::confirmDeleteReference);
        references.setAdapter(referenceAdapter);
        findViewById(R.id.addReference).setOnClickListener(
                view -> enrollmentLauncher.launch(new Intent(this, FaceEnrollmentActivity.class)));
        findViewById(R.id.startLiveness).setOnClickListener(view -> launchCameraFlow(
                new Intent(this, FaceLivenessActivity.class), livenessOptions));

        // Restore text and status from the Bundle. The ViewModel already holds any in-memory preview.
        if (state != null) {
            resultMessage = state.getString(STATE_RESULT_MESSAGE);
            resultStatus = state.getString(STATE_RESULT_STATUS);
        }
        renderResult();
    }

    @Override
    protected void onResume() {
        super.onResume();
        refreshReferences(false);
    }

    /** Refresh the confirmed reference list. Force thumbnail reload after a write to an existing Face ID. */
    private void refreshReferences(boolean reloadThumbnails) {
        if (references == null || isDestroyed()) {
            return;
        }
        List<String> ids = referenceStore.getFaceIds();
        if (referenceAdapter.update(ids, reloadThumbnails)) {
            references.scrollToPosition(0);
        }
        references.setVisibility(ids.isEmpty() ? View.GONE : View.VISIBLE);
        referenceHint.setText(defaultReferenceHint());
    }

    private String defaultReferenceHint() {
        return getString(referenceAdapter.getItemCount() == 0
                ? R.string.recognition_no_reference : R.string.recognition_tap_reference);
    }

    /** Disable repeat album selection until the picker or extraction resolves. */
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
        photoRequest = photoSdk.capture().facesFromBitmap(photo, true, result -> {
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

    /** Re-enable the album button and show the reference hint or extraction error for this selection. */
    private void finishPhotoSelection(String message) {
        findViewById(R.id.albumReference).setEnabled(true);
        referenceHint.setText(message);
    }

    // Stop work owned by the visible page, including the player and any unfinished album extraction.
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
     * FaceFlowContract. The caller supplies the child destination and adds the Face ID for verification.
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
        recognitionLauncher.launch(FaceFlowContract.configure(intent, actions, options.silentEnabled(),
                options.recordVideoSwitch.isChecked()));
    }

    /**
     * Read the returned display text, explicit status, and bounded optional JPEG. RESULT_OK means the
     * child delivered a payload. FaceFlowContract.STATUS carries the verdict. Returning without a
     * payload shows CANCELED, then the page scrolls to the latest result after layout.
     *
     * 读取返回文案、明确状态及受限的可选 JPEG。RESULT_OK 表示子页已交付结果，判定由 FaceFlowContract.STATUS 提供。无数据返回时展示 CANCELED，待布局完成再滚动到最新结果。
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
            showVideoActions(new File(savedVideoPath));
        }
    }

    /** Only an explicit delete removes the recording returned by this camera run. */
    private void showVideoActions(File video) {
        if (!FaceFlowVideoStore.isRecording(this, video)) {
            Toast.makeText(this, R.string.recognition_video_save_failed, Toast.LENGTH_SHORT).show();
            return;
        }
        AlertDialog prompt = new AlertDialog.Builder(this)
                .setMessage(R.string.recognition_video_saved_prompt)
                .setNeutralButton(R.string.search_ui_delete_confirm, (dialog, which) -> {
                    if (!video.delete()) {
                        Toast.makeText(this, R.string.recognition_video_delete_failed, Toast.LENGTH_SHORT).show();
                    }
                })
                .setNegativeButton(R.string.recognition_video_preview, (dialog, which) -> previewVideo(video))
                .setPositiveButton(R.string.recognition_video_share, (dialog, which) -> shareVideo(video))
                .create();
        prompt.setOnDismissListener(dialog -> {
            if (videoDialog == prompt) videoDialog = null;
        });
        videoDialog = prompt;
        prompt.show();
    }

    private void shareVideo(File video) {
        try {
            startActivity(Intent.createChooser(FaceFlowVideoStore.shareIntent(this, video), null));
        } catch (ActivityNotFoundException | IllegalArgumentException | SecurityException unavailable) {
            Toast.makeText(this, R.string.recognition_video_share_failed, Toast.LENGTH_SHORT).show();
        }
    }

    /** Play the app-owned MP4 by absolute path and release the player when the dialog closes. */
    private void previewVideo(File video) {
        if (!video.isFile()) {
            Toast.makeText(this, R.string.recognition_video_preview_failed, Toast.LENGTH_SHORT).show();
            return;
        }
        FrameLayout container = new FrameLayout(this);
        container.setBackgroundColor(Color.BLACK);
        VideoView player = new VideoView(this);
        int heightDp = Math.min(300, getResources().getConfiguration().screenHeightDp / 2);
        int heightPx = Math.round(heightDp * getResources().getDisplayMetrics().density);
        container.addView(player, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                heightPx, Gravity.CENTER));

        AlertDialog preview = new AlertDialog.Builder(this)
                .setTitle(R.string.recognition_video_preview_title)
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
        player.setVideoPath(video.getPath());
        player.start();
    }

    /** Delete the confirmed Face ID and its thumbnail off the UI thread, then reload the list. */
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

    /** Render the latest status and independently show the terminal frame when one is available. */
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
        verificationOptions.save(state);
        livenessOptions.save(state);
        state.putString(STATE_RESULT_MESSAGE, resultMessage);
        state.putString(STATE_RESULT_STATUS, resultStatus);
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

    /**
     * One mode's liveness and recording controls and saved draft prefix. Validate actions
     * before creating the immutable next-run Intent payload.
     *
     * 单个模式的活体和录像控件及状态草稿前缀；先校验动作，再创建固定的下一轮 Intent 参数。
     */
    private static final class Options {
        private final View panel;
        private final boolean standaloneLiveness;
        private final String statePrefix;
        private final SwitchCompat silentSwitch;
        private final SwitchCompat actionsSwitch;
        private final SwitchCompat recordVideoSwitch;
        private final CheckBox[] actionChoices;

        /**
         * @param panel controls for one card, with checkbox positions matching ACTION_ORDER
         * @param standaloneLiveness whether passive liveness is mandatory for this card
         * @param state saved draft state from the previous Activity instance, when available
         * @param statePrefix unique Bundle key prefix for this card
         */
        Options(View panel, boolean standaloneLiveness, @Nullable Bundle state, String statePrefix) {
            this.panel = panel;
            this.standaloneLiveness = standaloneLiveness;
            this.statePrefix = statePrefix;
            silentSwitch = panel.findViewById(R.id.silentSwitch);
            actionsSwitch = panel.findViewById(R.id.actionsSwitch);
            recordVideoSwitch = panel.findViewById(R.id.recordVideoSwitch);
            actionChoices = new CheckBox[]{panel.findViewById(R.id.blinkChoice), panel.findViewById(R.id.mouthChoice),
                    panel.findViewById(R.id.shakeChoice), panel.findViewById(R.id.nodChoice)};
            if (standaloneLiveness) {
                silentSwitch.setVisibility(View.GONE);
                TextView description = panel.findViewById(R.id.silentDescription);
                description.setText(R.string.recognition_standalone_silent_hint);
            }
            if (state != null) {
                silentSwitch.setChecked(state.getBoolean(statePrefix + "silent", true));
                actionsSwitch.setChecked(state.getBoolean(statePrefix + "enabled", actionsSwitch.isChecked()));
                recordVideoSwitch.setChecked(state.getBoolean(statePrefix + "recordVideo", false));
                for (int i = 0; i < actionChoices.length; i++) {
                    FaceAction action = ACTION_ORDER[i];
                    boolean selectedByDefault = action == FaceAction.BLINK || action == FaceAction.NOD_HEAD;
                    actionChoices[i].setChecked(state.getBoolean(statePrefix + i, selectedByDefault));
                }
            }
            silentSwitch.setOnCheckedChangeListener((button, checked) -> renderOptions());
            actionsSwitch.setOnCheckedChangeListener((button, checked) -> renderOptions());
            for (CheckBox choice : actionChoices) {
                choice.setOnCheckedChangeListener((button, checked) -> renderOptions());
            }
            renderOptions();
        }

        /** Standalone liveness always includes the passive stage. */
        boolean silentEnabled() {
            return standaloneLiveness || silentSwitch.isChecked();
        }

        /** Snapshot the challenge in display order. Empty means disabled, and null blocks an invalid launch. */
        @Nullable
        List<FaceAction> actionsForLaunch() {
            if (!actionsSwitch.isChecked()) {
                return Collections.emptyList();
            }
            List<FaceAction> selected = new ArrayList<>();
            for (int i = 0; i < actionChoices.length; i++) {
                if (actionChoices[i].isChecked()) {
                    selected.add(ACTION_ORDER[i]);
                }
            }
            if (!selected.isEmpty()) {
                return selected;
            }
            panel.findViewById(R.id.actionValidation).requestFocus();
            return null;
        }

        /** Keep the hint, validation message, and action choices in sync with the editable draft. */
        private void renderOptions() {
            boolean actionsEnabled = actionsSwitch.isChecked();
            boolean hasSelection = false;
            for (CheckBox choice : actionChoices) {
                hasSelection |= choice.isChecked();
            }
            panel.findViewById(R.id.actionChoices).setVisibility(actionsEnabled ? View.VISIBLE : View.GONE);
            panel.findViewById(R.id.actionValidation)
                    .setVisibility(actionsEnabled && !hasSelection ? View.VISIBLE : View.GONE);
            TextView hint = panel.findViewById(R.id.optionsHint);
            hint.setVisibility(actionsEnabled ? View.GONE : View.VISIBLE);
            if (!actionsEnabled) {
                hint.setText(silentEnabled() ? R.string.recognition_passive_hint : R.string.recognition_identity_hint);
            }
        }

        /** Persist this card's draft under its own Bundle key prefix. */
        void save(Bundle state) {
            state.putBoolean(statePrefix + "silent", silentSwitch.isChecked());
            state.putBoolean(statePrefix + "enabled", actionsSwitch.isChecked());
            state.putBoolean(statePrefix + "recordVideo", recordVideoSwitch.isChecked());
            for (int i = 0; i < actionChoices.length; i++) {
                state.putBoolean(statePrefix + i, actionChoices[i].isChecked());
            }
        }
    }
}
