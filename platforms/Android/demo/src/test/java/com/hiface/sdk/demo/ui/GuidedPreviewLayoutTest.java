package com.hiface.sdk.demo.ui;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import org.junit.Test;

public class GuidedPreviewLayoutTest {
    @Test public void portraitFitsAndWideCameraStillCoversTheGuide() {
        float portrait = GuidedPreviewLayout.imageScale(360, 720, 480, 640, 1f);
        assertEquals(302.4f, 480 * portrait, 0.01f);
        for (int[] frame : new int[][]{{640, 360}, {360, 640}}) {
            for (int[] view : new int[][]{{360, 720}, {720, 360}}) {
                float scale = GuidedPreviewLayout.imageScale(view[0], view[1], frame[0], frame[1], 3f);
                assertTrue(Math.round(Math.min(frame[0], frame[1]) * scale)
                        >= Math.round(GuidedPreviewLayout.diameter(view[0], view[1])) + 12);
            }
        }
    }
}
