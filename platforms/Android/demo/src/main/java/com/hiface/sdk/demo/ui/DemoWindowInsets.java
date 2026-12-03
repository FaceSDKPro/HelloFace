package com.hiface.sdk.demo.ui;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;

/**
 * Apply system-bar, cutout, and keyboard insets to the content root when Android enforces edge-to-edge.
 * Preserve the original padding so repeated inset delivery does not accumulate offsets.
 *
 * Android 强制边到边显示时，为内容根视图应用系统栏、挖孔和键盘边距；保留原始 padding，避免重复分发时累加偏移。
 */
public final class DemoWindowInsets {
    private DemoWindowInsets() {
    }

    /**
     * Call once for the current content root after setContentView(). On edge-to-edge-enforcing systems,
     * install an inset listener using the original padding; repeated inset events then replace offsets
     * instead of accumulating them.
     *
     * setContentView() 后为当前内容根视图调用一次；系统强制边到边时，以原始 padding 安装边距监听，后续边距事件替换偏移而不累加。
     */
    public static void applyToContent(Activity activity) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            return;
        }

        View content = activity.findViewById(android.R.id.content);
        int left = content.getPaddingLeft();
        int top = content.getPaddingTop();
        int right = content.getPaddingRight();
        int bottom = content.getPaddingBottom();
        ViewCompat.setOnApplyWindowInsetsListener(content, (view, insets) -> {
            Insets safeArea = insets.getInsets(WindowInsetsCompat.Type.systemBars()
                    | WindowInsetsCompat.Type.displayCutout()
                    | WindowInsetsCompat.Type.ime());
            view.setPadding(left + safeArea.left, top + safeArea.top,
                    right + safeArea.right, bottom + safeArea.bottom);
            return insets;
        });
        ViewCompat.requestApplyInsets(content);
    }
}
