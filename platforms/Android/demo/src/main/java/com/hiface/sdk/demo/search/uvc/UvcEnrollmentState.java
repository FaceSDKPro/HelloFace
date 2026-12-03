package com.hiface.sdk.demo.search.uvc;

import androidx.lifecycle.ViewModel;
import com.hiface.sdk.capture.FaceCaptureResult;

/**
 * In-memory enrollment sample and editable draft retained across configuration changes. Images/features
 * never enter saved-state Bundles or diagnostic logs.
 *
 * 跨配置变化保留的内存录入样本及编辑草稿；图像/特征不写入状态 Bundle 或诊断日志。
 */
public final class UvcEnrollmentState extends ViewModel {
    // Feature and aligned pixels waiting for confirmation; rotation reuses the same sample.
    FaceCaptureResult pending;
    String faceId = "", group = "";
    String errorText;
    // requested records camera intent across recreation; permissionPending tracks an outstanding USB prompt.
    boolean initialized, requested = true, permissionPending, retryError;

    /** Read the initial search group once; recreation must preserve the edited draft. */
    void initialize(String initialGroup) {
        if (initialized) {
            return;
        }
        initialized = true;
        group = initialGroup == null ? "" : initialGroup;
    }

    @Override
    protected void onCleared() {
        pending = null;
        faceId = group = "";
    }
}
