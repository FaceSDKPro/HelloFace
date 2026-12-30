package com.hiface.sdk.demo.search;

import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.search.FaceSearchDatabase;

import java.lang.reflect.Proxy;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

import org.junit.Test;

import static org.junit.Assert.*;

public final class ImageSearchOptimizationTest {
    @Test
    public void galleryReusesOneOpenAndRetriesAfterPreparationFailure() {
        AtomicInteger opened = new AtomicInteger();
        AtomicInteger warmed = new AtomicInteger();
        AtomicInteger closed = new AtomicInteger();
        ImageSearchGallery page = new ImageSearchGallery(() -> {
            if (opened.incrementAndGet() == 1) {
                return HiFaceResult.failure(HiFaceErrorCode.BUSY, "busy");
            }
            return HiFaceResult.success((FaceSearchDatabase) Proxy.newProxyInstance(
                    getClass().getClassLoader(), new Class<?>[]{FaceSearchDatabase.class}, (proxy, method, args) -> {
                        if (method.getName().equals("warmUp")) {
                            return warmed.incrementAndGet() == 1
                                    ? HiFaceResult.failure(HiFaceErrorCode.BUSY, "busy")
                                    : HiFaceResult.success(true);
                        }
                        if (method.getName().equals("close")) {
                            closed.incrementAndGet();
                            return null;
                        }
                        throw new AssertionError(method.getName());
                    }));
        });
        page.prepare();
        page.prepare();
        assertEquals(1, closed.get());
        page.prepare();
        FaceSearchDatabase first = page.get().requireValue();
        page.prepare();
        assertSame(first, page.get().requireValue());
        assertEquals(3, opened.get());
        assertEquals(2, warmed.get());
        page.close();
        page.close();
        assertEquals(2, closed.get());
        assertNotSame(first, page.get().requireValue());
        page.close();
        assertEquals(3, closed.get());
    }

    @Test
    public void onlyOneDecodeRunsAheadAndUnreadablePhotoKeepsItsPosition() throws Exception {
        CountDownLatch second = new CountDownLatch(1);
        AtomicInteger decoded = new AtomicInteger();
        try (PhotoLookahead<Integer> photos = new PhotoLookahead<>(4, index -> {
            assertEquals(decoded.getAndIncrement(), index);
            if (index == 1) second.countDown();
            return index == 1 ? null : index;
        }, value -> fail("Already transferred"))) {
            assertEquals(Integer.valueOf(0), photos.next());
            assertTrue(second.await(3, TimeUnit.SECONDS));
            assertEquals(2, decoded.get());
            assertNull(photos.next());
            assertEquals(Integer.valueOf(2), photos.next());
            assertEquals(Integer.valueOf(3), photos.next());
        }
    }

    @Test
    public void providerCompletingAfterStopReleasesOnlyThePendingPhoto() throws Exception {
        CountDownLatch started = new CountDownLatch(1);
        CountDownLatch finish = new CountDownLatch(1);
        CountDownLatch released = new CountDownLatch(1);
        AtomicInteger calls = new AtomicInteger();
        try (PhotoLookahead<Integer> photos = new PhotoLookahead<>(3, index -> {
            if (index == 1) {
                started.countDown();
                try {
                    finish.await(3, TimeUnit.SECONDS);
                } catch (InterruptedException ignored) {
                    // The provider still returns the decoded photo.
                }
            }
            return index;
        }, value -> {
            assertEquals(Integer.valueOf(1), value);
            calls.incrementAndGet();
            released.countDown();
        })) {
            assertEquals(Integer.valueOf(0), photos.next());
            assertTrue(started.await(3, TimeUnit.SECONDS));
        } finally {
            finish.countDown();
        }
        assertTrue(released.await(3, TimeUnit.SECONDS));
        assertEquals(1, calls.get());
    }

    @Test
    public void singlePhotoUsesTheCallingWorker() {
        Thread caller = Thread.currentThread();
        try (PhotoLookahead<Thread> photos = new PhotoLookahead<>(1,
                index -> Thread.currentThread(), value -> fail("Already transferred"))) {
            assertSame(caller, photos.next());
        }
    }
}
