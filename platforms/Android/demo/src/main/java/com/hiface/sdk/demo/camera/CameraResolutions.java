package com.hiface.sdk.demo.camera;

import android.annotation.SuppressLint;
import android.graphics.ImageFormat;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.os.Build;
import android.util.Size;
import androidx.camera.camera2.interop.Camera2CameraInfo;
import androidx.camera.core.CameraInfo;
import androidx.camera.core.resolutionselector.ResolutionSelector;
import androidx.camera.core.resolutionselector.ResolutionStrategy;
import com.hiface.sdk.frame.Yuv420Frame;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

/**
 * Resolution requests and selection policy for separate preview and analysis streams. Target VGA preview
 * while the selected tier controls analysis input.
 *
 * 独立预览流与分析流的分辨率请求及选择策略；预览目标为 VGA，所选档位控制分析输入。
 */
final class CameraResolutions {
    private static final Size SVGA = new Size(800, 600);

    /**
     * Named analysis-resolution requests; the camera negotiates an available size using the resolution
     * policy.
     *
     * 分析分辨率的命名请求档位，实际可用尺寸仍经相机分辨率策略协商。
     */
    enum Tier {
        LOW(640, 480), MEDIUM(1280, 960), HIGH(1440, 1080);

        final Size size;

        Tier(int width, int height) {
            size = new Size(width, height);
        }
    }

    private CameraResolutions() {
    }

    static ResolutionSelector preview() {
        return selector(Tier.LOW.size, ResolutionStrategy.FALLBACK_RULE_CLOSEST_LOWER_THEN_HIGHER);
    }

    static ResolutionSelector analysis(Size size) {
        // The fragment retries the next analysis size if CameraX cannot bind this stream pair.
        return selector(size, ResolutionStrategy.FALLBACK_RULE_NONE);
    }

    private static ResolutionSelector selector(Size size, int fallback) {
        return new ResolutionSelector.Builder()
                .setResolutionStrategy(new ResolutionStrategy(size, fallback)).build();
    }

    @SuppressLint("UnsafeOptInUsageError")
    static List<Size> analysisCandidates(CameraInfo camera, Tier tier) {
        Camera2CameraInfo camera2 = Camera2CameraInfo.from(camera);
        StreamConfigurationMap map = camera2.getCameraCharacteristic(
                CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
        boolean external = Build.VERSION.SDK_INT >= Build.VERSION_CODES.P
                && Integer.valueOf(CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL_EXTERNAL)
                        .equals(camera2.getCameraCharacteristic(CameraCharacteristics.INFO_SUPPORTED_HARDWARE_LEVEL));
        return analysisCandidates(map == null ? null : map.getOutputSizes(ImageFormat.YUV_420_888), tier, external);
    }

    static List<Size> analysisCandidates(Size[] supported, Tier tier, boolean external) {
        Size standard = Tier.LOW.size;
        List<Size> sizes = new ArrayList<>();
        if (supported != null) {
            for (Size size : supported) {
                if (Math.max(size.getWidth(), size.getHeight()) <= Yuv420Frame.MAX_LONG_SIDE_PIXELS
                        && Math.min(size.getWidth(), size.getHeight()) <= Yuv420Frame.MAX_SHORT_SIDE_PIXELS
                        && (size.getWidth() & 1) == 0 && (size.getHeight() & 1) == 0
                        && size.getWidth() > 0 && size.getHeight() > 0) {
                    sizes.add(size);
                }
            }
        }
        if (sizes.isEmpty()) {
            // CameraX can still try the nominal sizes when Camera2 reports no usable sizes.
            return tier == Tier.LOW ? Collections.singletonList(standard) : Arrays.asList(tier.size, standard);
        }
        Comparator<Size> nearestStandard = (a, b) -> Double.compare(score(a, standard), score(b, standard));
        Size standardFallback = sizes.contains(standard) ? standard : Collections.min(sizes, nearestStandard);
        if (tier == Tier.LOW) {
            return Collections.singletonList(standardFallback);
        }
        Comparator<Size> nearestTier = (a, b) -> {
            int byTier = Double.compare(score(a, tier.size), score(b, tier.size));
            return byTier != 0 ? byTier : nearestStandard.compare(a, b);
        };
        Size preferred = null;
        for (Size size : sizes) {
            if (pixels(size) > pixels(standard) && pixels(size) <= pixels(tier.size)
                    && !size.equals(standardFallback)
                    && (preferred == null || nearestTier.compare(size, preferred) < 0)) {
                preferred = size;
            }
        }
        if (preferred == null) {
            return Collections.singletonList(standardFallback);
        }
        // The tested external RK3562 camera streams SVGA when its advertised 1280x720 pair fails.
        Size fallback = external && pixels(preferred) > pixels(SVGA) && sizes.contains(SVGA)
                ? SVGA : standardFallback;
        return Arrays.asList(preferred, fallback);
    }

    private static double score(Size size, Size target) {
        double ratio = (double) Math.max(size.getWidth(), size.getHeight())
                / Math.min(size.getWidth(), size.getHeight());
        // Use pixel-count distance with a soft preference for 4:3 in either orientation.
        return Math.abs(pixels(size) - pixels(target)) + 100_000 * Math.abs(ratio - 4.0 / 3.0);
    }

    private static long pixels(Size size) {
        return (long) size.getWidth() * size.getHeight();
    }
}
