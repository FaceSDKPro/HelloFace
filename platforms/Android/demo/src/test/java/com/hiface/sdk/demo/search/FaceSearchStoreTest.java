package com.hiface.sdk.demo.search;

import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.search.FaceSearchDatabase;
import com.hiface.sdk.search.FaceSearchEntry;
import com.hiface.sdk.search.FaceSearchFeatureEntry;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.lang.reflect.Field;
import java.lang.reflect.Proxy;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Queue;
import java.util.concurrent.AbstractExecutorService;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.function.BiFunction;
import org.junit.Test;
import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

public final class FaceSearchStoreTest {
    @Test
    public void imagePrefetchUsesFiveOrSixDownloadsBasedOnHeapLimit() {
        long boundary = 256L * 1024 * 1024;
        assertEquals(5, FaceSearchStore.imagePrefetchCount(boundary - 1));
        assertEquals(6, FaceSearchStore.imagePrefetchCount(boundary));
        assertEquals(6, FaceSearchStore.imagePrefetchCount(2 * boundary));
    }

    @Test
    public void imageDownloadsHandlePartialReadsAndUnknownLength() throws Exception {
        byte[] bytes = {1, 2, 3, 4};
        for (int length : new int[]{-1, bytes.length}) {
            ByteArrayInputStream input = new ByteArrayInputStream(bytes) {
                @Override
                public synchronized int read(byte[] target, int offset, int count) {
                    return super.read(target, offset, Math.min(1, count));
                }
            };
            assertArrayEquals(bytes, FaceSearchStore.readImage(input, length, new FaceSearchStore.Request<>()));
        }
    }

    @Test
    public void imageDownloadsRejectMismatchedLengths() {
        byte[] bytes = {1, 2, 3};
        for (int length : new int[]{2, 4}) {
            assertThrows(IOException.class, () -> FaceSearchStore.readImage(
                    new ByteArrayInputStream(bytes), length, new FaceSearchStore.Request<>()));
        }
    }

    @Test
    public void imageDownloadsEnforceFifteenMiBWithOrWithoutAContentLength() throws IOException {
        int limit = 15 * 1024 * 1024;
        byte[] bytes = new byte[limit + 1];
        for (int length : new int[]{limit, -1}) {
            assertEquals(limit, FaceSearchStore.readImage(new ByteArrayInputStream(bytes, 0, limit),
                    length, new FaceSearchStore.Request<>()).length);
        }
        for (int length : new int[]{limit + 1, -1}) {
            ByteArrayInputStream input = new ByteArrayInputStream(bytes);
            IOException error = assertThrows(IOException.class, () -> FaceSearchStore.readImage(
                    input, length, new FaceSearchStore.Request<>()));
            assertEquals("Image exceeds 15 MiB", error.getMessage());
            if (length > 0) assertEquals(bytes.length, input.available());
        }
    }

