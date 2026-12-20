package com.hiface.sdk.demo.search.uvc;

import android.content.Context;
import android.os.Handler;
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.View;
import android.widget.TextView;
import androidx.annotation.StringRes;
import androidx.appcompat.app.AlertDialog;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.search.SearchUi;
import com.hiface.sdk.search.FaceSearchFace;
import com.hiface.sdk.search.FaceSearchFrame;
import com.hiface.sdk.search.FaceSearchProgress;
import com.hiface.sdk.search.FaceSearchResult;
import com.hiface.sdk.search.InfraredSearchInfo;

/**
 * Main-thread guidance and completed-sample presentation. A display snapshot must not become cross-frame
 * identity tracking or an authorization decision.
 *
 * 主线程中的引导与完成样本展示；展示快照不能变为跨帧身份跟踪或授权放行判定。
 */
final class UvcSearchStatusUi {
    private static final long RESULT_HOLD_MS = 1500, RESULT_REFRESH_MS = 500, STATUS_REFRESH_MS = 250;
    private final Context context;
    private final TextView status, resultView;
    private final Handler handler;
    private FaceSearchProgress.Stage stage = FaceSearchProgress.Stage.WAITING_FOR_FACE;
    private InfraredSearchInfo infrared;
    private boolean multipleFaces, waitingPair;
    // Frame IDs reject late results; UI expiry/throttling use uptimeMillis, separate from capture timestamps.
    private long newestFrame = -1, invalidatedThrough = -1, resultDeadline, nextResultUpdate;
    private String fullResult, resultId;
    private FaceSearchResult.EndReason resultReason;
    private InfraredSearchInfo.Status resultIrStatus;
    private FaceSearchResult pendingResult;
    private FaceSearchFace pendingMatch, displayedMatch;
    private Float displayedIrScore;
    @StringRes
    private int pendingStatus;
    private AlertDialog detailsDialog;

    private final Runnable renderStatus = this::publishStatus;
    private final Runnable renderResult = this::publishResult;
    private final Runnable expire = new Runnable() {
        @Override
        public void run() {
            long remaining = resultDeadline - SystemClock.uptimeMillis();
            if (remaining > 0) {
                handler.postDelayed(this, remaining);
            } else {
                clearResult();
            }
        }
    };

    UvcSearchStatusUi(View root, Handler handler) {
        context = root.getContext();
        this.handler = handler;
        status = root.findViewById(R.id.uvcStatus);
        resultView = root.findViewById(R.id.uvcResult);
        resultView.setOnClickListener(v -> showDetails());
        showPlaceholder();
    }

    private void showDetails() {
        if (fullResult == null) {
            return;
        }
        TextView text = new TextView(context);
        int padding = (int) (24 * context.getResources().getDisplayMetrics().density);
        text.setPadding(padding, padding, padding, padding);
        // Freeze the opened sample so live updates do not interrupt reading or copying its ID.
        text.setText(fullResult);
        text.setTextIsSelectable(true);
        detailsDialog = new MaterialAlertDialogBuilder(context).setTitle(R.string.uvc_search_details)
                .setView(text).setPositiveButton(android.R.string.ok, null).show();
    }

    void camerasReady() {
        if (newestFrame < 0) {
            setText(status, context.getString(R.string.uvc_search_waiting_pair));
        }
    }

    void frame(FaceSearchFrame frame) {
        long frameId = frame.getFrameId();
        if (frameId < newestFrame || frameId <= invalidatedThrough) {
            return;
        }
        waitingPair = false;
        newestFrame = frameId;
        infrared = frame.getInfrared();
        if (frame.getFaces().isEmpty() && stage != FaceSearchProgress.Stage.EMPTY_GALLERY) {
            stage = FaceSearchProgress.Stage.WAITING_FOR_FACE;
            multipleFaces = false;
        }
        // Preserve completed results across detections, but clear a success on face loss, missing pairs or IR
        // rejection.
        if (frame.getFaces().isEmpty() || missingPair() || (resultId != null && invalidInfrared())) {
            clearResult();
        }
        render();
    }

