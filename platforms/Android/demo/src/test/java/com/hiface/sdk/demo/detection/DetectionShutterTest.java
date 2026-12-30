package com.hiface.sdk.demo.detection;

import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.detection.DetectedFace;
import com.hiface.sdk.detection.FaceDetectionResult;
import java.util.Collections;
import org.junit.Test;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

public final class DetectionShutterTest {
    @Test
    public void skippedFramesDoNotReplaceFacesOrTheFirstEmptyUpdate() {
        FaceDetectionActivity.DetectionUpdates updates = new FaceDetectionActivity.DetectionUpdates();
        HiFaceResult<FaceDetectionResult> empty = HiFaceResult.success(
                new FaceDetectionResult(Collections.emptyList(), 640, 480, 1));
        DetectedFace face = new DetectedFace(1, 2, 100, 100, 1, Collections.emptyList(), null, null);
        HiFaceResult<FaceDetectionResult> visible = HiFaceResult.success(
                new FaceDetectionResult(Collections.singletonList(face), 640, 480, 2));
        HiFaceResult<FaceDetectionResult> skipped = HiFaceResult.failure(HiFaceErrorCode.NOT_READY, "skipped");
        assertFalse(updates.shouldPost(skipped));
        assertTrue(updates.shouldPost(empty));
        for (int i = 0; i < 300; i++) {
            assertFalse(updates.shouldPost(skipped));
            assertFalse(updates.shouldPost(empty));
        }
        assertTrue(updates.shouldPost(visible));
        assertTrue(updates.shouldPost(visible));
        assertFalse(updates.shouldPost(skipped));
        assertTrue(updates.shouldPost(empty));
        assertFalse(updates.shouldPost(empty));
        for (HiFaceErrorCode code : new HiFaceErrorCode[]{HiFaceErrorCode.LICENSE_EXPIRED,
                HiFaceErrorCode.DEVICE_CLOCK_INVALID, HiFaceErrorCode.LICENSE_UNAVAILABLE}) {
            assertTrue(updates.shouldPost(HiFaceResult.failure(code, "access")));
        }
    }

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
