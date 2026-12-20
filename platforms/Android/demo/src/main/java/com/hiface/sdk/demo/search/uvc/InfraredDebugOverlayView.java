package com.hiface.sdk.demo.search.uvc;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.SystemClock;
import android.util.AttributeSet;
import android.view.View;
import com.hiface.sdk.search.FaceSearchFace;
import com.hiface.sdk.search.InfraredSearchDiagnostics;
import com.hiface.sdk.search.InfraredSearchInfo;

/**
 * Main-thread diagnostic overlay for the latest IR sample. Expire old boxes without retaining
 * cross-frame identity state.
 *
 * 主线程上展示最新 IR 样本的诊断叠加层；过期后清除旧框，不保留跨帧身份状态。
 */
public final class InfraredDebugOverlayView extends View {
    private static final long SAMPLE_HOLD_MS = 300;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint label = new Paint(Paint.ANTI_ALIAS_FLAG);
    private InfraredSearchInfo sample;
    private long deadline;
    private final Runnable expiry = this::expire;

    public InfraredDebugOverlayView(Context context, AttributeSet attrs) {
        super(context, attrs);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2 * getResources().getDisplayMetrics().density);
        label.setTextSize(12 * getResources().getDisplayMetrics().scaledDensity);
    }

    /** Retain result metadata only, never camera buffers or preview images. */
    void show(InfraredSearchInfo info) {
        if (info != null && info.getFaceBounds() == null) info = null;
        if (info == sample) return;
        if (info == null) {
            removeCallbacks(expiry);
        } else {
            deadline = SystemClock.uptimeMillis() + SAMPLE_HOLD_MS;
            if (sample == null) postDelayed(expiry, SAMPLE_HOLD_MS);
        }
        sample = info;
        postInvalidateOnAnimation();
    }

    private void expire() {
        long remaining = deadline - SystemClock.uptimeMillis();
        if (remaining > 0) postDelayed(expiry, remaining);
        else show(null);
    }

    @Override
    protected void onDetachedFromWindow() {
        show(null);
        super.onDetachedFromWindow();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (sample == null) {
            return;
        }
        InfraredSearchDiagnostics d = sample.getDiagnostics();
        if (d.getImageWidth() <= 0 || d.getImageHeight() <= 0) {
            return;
        }
        float scale = Math.min((float) getWidth() / d.getImageWidth(), (float) getHeight() / d.getImageHeight());
        float dx = (getWidth() - d.getImageWidth() * scale) / 2, dy = (getHeight() - d.getImageHeight() * scale) / 2;
        FaceSearchFace.Bounds b = sample.getFaceBounds();
        paint.setColor(sample.isPassed() ? Color.GREEN : Color.YELLOW);
        canvas.drawRect(dx + b.getX() * scale, dy + b.getY() * scale,
                dx + (b.getX() + b.getWidth()) * scale, dy + (b.getY() + b.getHeight()) * scale, paint);
        label.setColor(paint.getColor());
        canvas.drawText("IR #" + sample.getPairId(), 6, label.getTextSize() + 4, label);
    }
}
