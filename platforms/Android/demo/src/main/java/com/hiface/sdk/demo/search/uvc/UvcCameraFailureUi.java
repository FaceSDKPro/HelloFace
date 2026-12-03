package com.hiface.sdk.demo.search.uvc;

import com.facesdkpro.uvccamera.CameraFailure;
import com.hiface.sdk.demo.R;

/**
 * Map camera failures to actionable Demo guidance while keeping technical/native detail in diagnostic
 * logs.
 *
 * 将相机失败映射为可操作的 Demo 提示，技术/原生详情留在诊断日志。
 */
final class UvcCameraFailureUi {
    private UvcCameraFailureUi() {
    }

    static int message(CameraFailure.Code code) {
        switch (code) {
            case USB_PERMISSION_DENIED:
            case USB_PERMISSION_TIMEOUT:
                return R.string.uvc_search_usb_permission;
            case CAMERA_CLOSED:
            case DEVICE_DETACHED:
                return R.string.uvc_search_usb_detached;
            case STREAM_TIMEOUT:
                return R.string.uvc_search_stream_timeout;
            case PAIR_TIMEOUT:
                return R.string.uvc_search_pair_timeout;
            case UNSUPPORTED_MODE:
                return R.string.uvc_camera_unsupported_mode;
            case DEVICE_BUSY:
                return R.string.uvc_camera_busy;
            case OPEN_TIMEOUT:
                return R.string.uvc_camera_open_timeout;
            default:
                return R.string.uvc_search_camera_unavailable;
        }
    }
}
