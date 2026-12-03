package com.hiface.sdk.demo.search.uvc;

import android.view.Window;
import android.view.WindowManager;

/**
 * Apply and restore main-thread brightness policy for this capture window only. Capture stop releases
 * its temporary display override.
 *
 * 仅为当前采集窗口在主线程应用并恢复亮度策略；采集停止时释放临时显示覆盖。
 */
final class UvcSearchDisplayPolicy {
    private final Window window;
    private boolean active;
    private float previousBrightness;

    UvcSearchDisplayPolicy(Window window) {
        this.window = window;
    }

    void start() {
        if (active) {
            return;
        }
        previousBrightness = window.getAttributes().screenBrightness;
        active = true;
        setIdle(false);
    }

    void setIdle(boolean idle) {
        if (active) {
            brightness(idle ? .1f : .9f);
        }
    }

    void stop() {
        if (!active) {
            return;
        }
        active = false;
        brightness(previousBrightness);
    }

    private void brightness(float value) {
        WindowManager.LayoutParams attributes = window.getAttributes();
        if (attributes.screenBrightness == value) {
            return;
        }
        attributes.screenBrightness = value;
        window.setAttributes(attributes);
    }
}
