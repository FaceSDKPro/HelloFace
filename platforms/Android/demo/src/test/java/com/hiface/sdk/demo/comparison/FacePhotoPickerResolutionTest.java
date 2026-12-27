package com.hiface.sdk.demo.comparison;

import org.junit.Test;
import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertThrows;

public final class FacePhotoPickerResolutionTest {
    @Test
    public void imageSearchPreservesPhotosWithinSdkLimit() {
        int limit = FacePhotoPicker.IMAGE_SEARCH_MAX_DIMENSION_PX;
        assertArrayEquals(new int[]{1920, 1080}, FacePhotoPicker.decodeSize(1920, 1080, limit));
        assertArrayEquals(new int[]{1080, 1920}, FacePhotoPicker.decodeSize(1080, 1920, limit));
        assertArrayEquals(new int[]{2048, 2048}, FacePhotoPicker.decodeSize(2048, 2048, limit));
        assertArrayEquals(new int[]{333, 335}, FacePhotoPicker.decodeSize(333, 335, limit));
        assertArrayEquals(new int[]{100, 100}, FacePhotoPicker.decodeSize(100, 100, limit));
    }

    @Test
    public void onlyOversizedSearchPhotosAreReducedWithoutUpscaling() {
        int limit = FacePhotoPicker.IMAGE_SEARCH_MAX_DIMENSION_PX;
        assertArrayEquals(new int[]{2048, 1024}, FacePhotoPicker.decodeSize(6000, 3000, limit));
        assertArrayEquals(new int[]{1024, 2048}, FacePhotoPicker.decodeSize(3000, 6000, limit));
        assertArrayEquals(new int[]{2048, 1536}, FacePhotoPicker.decodeSize(4032, 3024, limit));
        assertArrayEquals(new int[]{1080, 810}, FacePhotoPicker.decodeSize(4032, 3024, 1080));
    }

    @Test
    public void invalidOrDegeneratePhotosAreRejectedRatherThanEnlarged() {
        assertThrows(IllegalArgumentException.class, () -> FacePhotoPicker.decodeSize(1, 100, 2048));
        assertThrows(IllegalArgumentException.class, () -> FacePhotoPicker.decodeSize(10000, 2, 2048));
        assertThrows(IllegalArgumentException.class, () -> FacePhotoPicker.decodeSize(100, 100, 2049));
    }
}