    void progress(FaceSearchProgress progress) {
        if (waitingPair) {
            return;
        }
        stage = progress.getStage();
        multipleFaces = progress.getDetectedCount() > 1;
        if (stage == FaceSearchProgress.Stage.EMPTY_GALLERY || multipleFaces
                || progress.getDetectedCount() == 0
                || stage == FaceSearchProgress.Stage.FACE_TOO_SMALL
                || stage == FaceSearchProgress.Stage.FACE_TOO_LARGE) {
            clearResult();
        }
        render();
    }

    void result(FaceSearchResult result) {
        long frameId = result.getFrame().getFrameId();
        if (waitingPair || frameId < newestFrame || frameId <= invalidatedThrough
                || stage == FaceSearchProgress.Stage.EMPTY_GALLERY || multipleFaces) {
            return;
        }
        newestFrame = frameId;
        infrared = result.getFrame().getInfrared();
        if (result.getEndReason() == FaceSearchResult.EndReason.NO_FACE) {
            stage = FaceSearchProgress.Stage.WAITING_FOR_FACE;
            clearResult();
            render();
            return;
        }
        FaceSearchFace match = SearchUi.confirmedInfraredMatch(result);
        String id = match == null ? null : match.getFaceId();
        InfraredSearchInfo.Status irStatus = infrared == null ? null : infrared.getStatus();
        boolean changed = !TextUtils.equals(id, resultId) || result.getEndReason() != resultReason
                || irStatus != resultIrStatus;
        resultId = id;
        resultReason = result.getEndReason();
        resultIrStatus = irStatus;
        boolean first = fullResult == null;
        boolean queued = pendingResult != null;
        long now = SystemClock.uptimeMillis();
        resultDeadline = now + RESULT_HOLD_MS;
        // Coalesce repeated scores into one callback. Only format the sample actually shown.
        pendingResult = result;
        pendingMatch = match;
        if (changed || now >= nextResultUpdate) {
            if (queued) {
                handler.removeCallbacks(renderResult);
            }
            publishResult();
        } else if (!queued) {
            handler.postAtTime(renderResult, nextResultUpdate);
        }
        if (first) {
            handler.postDelayed(expire, RESULT_HOLD_MS);
        }
        render();
    }

    /** Use the standard caption format with the same sample's IR score, never the RGB liveness score. */
    static String matchCaption(FaceSearchFace face, InfraredSearchInfo infrared) {
        return SearchUi.matchCaption(face.getFaceId(), face.getSimilarity(), infrared.getRealScore());
    }

    private static boolean livenessRejected(FaceSearchResult result) {
        InfraredSearchInfo ir = result.getFrame().getInfrared();
        return result.getEndReason() == FaceSearchResult.EndReason.SPOOF_DETECTED
                || (ir != null && ir.getStatus() == InfraredSearchInfo.Status.REJECTED);
    }

    static String diagnosticCaption(FaceSearchResult result, String maxSimilarityLabel) {
        InfraredSearchInfo ir = result.getFrame().getInfrared();
        Float liveness = ir == null ? null : ir.getRealScore();
        if (livenessRejected(result)) {
            return liveness == null ? "" : SearchUi.scoreCaption(maxSimilarityLabel, null, liveness);
        }
        FaceSearchFace best = null;
        for (FaceSearchFace face : result.getFrame().getFaces()) {
            if (face.getSimilarity() == null || Float.isNaN(face.getSimilarity()) || Float.isInfinite(
                    face.getSimilarity())) {
                continue;
            }
            if (best == null || face.getSimilarity() > best.getSimilarity()) {
                best = face;
            }
        }
        if (best == null && (liveness == null || Float.isNaN(liveness) || Float.isInfinite(liveness))) {
            return "";
        }
        return SearchUi.scoreCaption(maxSimilarityLabel, best == null ? null : best.getSimilarity(), liveness);
    }

