package com.hiface.sdk.demo.camera;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.FrameLayout;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

/**
 * Preview container enabling native outline clipping across supported Android versions. Camera session
 * and frame ownership remain in CameraPreviewFragment.
 *
 * 在支持的 Android 版本上启用原生轮廓裁剪的预览容器；相机会话与帧的持有关系仍由 CameraPreviewFragment 管理。
 */
public final class CameraViewfinder extends FrameLayout {
    public CameraViewfinder(@NonNull Context context, @Nullable AttributeSet attrs) {
        super(context, attrs);
        // The XML attribute requires API 31. The native clip works on older devices too.
        setClipToOutline(true);
    }
}
