#pragma once
#include "camera.h"
#include <array>
#include <linux/videodev2.h>

namespace hiface_linux_demo {
// Paired capture copies raw pixels before requeueing. Only the independent
// RGB preview can pass a camera buffer directly to RGA.
struct V4l2StreamConfig {
    std::array<uint32_t, 4> formats;
    bool infrared;
    bool rga_preview;

    static V4l2StreamConfig standalone(bool prefer_mjpeg) {
        return {{prefer_mjpeg ? V4L2_PIX_FMT_MJPEG : V4L2_PIX_FMT_YUYV,
                 prefer_mjpeg ? V4L2_PIX_FMT_YUYV : V4L2_PIX_FMT_MJPEG,
                 V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21}, false, true};
    }
    static V4l2StreamConfig paired(RgbIrCameraRole role, bool board_isp) {
        if (role == RgbIrCameraRole::infrared)
            return {{V4L2_PIX_FMT_GREY, V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21}, true, false};
        if (board_isp)
            return {{V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21, V4L2_PIX_FMT_MJPEG, V4L2_PIX_FMT_YUYV}, false, false};
        return {{V4L2_PIX_FMT_MJPEG, V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_NV12, V4L2_PIX_FMT_NV21}, false, false};
    }
    bool exportsDma(uint32_t format) const {
        return rga_preview && (format == V4L2_PIX_FMT_NV12 || format == V4L2_PIX_FMT_NV21);
    }
};
}