    private String resultDetails(FaceSearchResult result, String caption, FaceSearchFace match, @StringRes int hint) {
        FaceSearchFrame frame = result.getFrame();
        FaceSearchFace face = match != null ? match : frame.getFaces().isEmpty() ? null : frame.getFaces().get(0);
        String title = match != null ? context.getString(R.string.uvc_search_result_face_id,
                match.getFaceId()) : caption;
        InfraredSearchInfo info = frame.getInfrared();
        // Keep low/zero scores and mark unavailable values with —; a rejected candidate is never a match.
        return title + "\n" + context.getString(R.string.search_ui_overlay_similarity) + " "
                + detailScore(face == null || livenessRejected(result) ? null : face.getSimilarity()) + " · "
                + context.getString(R.string.search_ui_overlay_liveness) + " "
                + detailScore(info == null ? null : info.getRealScore())
                + (hint == 0 ? "" : "\n" + context.getString(hint));
    }

    void clear() {
        clearResult();
        cancelStatus();
        if (detailsDialog != null) {
            detailsDialog.dismiss();
            detailsDialog = null;
        }
        newestFrame = invalidatedThrough = -1;
        infrared = null;
        multipleFaces = waitingPair = false;
        stage = FaceSearchProgress.Stage.WAITING_FOR_FACE;
        showPlaceholder();
    }

    /** Keep the frame cutoff across pair loss so late terminal results cannot restore identity. */
    void waitingForPair() {
        clearResult();
        cancelStatus();
        waitingPair = true;
        showPlaceholder();
        invalidatedThrough = Math.max(invalidatedThrough, newestFrame);
        setText(status, context.getString(R.string.uvc_search_waiting_pair));
    }

    private void clearResult() {
        if (fullResult == null && pendingResult == null) {
            return;
        }
        handler.removeCallbacks(expire);
        if (pendingResult != null) {
            handler.removeCallbacks(renderResult);
        }
        fullResult = resultId = null;
        displayedMatch = null;
        displayedIrScore = null;
        pendingResult = null;
        pendingMatch = null;
        resultReason = null;
        resultIrStatus = null;
        resultDeadline = nextResultUpdate = 0;
        showPlaceholder();
    }

    private void showPlaceholder() {
        String placeholder = !waitingPair && guidance() == R.string.search_success
                ? "" : context.getString(R.string.uvc_search_no_result);
        setText(resultView, placeholder);
        resultView.setContentDescription(placeholder);
        resultView.setClickable(false);
    }

    private void cancelStatus() {
        if (pendingStatus == 0) {
            return;
        }
        handler.removeCallbacks(renderStatus);
        pendingStatus = 0;
    }

    private void render() {
        int next = guidance();
        // Coalesce normal updates while a score is visible. Never delay face loss or a warning.
        if (TextUtils.equals(status.getText(), context.getText(next))) {
            cancelStatus();
        } else if (fullResult == null || (next != R.string.search_searching && next != R.string.search_success)) {
            cancelStatus();
            setText(status, context.getString(next));
            if (fullResult == null) showPlaceholder();
        } else {
            if (pendingStatus == 0) {
                handler.postDelayed(renderStatus, STATUS_REFRESH_MS);
            }
            pendingStatus = next;
        }
    }

    @StringRes
    private int guidance() {
        if (missingPair()) {
            return R.string.uvc_search_waiting_pair;
        }
        if (stage == FaceSearchProgress.Stage.EMPTY_GALLERY) {
            return R.string.search_ui_empty_caption;
        }
        if (multipleFaces) {
            return R.string.capture_status_multiple_faces;
        }
        if (stage == FaceSearchProgress.Stage.FACE_TOO_LARGE) {
            return R.string.search_ui_move_back;
        }
        if (stage == FaceSearchProgress.Stage.FACE_TOO_SMALL) {
            return R.string.search_ui_move_closer;
        }
        int hint = infraredHint(infrared);
        if (hint != 0) {
            return hint;
        }
        if (stage == FaceSearchProgress.Stage.SUCCESS_INTERVAL) {
            return R.string.search_success;
        }
        return stage == FaceSearchProgress.Stage.WAITING_FOR_FACE
                ? R.string.search_waiting : R.string.search_searching;
    }

