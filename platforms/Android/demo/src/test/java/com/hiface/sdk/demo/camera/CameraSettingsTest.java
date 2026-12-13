package com.hiface.sdk.demo.camera;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.util.Collections;
import java.util.List;
import org.junit.Test;

public final class CameraSettingsTest {
    @Test
    public void presetsStayWithinBothLensAndAppLimits() {
        List<Float> wide = CameraSettings.zoomPresets(0.3f, 8f, 3f);
        assertEquals(16, wide.size());
        assertEquals(0.5f, wide.get(0), 0f);
        assertEquals(2f, wide.get(wide.size() - 1), 0f);
        List<Float> limited = CameraSettings.zoomPresets(0.8f, 1.5f, 0.5f);
        assertEquals(8, limited.size());
        assertEquals(0.8f, limited.get(0), 0f);
        assertEquals(1.5f, limited.get(limited.size() - 1), 0f);
        assertEquals(1.5f, CameraSettings.boundedZoom(3f, 0.8f, 1.5f), 0f);
        assertEquals(0.8f, CameraSettings.boundedZoom(0.5f, 0.8f, 1.5f), 0f);
    }

    @Test
    public void lensEndpointsAndSavedZoomDoNotHaveToBeWholeSteps() {
        List<Float> presets = CameraSettings.zoomPresets(0.83f, 1.56f, 1.27f);
        assertEquals(0.83f, presets.get(0), 0f);
        assertTrue(presets.contains(1.27f));
        assertEquals(1.56f, presets.get(presets.size() - 1), 0f);
        assertEquals(Collections.singletonList(1f), CameraSettings.zoomPresets(1f, 1f, 2f));
    }

    @Test
    public void invalidRangesAreHiddenAndInvalidPreferencesUseOneTimes() {
        assertTrue(CameraSettings.zoomPresets(2f, 1f, 1f).isEmpty());
        assertTrue(CameraSettings.zoomPresets(Float.NaN, 1f, 1f).isEmpty());
        assertTrue(CameraSettings.zoomPresets(1f, Float.POSITIVE_INFINITY, 1f).isEmpty());
        for (float ratio : new float[]{0f, Float.NaN, Float.POSITIVE_INFINITY}) {
            assertEquals(1f, CameraSettings.boundedZoom(ratio, 0.5f, 2f), 0f);
        }
    }
}