    @Test
    public void imageDownloadsStopWithOrWithoutAContentLength() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.stop();
        byte[] bytes = {1, 2, 3};
        for (int length : new int[]{-1, bytes.length}) {
            ByteArrayInputStream input = new ByteArrayInputStream(bytes);
            assertThrows(IOException.class, () -> FaceSearchStore.readImage(input, length, request));
            assertEquals(bytes.length, input.available());
        }
    }

    @Test
    public void stoppingOnLastChunkSkipsTheNextNetworkRead() {
        byte[] bytes = {1, 2, 3};
        for (int length : new int[]{-1, bytes.length}) {
            FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
            ByteArrayInputStream input = new ByteArrayInputStream(bytes) {
                @Override
                public synchronized int read(byte[] target, int offset, int count) {
                    assertTrue("Unexpected extra chunk read", available() > 0);
                    int read = super.read(target, offset, count);
                    request.stop();
                    return read;
                }

                @Override
                public int read() {
                    throw new AssertionError("Unexpected trailing read after stop");
                }
            };
            assertThrows(IOException.class, () -> FaceSearchStore.readImage(input, length, request));
        }
    }

    @Test
    public void photoIdsUseBatchFolderOrProviderAndStripOnlyFinalExtension() throws Exception {
        assertEquals("研发部_张三.正面", FaceSearchStore.localPhotoId("", "研发部", "张三.正面.JPEG"));
        assertEquals("一班_张三", FaceSearchStore.localPhotoId(" 一班 ", "相机", "张三.jpg"));
        assertEquals("一班_张三", FaceSearchStore.localPhotoId("", "一班", "张三.png"));
        assertEquals("张三", FaceSearchStore.localPhotoId("", null, "张三"));
        for (String bad : new String[]{null, "  .jpg", "hidden/name.jpg", String.join("", Collections.nCopies(342, "张"))}) {
            try {
                FaceSearchStore.localPhotoId("", null, bad);
                fail("Invalid photo name must be skipped");
            } catch (java.io.IOException expected) {
                // The import continues with the next selected photo.
            }
        }
    }

    @Test
    public void separatePagesSaveTheSameIdInOrder() throws Exception {
        CountDownLatch firstWriting = new CountDownLatch(1);
        CountDownLatch secondOpened = new CountDownLatch(1);
        List<String> features = Collections.synchronizedList(new ArrayList<>());
        FaceSearchDatabase db = database((method, args) -> {
            assertEquals("saveFeature", method);
            assertEquals("same", args[0]);
            if ("A".equals(args[1])) {
                firstWriting.countDown();
                try {
                    assertTrue(secondOpened.await(5, TimeUnit.SECONDS));
                } catch (InterruptedException e) {
                    throw new AssertionError(e);
                }
            }
            features.add((String) args[1]);
            return HiFaceResult.success(true);
        });
        ExecutorService firstWorker = Executors.newSingleThreadExecutor();
        ExecutorService secondWorker = Executors.newSingleThreadExecutor();
        Queue<Runnable> main = new ConcurrentLinkedQueue<>();
        List<HiFaceResult<Boolean>> first = new ArrayList<>(), second = new ArrayList<>();
        try {
            FaceSearchStore storeA = new FaceSearchStore(firstWorker, dispatcher(main), () -> HiFaceResult.success(db));
            FaceSearchStore storeB = new FaceSearchStore(secondWorker, dispatcher(main), () -> {
                secondOpened.countDown();
                return HiFaceResult.success(db);
            });
            storeA.save("same", "A", "", first::add);
            assertTrue(firstWriting.await(5, TimeUnit.SECONDS));
            storeB.save("same", "B", "", second::add);
            firstWorker.submit(() -> {}).get(5, TimeUnit.SECONDS);
            secondWorker.submit(() -> {}).get(5, TimeUnit.SECONDS);
            drain(main);
            assertTrue(first.get(0).isSuccess());
            assertTrue(second.get(0).isSuccess());
            assertEquals(Arrays.asList("A", "B"), features);
        } finally {
            firstWorker.shutdownNow();
            secondWorker.shutdownNow();
        }
    }

    @Test
    public void cancellingQueuedWorkImmediatelyReleasesCallbacksAndInputs() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> {
                    throw new AssertionError("Cancelled work opened database");
                });
        FaceSearchStore.Request<?> request = store.save("A", "feature", "group",
                result -> fail("Cancelled callback"));
        request.cancel();
        // The worker has not advanced and the host still retains Request; release references immediately.
        //
        // 工作线程仍未推进，宿主也继续保存 Request；引用必须现在就释放。
        assertReleased(request);
        worker.drain();
        assertTrue(main.isEmpty());
    }

    @Test
    public void cancellingPostedResultImmediatelyRemovesItsPayloadAndCallback() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database((method, args) -> HiFaceResult.success(entry()))));
        FaceSearchStore.Request<?> request = store.find("A", result -> fail("Cancelled result"));
        worker.drain();
        assertEquals(1, main.size());
        request.cancel();
        assertTrue(main.isEmpty());
        assertReleased(request);
    }

    @Test
    public void completedHandleDoesNotRetainPageOrResult() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database((method, args) -> HiFaceResult.success(entry()))));
        List<String> delivered = new ArrayList<>();
        FaceSearchStore.Request<?> request = store.find("A", result -> delivered.add(result.requireValue().id));
        worker.drain();
        drain(main);
        assertEquals(Collections.singletonList("A"), delivered);
        assertReleased(request);
    }

    @Test
    public void slowMainQueueCoalescesImportProgressAndResumesPostingAfterDelivery() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> {
                    throw new AssertionError("Test only advances progress");
                });
        List<Integer> progress = new ArrayList<>();
        FaceSearchStore.Request<?> request = store.importFeatureDemo(
                value -> progress.add(value.processed), result -> fail("Unexpected completion"));
        for (int i = 1; i <= 1000; i++) {
            request.postProgress(i, 1000);
        }
        assertEquals(1, main.size());
        drain(main);
        assertEquals(Collections.singletonList(1000), progress);
        request.postProgress(1001, 1001);
        assertEquals(1, main.size());
        drain(main);
        assertEquals(Arrays.asList(1000, 1001), progress);
        request.cancel();
        request.postProgress(1002, 1002);
        assertReleased(request);
        assertTrue(main.isEmpty());
    }

    @Test
    public void closeStopsImportsAndDeliversSummaryAfterCleanup() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database((method, args) -> {
                    calls.add(method);
                    return method.equals("get") ? HiFaceResult.success(entry()) : null;
                })));
        FaceSearchStore.Request<?> posted = store.find("A", result -> fail("Late result"));
        worker.drain();
        FaceSearchStore.Request<?> queued = store.delete("A", result -> fail("Late deletion"));
        List<FaceSearchStore.ImportSummary> summaries = new ArrayList<>();
        FaceSearchStore.Request<?> progress = store.importFeatureDemo(
                value -> {
                }, result -> summaries.add(result.requireValue()));
        progress.postProgress(100, 1000);
        store.close();
        assertReleased(posted);
        assertReleased(queued);
        worker.drain();
        drain(main);
        assertReleased(progress);
        assertEquals(1, summaries.size());
        assertTrue(summaries.get(0).stopped);
        assertEquals(0, summaries.get(0).imported);
        assertEquals(Arrays.asList("get", "close"), calls);
    }

    @Test
    public void localPhotoLimitAndStopAreCheckedBeforeDecoding() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database((method, args) -> { throw new AssertionError(method); })));
        List<HiFaceResult<FaceSearchStore.ImportSummary>> results = new ArrayList<>();
        store.importPhotos(Collections.nCopies(101, null), "local-test", null, value -> fail(), results::add);
        FaceSearchStore.Request<?> batch = store.importPhotos(Collections.nCopies(100, null),
                "local-test", null, value -> fail(), results::add);
        batch.stop();
        worker.drain();
        drain(main);
        assertEquals(2, results.size());
        assertEquals(HiFaceErrorCode.INVALID_ARGUMENT, results.get(0).requireError().getCode());
        assertTrue(results.get(1).requireValue().stopped);
        assertEquals(0, results.get(1).requireValue().imported);
        assertEquals(0, results.get(1).requireValue().failed);
        assertReleased(batch);
    }

    @Test
    public void stopWhileOpeningStillDeliversImportCompletionBeforeClosing() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore[] holder = new FaceSearchStore[1];
        List<String> calls = new ArrayList<>();
        holder[0] = new FaceSearchStore(worker, dispatcher(main), () -> {
            holder[0].close();
            return HiFaceResult.success(database((method, args) -> {
                calls.add(method);
                return null;
            }));
        });
        List<FaceSearchStore.ImportSummary> summaries = new ArrayList<>();
        FaceSearchStore.Request<?> request = holder[0].importFeatureDemo(value -> {
                },
                result -> summaries.add(result.requireValue()));
        worker.drain();
        drain(main);
        assertEquals(1, summaries.size());
        assertTrue(summaries.get(0).stopped);
        assertEquals(0, summaries.get(0).imported);
        assertEquals(Collections.singletonList("close"), calls);
        assertReleased(request);
    }

    @Test
    public void softStopSavesTailAndReportsCommittedCount() {
        List<FaceSearchFeatureEntry> batch = new ArrayList<>();
        for (int i = 0; i < 37; i++) {
            batch.add(new FaceSearchFeatureEntry("tail" + i, "HF1:test", 0, "", "image"));
        }
        List<Integer> writes = new ArrayList<>();
        FaceSearchDatabase db = database((method, args) -> {
            assertEquals("saveFeatures", method);
            writes.add(((List<?>) args[0]).size());
            return HiFaceResult.success(true);
        });
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.stop();
        HiFaceResult<FaceSearchStore.ImportSummary> result = FaceSearchStore.finishImport(
                db, request, batch, 100, 2, 139, 1000, null);
        assertTrue(result.isSuccess());
        assertEquals(137, result.requireValue().imported);
        assertEquals(2, result.requireValue().failed);
        assertTrue(result.requireValue().stopped);
        assertEquals(137, request.savedCount());
        assertTrue(batch.isEmpty());
        assertEquals(Collections.singletonList(37), writes);
    }

    @Test
    public void completedImportCountsTheSavedTailAndFailedImagesOnce() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        List<FaceSearchFeatureEntry> batch = new ArrayList<>(Collections.singletonList(
                new FaceSearchFeatureEntry("last", "HF1:test", 0, "", "image")));
        List<Integer> writes = new ArrayList<>();
        FaceSearchDatabase db = database((method, args) -> {
            assertEquals("saveFeatures", method);
            writes.add(((List<?>) args[0]).size());
            return HiFaceResult.success(true);
        });
        HiFaceResult<FaceSearchStore.ImportSummary> result = FaceSearchStore.finishImport(
                db, request, batch, 100, 2, 103, 103, null);
        FaceSearchStore.ImportSummary summary = result.requireValue();
        assertFalse(summary.stopped);
        assertEquals(101, summary.imported);
        assertEquals(2, summary.failed);
        assertEquals(101, request.savedCount());
        assertEquals(Collections.singletonList(1), writes);
        assertTrue(batch.isEmpty());
    }

    @Test
    public void cancellationAfterStopDiscardsThePendingBatch() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.postProgress(100, 200, 100, 0);
        request.stop();
        request.cancel();
        List<FaceSearchFeatureEntry> batch = new ArrayList<>(Collections.singletonList(
                new FaceSearchFeatureEntry("last", "HF1:test", 0, "", "image")));
        FaceSearchDatabase db = database((method, args) -> {
            throw new AssertionError("Cancelled import attempted " + method);
        });
        HiFaceResult<FaceSearchStore.ImportSummary> result = FaceSearchStore.finishImport(
                db, request, batch, 100, 0, 101, 200, null);
        assertTrue(result.isFailure());
        assertEquals(HiFaceErrorCode.CLOSED, result.requireError().getCode());
        assertEquals(100, request.savedCount());
    }

    @Test
    public void failedTailDoesNotInflateSavedCount() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.postProgress(104, 1000, 100, 1);
        request.stop();
        List<FaceSearchFeatureEntry> batch = new ArrayList<>(Collections.singletonList(
                new FaceSearchFeatureEntry("tail", "HF1:test", 0, "", "image")));
        FaceSearchDatabase db = database((method, args) -> HiFaceResult.failure(
                new HiFaceError(HiFaceErrorCode.DATABASE_ERROR, "disk full", null)));
        assertTrue(FaceSearchStore.finishImport(db, request, batch, 100, 1, 104, 1000, null).isFailure());
        assertEquals(100, request.savedCount());
        assertEquals(1, batch.size());
    }

    @Test
    public void stopAtEndReportsCompletedRatherThanPartialImport() {
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        request.stop();
        HiFaceResult<FaceSearchStore.ImportSummary> result = FaceSearchStore.finishImport(
                null, request, new ArrayList<>(), 1000, 0, 1000, 1000, null);
        assertEquals(1000, result.requireValue().imported);
        assertFalse(result.requireValue().stopped);
    }

    @Test
    public void rejectedMainPostReleasesRequestReferences() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        QueuedDispatcher dispatcher = new QueuedDispatcher(main);
        dispatcher.reject = true;
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher,
                () -> HiFaceResult.success(database((method, args) -> HiFaceResult.success(entry()))));
        FaceSearchStore.Request<?> result = store.find("A", value -> fail("Rejected result"));
        worker.drain();
        assertReleased(result);
        FaceSearchStore.Request<?> progress = store.importFeatureDemo(
                value -> fail("Rejected progress"), value -> fail("Rejected completion"));
        progress.postProgress(1, 1000);
        assertReleased(progress);
        assertTrue(main.isEmpty());
    }

    @Test
    public void cancellingInFlightSqlClearsUiAndDoesNotPostItsLateResult() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore.Request<?>[] request = new FaceSearchStore.Request<?>[1];
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database((method, args) -> {
                    request[0].cancel();
                    assertReleased(request[0]);
                    return HiFaceResult.success(entry());
                })));
        request[0] = store.find("A", result -> fail("Late SQL result"));
        worker.drain();
        assertTrue(main.isEmpty());
    }

    private static void assertReleased(FaceSearchStore.Request<?> request) {
        try {
            for (String name : Arrays.asList("task", "callback", "result", "progress",
                    "pendingProgress", "owner")) {
                Field field = FaceSearchStore.Request.class.getDeclaredField(name);
                field.setAccessible(true);
                assertNull(name + " still retains request resources", field.get(request));
            }
        } catch (ReflectiveOperationException error) {
            throw new AssertionError(error);
        }
    }

    private static FaceSearchStore.Dispatcher dispatcher(Queue<Runnable> queue) {
        return new QueuedDispatcher(queue);
    }

    private static final class QueuedDispatcher implements FaceSearchStore.Dispatcher {
        final Queue<Runnable> queue;
        boolean reject;

        QueuedDispatcher(Queue<Runnable> queue) {
            this.queue = queue;
        }

        @Override
        public boolean post(Object token, Runnable action) {
            if (reject) {
                return false;
            }
            queue.add(new Posted(token, action));
            return true;
        }

        @Override
        public void remove(Object token) {
            queue.removeIf(action -> ((Posted) action).token == token);
        }
    }

    private static final class Posted implements Runnable {
        final Object token;
        final Runnable action;

        Posted(Object token, Runnable action) {
            this.token = token;
            this.action = action;
        }

        @Override
        public void run() {
            action.run();
        }
    }

    @Test
    public void cancelledReadSkipsDatabaseWorkWithoutCancellingTheNextRead() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchDatabase database = database((method, args) -> {
            assertEquals("get", method);
            calls.add((String) args[0]);
            return HiFaceResult.success(entry());
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        FaceSearchStore.Request<?> oldRead = store.find("old", result -> fail("Stale query"));
        oldRead.cancel();
        List<String> delivered = new ArrayList<>();
        store.find("A", result -> delivered.add(result.requireValue().id));
        worker.drain();
        drain(main);
        assertEquals(Collections.singletonList("A"), calls);
        assertEquals(Collections.singletonList("A"), delivered);
    }

    @Test
    public void cancellingReadAfterSqlCompletesSuppressesItsPostedCallback() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchDatabase database = database((method, args) -> {
            assertEquals("get", method);
            return HiFaceResult.success(entry());
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        FaceSearchStore.Request<?> read = store.find("A", result -> fail("Cancelled result"));
        worker.drain();
        assertEquals(1, main.size());
        read.cancel();
        drain(main);
    }

    @Test
    public void opensBeforeReadsAndDeliversPageOnlyOnMainQueue() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchDatabase database = database((method, args) -> {
            calls.add(method);
            if (method.equals("count")) {
                assertArrayEquals(new Object[]{null, null}, args);
                return HiFaceResult.success(21L);
            }
            assertEquals("listRecent", method);
            assertArrayEquals(new Object[]{null, null, 20, 20}, args);
            return HiFaceResult.success(Collections.singletonList(entry()));
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main), () -> {
            calls.add("open");
            return HiFaceResult.success(database);
        });
        List<FaceSearchStore.Page> pages = new ArrayList<>();
        store.loadPage(20, 20, result -> pages.add(result.requireValue()));
        assertTrue(calls.isEmpty());
        worker.drain();
        assertEquals(Arrays.asList("open", "count", "listRecent"), calls);
        assertTrue(pages.isEmpty());
        main.remove().run();
        FaceSearchStore.Page page = pages.get(0);
        assertEquals(21L, page.total);
        assertEquals(1, page.people.size());
        assertEquals("A", page.people.get(0).id);
        assertEquals("1A", page.people.get(0).group);
        assertEquals("VIP", page.people.get(0).tag);
    }

    @Test
    public void firstPageIsAnIndependentReadOnlyAdapterSnapshot() {
        List<FaceSearchEntry> entries = new ArrayList<>(
                Collections.singletonList(entry("A", "VIP", "1A")));
        FaceSearchStore.Page page = new FaceSearchStore.Page(1, entries);
        entries.clear();
        assertEquals(1, page.people.size());
        assertEquals("A", page.people.get(0).id);
        try {
            page.people.clear();
            fail("The submitted page must not be modified in place");
        } catch (UnsupportedOperationException expected) {
            assertEquals(1, page.people.size());
        }
    }

    @Test
    public void mergePeopleUpdatesMetadataWithoutDuplicatingIds() {
        List<FaceSearchStore.Person> current = FaceSearchStore.people(Arrays.asList(
                entry("A", "old", "1A"), entry("B", "", "2B")));
        List<FaceSearchStore.Person> page = FaceSearchStore.people(Arrays.asList(
                entry("A", "new", "VIP"), entry("C", "guest", "3C")));

        List<FaceSearchStore.Person> merged = FaceSearchStore.mergePeople(current, page);

        assertEquals(3, merged.size());
        assertEquals(Arrays.asList("A", "B", "C"), Arrays.asList(
                merged.get(0).id, merged.get(1).id, merged.get(2).id));
        assertEquals("VIP", merged.get(0).group);
        assertEquals("new", merged.get(0).tag);
        // The original snapshot must remain unchanged while AsyncListDiffer compares lists.
        //
        // AsyncListDiffer 计算新旧列表期间，原快照必须保持不变。
        assertEquals("1A", current.get(0).group);
        assertEquals("old", current.get(0).tag);
        merged.clear();
        assertEquals(2, current.size());
        assertEquals(2, page.size());
    }

    @Test
    public void failedOpenCanBeRetriedByTheNextOperation() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        HiFaceError error = new HiFaceError(HiFaceErrorCode.DATABASE_ERROR, "cannot open", null);
        List<HiFaceError> errors = new ArrayList<>();
        int[] opens = {0};
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main), () -> {
            opens[0]++;
            return opens[0] == 1 ? HiFaceResult.failure(error)
                    : HiFaceResult.success(database((method, args) -> {
                assertEquals("get", method);
                return HiFaceResult.success(entry());
            }));
        });
        store.loadPage(0, 20, result -> errors.add(result.requireError()));
        List<String> delivered = new ArrayList<>();
        store.find("A", result -> delivered.add(result.requireValue().id));
        store.find("A", result -> delivered.add(result.requireValue().id));
        worker.drain();
        assertTrue(errors.isEmpty());
        drain(main);
        assertEquals(2, opens[0]);
        assertEquals(Collections.singletonList(error), errors);
        assertEquals(Arrays.asList("A", "A"), delivered);
    }

    @Test
    public void cancellingDeleteWhileOpeningDatabasePreventsTheMutation() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        FaceSearchStore.Request<?>[] request = new FaceSearchStore.Request<?>[1];
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main), () -> {
            request[0].cancel();
            return HiFaceResult.success(database((method, args) -> {
                if (!method.equals("close")) {
                    fail("Cancelled delete reached SQL");
                }
                return null;
            }));
        });
        request[0] = store.delete("A", result -> fail("Cancelled delete callback"));
        worker.drain();
        assertTrue(main.isEmpty());
        store.close();
        worker.drain();
    }

    @Test
    public void stoppingDownloadsDisconnectsActiveConnectionsAndRejectsLateDownloads() throws Exception {
        int[] disconnects = {0};
        HttpURLConnection connection = new HttpURLConnection(new URL("https://example.com/face.png")) {
            @Override
            public void disconnect() {
                disconnects[0]++;
            }

            @Override
            public boolean usingProxy() {
                return false;
            }

            @Override
            public void connect() {
                fail("Test must not access the network");
            }
        };
        FaceSearchStore.Request<?> request = new FaceSearchStore.Request<>();
        assertTrue(request.trackDownload(connection));
        request.cancel();
        assertFalse(request.trackDownload(connection));
        request.stopDownloads();
        assertEquals(1, disconnects[0]);
        request.stopDownloads();
        assertEquals(1, disconnects[0]);
        FaceSearchStore.Request<?> completed = new FaceSearchStore.Request<>();
        assertTrue(completed.trackDownload(connection));
        completed.stopDownloads();
        assertFalse(completed.trackDownload(connection));
        assertEquals(2, disconnects[0]);
    }

    @Test
    public void countFailureStopsPageRead() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        HiFaceResult<Long> failure = HiFaceResult.failure(HiFaceErrorCode.DATABASE_ERROR, "count");
        FaceSearchDatabase database = database((method, args) -> {
            assertEquals("count", method);
            return failure;
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        List<HiFaceError> errors = new ArrayList<>();
        store.loadPage(0, 20, result -> errors.add(result.requireError()));
        worker.drain();
        drain(main);
        assertEquals(Collections.singletonList(failure.requireError()), errors);
    }

    @Test
    public void listFailureDoesNotReturnPartialPage() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        HiFaceResult<?> failure = HiFaceResult.failure(HiFaceErrorCode.CLOSED, "list");
        FaceSearchDatabase database = database((method, args) -> {
            if (method.equals("count")) {
                return HiFaceResult.success(1L);
            }
            assertEquals("listRecent", method);
            return failure;
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        List<HiFaceError> errors = new ArrayList<>();
        store.loadPage(0, 20, result -> errors.add(result.requireError()));
        worker.drain();
        drain(main);
        assertEquals(Collections.singletonList(failure.requireError()), errors);
    }

    @Test
    public void lookupPreservesNotFoundForTheEmptyResultUi() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        HiFaceResult<?> missing = HiFaceResult.failure(HiFaceErrorCode.NOT_FOUND, "missing");
        FaceSearchDatabase database = database((method, args) -> {
            assertEquals("get", method);
            assertArrayEquals(new Object[]{"A"}, args);
            return missing;
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        List<HiFaceError> errors = new ArrayList<>();
        store.find("A", result -> errors.add(result.requireError()));
        worker.drain();
        drain(main);
        assertEquals(Collections.singletonList(missing.requireError()), errors);
    }

    @Test
    public void closeBeforeWorkStartsSkipsOpeningAndQueuedOperations() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchDatabase database = database((method, args) -> {
            calls.add(method);
            assertEquals("close", method);
            return null;
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main), () -> {
            calls.add("open");
            return HiFaceResult.success(database);
        });
        store.delete("A", result -> fail("Closed page received a delete result"));
        store.close();
        store.close();
        store.find("A", result -> fail("Operation submitted after close"));
        worker.drain();
        assertTrue(calls.isEmpty());
        assertTrue(main.isEmpty());
        assertTrue(worker.isTerminated());
    }

    @Test
    public void closeSuppressesPostedCallbacksAndClosesAfterCompletedWork() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchDatabase database = database((method, args) -> {
            calls.add(method);
            if (method.equals("get")) {
                return HiFaceResult.success(entry());
            }
            assertEquals("close", method);
            return null;
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        store.find("A", result -> fail("Late callback reached destroyed page"));
        worker.drain();
        assertFalse(main.isEmpty());
        store.close();
        assertEquals(Collections.singletonList("get"), calls);
        drain(main);
        worker.drain();
        assertEquals(Arrays.asList("get", "close"), calls);
    }

    @Test
    public void mutationsAndCallbacksRunInOrder() {
        QueuedExecutor worker = new QueuedExecutor();
        Queue<Runnable> main = new ArrayDeque<>();
        List<String> calls = new ArrayList<>();
        FaceSearchDatabase database = database((method, args) -> {
            calls.add(method);
            if (method.equals("saveFeature")) {
                assertArrayEquals(new Object[]{"A", "feature", 0L, null, "1A"}, args);
            } else {
                assertEquals("delete", method);
                assertArrayEquals(new Object[]{"A"}, args);
            }
            return HiFaceResult.success(true);
        });
        FaceSearchStore store = new FaceSearchStore(worker, dispatcher(main),
                () -> HiFaceResult.success(database));
        List<String> delivered = new ArrayList<>();
        store.save("A", "feature", "1A", result -> {
            assertTrue(result.requireValue());
            delivered.add("save");
        });
        store.delete("A", result -> {
            assertTrue(result.requireValue());
            delivered.add("delete");
        });
        worker.drain();
        assertEquals(Arrays.asList("saveFeature", "delete"), calls);
        assertTrue(delivered.isEmpty());
        drain(main);
        assertEquals(Arrays.asList("save", "delete"), delivered);
    }

    private static FaceSearchEntry entry() {
        return entry("A", "VIP", "1A");
    }

    private static FaceSearchEntry entry(String id, String tag, String group) {
        String feature = "HF1:" + new String(new char[600]).replace('\0', 'A');
        return new FaceSearchEntry(id, feature, 0, tag, group);
    }

    private static FaceSearchDatabase database(BiFunction<String, Object[], Object> call) {
        return (FaceSearchDatabase) Proxy.newProxyInstance(FaceSearchDatabase.class.getClassLoader(),
                new Class<?>[]{FaceSearchDatabase.class},
                (proxy, method, args) -> call.apply(method.getName(), args));
    }

    private static void drain(Queue<Runnable> queue) {
        while (!queue.isEmpty()) {
            queue.remove().run();
        }
    }

    /**
     * Advance the database and main-thread queues separately to reproduce real lifecycle interleaving.
     *
     * 分别推进数据库队列和主线程队列，以重现真实生命周期的交错。
     */
    private static final class QueuedExecutor extends AbstractExecutorService {
        private final Queue<Runnable> queue = new ArrayDeque<>();
        private boolean shutdown;

        void drain() {
            FaceSearchStoreTest.drain(queue);
        }

        @Override
        public void execute(Runnable command) {
            if (shutdown) {
                throw new RejectedExecutionException();
            }
            queue.add(command);
        }

        @Override
        public void shutdown() {
            shutdown = true;
        }

        @Override
        public boolean isShutdown() {
            return shutdown;
        }

        @Override
        public boolean isTerminated() {
            return shutdown && queue.isEmpty();
        }

        @Override
        public boolean awaitTermination(long timeout, TimeUnit unit) {
            return isTerminated();
        }

        @Override
        public List<Runnable> shutdownNow() {
            shutdown = true;
            List<Runnable> pending = new ArrayList<>(queue);
            queue.clear();
            return pending;
        }
    }
}
