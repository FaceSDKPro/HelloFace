package com.hiface.sdk.demo.search.uvc;

import android.content.Context;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.EditText;
import androidx.appcompat.app.AlertDialog;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.search.FaceSearchSessionConfig;
import com.hiface.sdk.search.InfraredSearchConfig;

/**
 * Edit supported single-person RGB/IR search options with IR required. Keep this form separate from
 * ordinary RGB search mode toggles.
 *
 * 编辑强制 IR 的单人 RGB/IR 搜索选项，与普通 RGB 搜索的模式开关分离。
 */
final class UvcSearchSettingsDialog {
    /**
     * Apply a validated UVC configuration through a page callback. Keep Android API 23 compatibility
     * without java.util.function, which requires API 24.
     *
     * 通过页面回调应用已校验 UVC 配置；不依赖 API 24 才提供的 java.util.function，保留 Android API 23 支持。
     */
    interface OnApply {
        void accept(FaceSearchSessionConfig config);
    }

    /**
     * Typed numeric parser used by validated UVC form fields; parsing failures are reported through the
     * form rather than replaced with fallback values.
     *
     * 经校验 UVC 表单字段使用的类型化数字解析器；解析失败交给表单处理，不静默替换为默认值。
     */
    private interface NumberParser<N extends Number> {
        N parse(String text);
    }

    private UvcSearchSettingsDialog() {
    }

    static FaceSearchSessionConfig defaults() {
        return FaceSearchSessionConfig.builder().build();
    }

    /** Rebuild editable options while retaining single-person mode and required IR checks. */
    static FaceSearchSessionConfig withInfrared(FaceSearchSessionConfig options, InfraredSearchConfig ir) {
        return FaceSearchSessionConfig.builder().group(options.getGroup()).threshold(options.getThreshold())
                .searchIntervalMillis(options.getSearchIntervalMillis())
                .searchTimeoutMillis(options.getSearchTimeoutMillis()).infraredLiveness(ir).build();
    }

    static void save(Bundle out, FaceSearchSessionConfig options) {
        out.putString("searchGroup", options.getGroup());
        out.putFloat("searchThreshold", options.getThreshold());
        out.putInt("searchInterval", options.getSearchIntervalMillis());
        out.putInt("searchTimeout", options.getSearchTimeoutMillis());
    }

    static FaceSearchSessionConfig restore(Bundle saved) {
        if (saved == null) {
            return defaults();
        }
        return FaceSearchSessionConfig.builder().group(saved.getString("searchGroup"))
                .threshold(saved.getFloat("searchThreshold", .8f))
                .searchIntervalMillis(saved.getInt("searchInterval", defaults().getSearchIntervalMillis()))
                .searchTimeoutMillis(saved.getInt("searchTimeout", 3000)).build();
    }

    static AlertDialog show(Context context, FaceSearchSessionConfig current,
            OnApply apply) {
        View form = LayoutInflater.from(context).inflate(R.layout.view_uvc_search_options, null, false);
        EditText group = form.findViewById(R.id.uvcSearchGroup);
        EditText threshold = form.findViewById(R.id.uvcSearchThreshold);
        EditText interval = form.findViewById(R.id.uvcSearchInterval);
        EditText timeout = form.findViewById(R.id.uvcSearchTimeout);
        OnApply fill = config -> {
            group.setText(config.getGroup());
            threshold.setText(String.valueOf(config.getThreshold()));
            interval.setText(String.valueOf(config.getSearchIntervalMillis()));
            timeout.setText(String.valueOf(config.getSearchTimeoutMillis()));
            for (EditText field : new EditText[]{group, threshold, interval, timeout}) {
                field.setError(null);
            }
        };
        fill.accept(current);
        AlertDialog dialog = new MaterialAlertDialogBuilder(context).setTitle(R.string.search_settings)
                .setView(form).setNegativeButton(android.R.string.cancel, null)
                .setNeutralButton(R.string.search_ui_reset, null).setPositiveButton(R.string.search_apply, null)
                .create();
        dialog.setOnShowListener(ignored -> {
            dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(v -> fill.accept(defaults()));
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                Float score = number(threshold, Float::valueOf, .75f, .85f, R.string.search_ui_error_threshold);
                Integer gap = number(interval, Integer::valueOf, Integer.MIN_VALUE, Integer.MAX_VALUE,
                        R.string.search_ui_error_interval);
                Integer budget = number(timeout, Integer::valueOf, Integer.MIN_VALUE, Integer.MAX_VALUE,
                        R.string.search_ui_error_timeout);
                if (score == null || gap == null || budget == null) {
                    return;
                }
                apply.accept(FaceSearchSessionConfig.builder().group(group.getText().toString().trim())
                        .threshold(score).searchIntervalMillis(gap).searchTimeoutMillis(budget).build());
                dialog.dismiss();
            });
        });
        dialog.show();
        return dialog;
    }

    /** Shared numeric validation; bounds also reject NaN/infinity, preserving invalid drafts. */
    private static <N extends Number> N number(EditText field, NumberParser<N> parser,
            double min, double max, int error) {
        try {
            N value = parser.parse(field.getText().toString().trim());
            if (value.doubleValue() >= min && value.doubleValue() <= max) {
                field.setError(null);
                return value;
            }
        } catch (NumberFormatException ignored) { /* Keep the draft open for correction. */ }
        field.setError(field.getContext().getString(error));
        return null;
    }
}