    private void publishStatus() {
        int next = pendingStatus;
        pendingStatus = 0;
        if (next != 0) {
            setText(status, context.getString(next));
        }
    }

    private void publishResult() {
        if (pendingResult == null) {
            return;
        }
        if (SystemClock.uptimeMillis() >= resultDeadline) {
            clearResult();
            return;
        }
        FaceSearchResult result = pendingResult;
        FaceSearchFace match = pendingMatch;
        pendingResult = null;
        pendingMatch = null;
        // Newer detection frames may have arrived. Both scores must come from this completed pair.
        InfraredSearchInfo ir = result.getFrame().getInfrared();
        // Identical matched samples renew expiry without formatting or announcing the same text again.
        nextResultUpdate = SystemClock.uptimeMillis() + RESULT_REFRESH_MS;
        Float irScore = ir == null ? null : ir.getRealScore();
        if (match != null && displayedMatch != null && match.getFaceId().equals(displayedMatch.getFaceId())
                && match.getSimilarity().equals(displayedMatch.getSimilarity())
                && java.util.Objects.equals(irScore, displayedIrScore)) return;
        displayedMatch = match;
        displayedIrScore = irScore;
        String text;
        int hint = 0;
        if (match != null) {
            text = matchCaption(match, ir);
        } else {
            @StringRes int fallback;
            if (livenessRejected(result)) {
                fallback = R.string.search_spoof;
                hint = R.string.uvc_search_ir_rejected_hint;
            } else if (ir != null && ir.isPassed()) {
                fallback = R.string.search_ui_overlay_unmatched;
                hint = R.string.uvc_search_unmatched_hint;
            } else {
                fallback = R.string.uvc_search_ir_unavailable;
                hint = infraredHint(ir);
            }
            String scores = diagnosticCaption(result, context.getString(R.string.search_ui_result_max_sim));
            text = scores.isEmpty() ? context.getString(fallback) : scores;
        }
        fullResult = resultDetails(result, text, match, hint);
        setText(resultView, text);
        resultView.setContentDescription(fullResult);
        resultView.setClickable(true);
    }

    private boolean invalidInfrared() {
        if (infrared == null) {
            return false;
        }
        return infrared.getStatus() != InfraredSearchInfo.Status.NOT_EVALUATED && !infrared.isPassed();
    }

    private boolean missingPair() {
        return infrared != null && (infrared.getStatus() == InfraredSearchInfo.Status.WAITING_PAIR
                || infrared.getStatus() == InfraredSearchInfo.Status.STALE_PAIR);
    }

    @StringRes
    private static int infraredHint(InfraredSearchInfo infrared) {
        if (infrared == null) {
            return 0;
        }
        switch (infrared.getStatus()) {
            case WAITING_PAIR:
            case STALE_PAIR:
                return R.string.uvc_search_waiting_pair;
            case MULTIPLE_FACES:
                return R.string.capture_status_multiple_faces;
            case NO_FACE:
                return R.string.uvc_search_no_ir_face;
            case FACE_MISMATCH:
                return R.string.uvc_search_face_mismatch;
            case FACE_TOO_SMALL:
                return R.string.search_ui_move_closer;
            case REJECTED:
                return R.string.search_spoof;
            default:
                return 0;
        }
    }

    private static void setText(TextView view, String text) {
        if (!TextUtils.equals(view.getText(), text)) {
            view.setText(text);
        }
    }

    private static String detailScore(Float value) {
        return value == null ? "—" : SearchUi.formatScore(value);
    }
}
