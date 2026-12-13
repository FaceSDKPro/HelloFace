package com.hiface.sdk.demo.camera;

import androidx.annotation.Nullable;
import com.hiface.sdk.demo.HiFaceDemoApplication;
import com.tencent.mmkv.MMKV;
import java.util.ArrayList;
import java.util.List;
import java.util.TreeSet;

/**
 * Demo device-capture and overlay preferences, outside SDK inference configuration.
 *
 * Demo 的相机采集与叠加层偏好，不属于 SDK 推理配置。
 */
final class CameraSettings {
    private static final float MIN_ZOOM_RATIO = 0.5f;
    private static final float MAX_ZOOM_RATIO = 2f;
    private static final float DEFAULT_ZOOM_RATIO = 1f;
    private static final String LEGACY_HIGH_RESOLUTION = "camera:high_resolution";
    private static final String RESOLUTION_TIER = "camera:resolution_tier";
    private static final String MIRROR_COORDINATES = "camera:mirror_coordinates";
    private static final String ZOOM_RATIO = "camera:zoom_ratio";
    private static final String PREFER_BACK_CAMERA = "camera:prefer_back_camera";

    // An unset tier lets live search use High and the other camera features use Low.
    @Nullable final CameraResolutions.Tier resolution;
    final boolean mirrorCoordinates;

    CameraSettings(@Nullable CameraResolutions.Tier resolution, boolean mirrorCoordinates) {
        this.resolution = resolution;
        this.mirrorCoordinates = mirrorCoordinates;
    }

    CameraResolutions.Tier resolutionOr(CameraResolutions.Tier fallback) {
        return resolution == null ? fallback : resolution;
    }

    static CameraSettings load() {
        MMKV mmkv = HiFaceDemoApplication.getMMKV();
        String stored = mmkv.decodeString(RESOLUTION_TIER);
        CameraResolutions.Tier selected = null;
        for (CameraResolutions.Tier tier : CameraResolutions.Tier.values()) {
            if (tier.name().equals(stored)) {
                selected = tier;
                break;
            }
        }
        // The old switch selected VGA or 720p. Read it only if the tier key is absent.
        if (stored == null && mmkv.containsKey(LEGACY_HIGH_RESOLUTION)) {
            selected = mmkv.decodeBool(LEGACY_HIGH_RESOLUTION)
                    ? CameraResolutions.Tier.MEDIUM : CameraResolutions.Tier.LOW;
        }
        return new CameraSettings(selected, mmkv.decodeBool(MIRROR_COORDINATES, false));
    }

    static void setResolution(CameraResolutions.Tier tier) {
        HiFaceDemoApplication.getMMKV().encode(RESOLUTION_TIER, tier.name());
    }

    static void setMirrorCoordinates(boolean enabled) {
        HiFaceDemoApplication.getMMKV().encode(MIRROR_COORDINATES, enabled);
    }

    static boolean validZoomRange(float min, float max) {
        return min > 0f && max >= min && !Float.isInfinite(max);
    }

    static float boundedZoom(float requested, float min, float max) {
        if (!(requested > 0f) || Float.isInfinite(requested)) {
            requested = DEFAULT_ZOOM_RATIO;
        }
        float target = Math.max(MIN_ZOOM_RATIO, Math.min(requested, MAX_ZOOM_RATIO));
        return Math.max(min, Math.min(target, max));
    }

    static List<Float> zoomPresets(float min, float max, float requested) {
        // Keep the precise lens limits and saved value even between two 0.1× steps.
        TreeSet<Float> presets = new TreeSet<>();
        if (validZoomRange(min, max)) {
            for (int step = Math.round(MIN_ZOOM_RATIO * 10); step <= Math.round(MAX_ZOOM_RATIO * 10); step++) {
                presets.add(boundedZoom(step / 10f, min, max));
            }
            presets.add(boundedZoom(requested, min, max));
        }
        return new ArrayList<>(presets);
    }

    static float zoomRatio() {
        float requested = HiFaceDemoApplication.getMMKV().decodeFloat(ZOOM_RATIO, DEFAULT_ZOOM_RATIO);
        return boundedZoom(requested, MIN_ZOOM_RATIO, MAX_ZOOM_RATIO);
    }

    static void setZoomRatio(float ratio) {
        HiFaceDemoApplication.getMMKV().encode(ZOOM_RATIO, boundedZoom(ratio, MIN_ZOOM_RATIO, MAX_ZOOM_RATIO));
    }

    static boolean prefersBackCamera() {
        return HiFaceDemoApplication.getMMKV().decodeBool(PREFER_BACK_CAMERA, false);
    }

    static void setPrefersBackCamera(boolean back) {
        HiFaceDemoApplication.getMMKV().encode(PREFER_BACK_CAMERA, back);
    }
}
