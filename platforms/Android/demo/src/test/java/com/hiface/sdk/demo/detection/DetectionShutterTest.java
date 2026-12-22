package com.hiface.sdk.demo.detection;

import com.hiface.sdk.detection.DetectedFace;
import org.junit.Test;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

public final class DetectionShutterTest {
    @Test public void overlayRoundsOnlyTheDisplayedValues() {
        StringBuilder label = new StringBuilder();
        DetectedFace.HeadPose pose = new DetectedFace.HeadPose(19.9f, -12.5f, -0.2f);
        assertEquals("99%,  P:  20,  Y:  -13,  R:  0",
                FaceDetectionOverlayView.detectionLabel(label, 0.985f, pose));
        assertTrue(FaceDetectionActivity.isFrontal(pose));
        assertEquals("98%", FaceDetectionOverlayView.detectionLabel(label, 0.984f, null));
    }

    @Test public void everyAngleMustBeStrictlyWithinTwentyDegrees() {
        assertFalse(FaceDetectionActivity.isFrontal(null));
        assertTrue(FaceDetectionActivity.isFrontal(new DetectedFace.HeadPose(-19.9f, 19.9f, 0)));
        for (float angle : new float[]{20, -20, 21, -90, Float.NaN, Float.POSITIVE_INFINITY}) {
            assertFalse(FaceDetectionActivity.isFrontal(new DetectedFace.HeadPose(angle, 0, 0)));
            assertFalse(FaceDetectionActivity.isFrontal(new DetectedFace.HeadPose(0, angle, 0)));
            assertFalse(FaceDetectionActivity.isFrontal(new DetectedFace.HeadPose(0, 0, angle)));
        }
    }
}
