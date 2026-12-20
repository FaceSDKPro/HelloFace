package com.hiface.sdk.demo.search;

import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.search.FaceSearchDatabase;
import java.lang.reflect.Proxy;
import java.util.function.BiFunction;
import org.junit.Test;
import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

public final class FaceSearchEnrollmentTest {
    private static FaceSearchDatabase database(BiFunction<String, Object[], Object> call) {
        return (FaceSearchDatabase) Proxy.newProxyInstance(FaceSearchDatabase.class.getClassLoader(),
                new Class<?>[]{FaceSearchDatabase.class}, (proxy, method, args) -> call.apply(method.getName(), args));
    }

    @Test
    public void sameIdSavesAllFieldsWithoutLookup() {
        FaceSearchDatabase db = database((method, args) -> {
            assertEquals("saveFeature", method);
            assertArrayEquals(new Object[]{"A", "new-feature", 0L, null, "1A"}, args);
            return HiFaceResult.success(true);
        });
        assertTrue(FaceSearchStore.saveFeature(db, "A", "new-feature", "1A", new FaceSearchStore.Request<>())
                .isSuccess());
    }

    @Test
    public void writeFailureReachesTheCaller() {
        FaceSearchDatabase db = database((method, args) -> {
            assertEquals("saveFeature", method);
            return HiFaceResult.failure(HiFaceErrorCode.DATABASE_ERROR, "write failed");
        });
        assertEquals(HiFaceErrorCode.DATABASE_ERROR,
                FaceSearchStore.saveFeature(db, "A", "feature", "", new FaceSearchStore.Request<>())
                        .requireError().getCode());
    }

    @Test
    public void cancelledEnrollmentDoesNotWrite() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.cancel();
        FaceSearchDatabase db = database((method, args) -> { throw new AssertionError(method); });
        assertEquals(HiFaceErrorCode.CLOSED,
                FaceSearchStore.saveFeature(db, "A", "feature", "", request).requireError().getCode());
    }
}
