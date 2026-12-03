package com.hiface.sdk.demo.recognition;

import android.view.MotionEvent;

/**
 * Separate portrait taps from horizontal swipes and consumed long presses, preventing deletion/scroll
 * gestures from accidentally launching verification.
 *
 * 区分头像点击、水平滑动及已消费的长按，避免删除/滚动手势意外启动验证。
 */
final class ReferenceGestureGate {
    private float downX;
    private float downY;
    private boolean blocked;

    /**
     * Reset on pointer down, then block activation after cancellation or movement beyond touchSlop in
     * view pixels. A later click must also pass canActivate().
     *
     * 按下时重置，取消或移动超过视图像素单位的 touchSlop 后阻止激活，后续点击还须通过 canActivate()。
     */
    void onTouch(int action, float x, float y, int touchSlop) {
        if (action == MotionEvent.ACTION_DOWN) {
            downX = x;
            downY = y;
            blocked = false;
            return;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            blocked = true;
            return;
        }
        if (action != MotionEvent.ACTION_MOVE || blocked) {
            return;
        }
        float dx = x - downX;
        float dy = y - downY;
        blocked = dx * dx + dy * dy > touchSlop * touchSlop;
    }

    boolean canActivate() {
        return !blocked;
    }

    void consumeLongPress() {
        blocked = true;
    }
}
