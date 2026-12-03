package com.hiface.sdk.demo.search.uvc;

import android.graphics.Bitmap;
import android.text.Editable;
import android.text.TextWatcher;
import android.view.View;
import android.widget.EditText;
import android.widget.ImageView;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.app.AppCompatActivity;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.hiface.sdk.demo.R;

/**
 * Confirm one capture while owning only its preview Bitmap, released on dismiss. Delegate persistence,
 * retake, and cancellation to the page listener.
 *
 * 确认一份采集，仅持有在关闭时释放的预览 Bitmap；保存、重拍与取消交由页面监听器处理。
 */
final class UvcEnrollmentConfirmation {
    /**
     * Explicit confirmation actions forwarded to the enrollment page; save supplies edited metadata
     * without transferring preview ownership.
     *
     * 向录入页转交明确确认操作；save 仅提供编辑后的资料，不转移预览所有权。
     */
    interface Listener {
        void save(String faceId, String group);

        void retake();

        void cancel();
    }

    private final AlertDialog dialog;
    private final EditText id, group;

    UvcEnrollmentConfirmation(AppCompatActivity owner, UvcEnrollmentState state, Listener listener) {
        View form = owner.getLayoutInflater().inflate(R.layout.view_uvc_enrollment_confirmation, null, false);
        ImageView photo = form.findViewById(R.id.uvcEnrollPhoto);
        Bitmap bitmap = state.pending.getAlignedFace();
        photo.setImageBitmap(bitmap);
        id = form.findViewById(R.id.uvcEnrollId);
        group = form.findViewById(R.id.uvcEnrollGroup);
        id.setText(state.faceId);
        group.setText(state.group);
        // Keep the edited draft in the ViewModel when the dialog is recreated.
        TextWatcher draft = new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
                state.faceId = id.getText().toString();
                state.group = group.getText().toString();
            }

            @Override
            public void afterTextChanged(Editable s) {
            }
        };
        id.addTextChangedListener(draft);
        group.addTextChangedListener(draft);
        dialog = new MaterialAlertDialogBuilder(owner).setTitle(R.string.search_ui_confirm_title).setView(form)
                .setCancelable(false).setNeutralButton(android.R.string.cancel, (d, w) -> listener.cancel())
                .setNegativeButton(R.string.search_recapture, (d, w) -> listener.retake())
                .setPositiveButton(R.string.search_save, null).create();
        dialog.setOnDismissListener(d -> {
            photo.setImageDrawable(null);
            bitmap.recycle();
        });
        // Keep invalid drafts open; the page disables submission/retake while saving.
        dialog.setOnShowListener(d -> dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            String value = id.getText().toString().trim();
            if (value.isEmpty()) {
                id.setError(owner.getString(R.string.enroll_face_id_required));
                return;
            }
            String scope = group.getText().toString().trim();
            id.setError(null);
            id.setText(value);
            group.setText(scope);
            listener.save(value, scope);
        }));
    }

    void show() {
        dialog.show();
    }

    void dismiss() {
        dialog.dismiss();
    }

    boolean isShowing() {
        return dialog.isShowing();
    }

    void setSaving(boolean saving) {
        id.setEnabled(!saving);
        group.setEnabled(!saving);
        for (int button : new int[]{AlertDialog.BUTTON_POSITIVE, AlertDialog.BUTTON_NEGATIVE,
                AlertDialog.BUTTON_NEUTRAL}) {
            dialog.getButton(button).setEnabled(!saving);
        }
    }
}
