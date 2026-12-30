package com.hiface.sdk.demo.search;

import android.content.ContentResolver;
import android.content.Context;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.util.JsonReader;
import android.util.JsonToken;
import android.util.Log;
import androidx.annotation.MainThread;
import androidx.annotation.Nullable;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.capture.FaceCaptureApi;
import com.hiface.sdk.capture.FaceCaptureConfig;
import com.hiface.sdk.capture.FaceCaptureOutput;
import com.hiface.sdk.capture.FaceCaptureResult;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.demo.comparison.FacePhotoPicker;
import com.hiface.sdk.demo.storage.FacePhotoStore;
import com.hiface.sdk.search.FaceFeatureFormat;
import com.hiface.sdk.search.FaceSearchDatabase;
import com.hiface.sdk.search.FaceSearchEntry;
import com.hiface.sdk.search.FaceSearchFeatureEntry;
import com.hiface.sdk.search.FaceSearchMetadata;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.CompletionService;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorCompletionService;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.TimeUnit;

/**
 * Demo enrollment and library storage: one handle per screen, serialized background access, and main-
 * thread results. Both bulk manifests come only from Demo assets, outside SDK AAR resources and public
 * protocols. Replace demo image URLs with authorized face-test images and use a CDN for business
 * integration.
 *
 * Demo 录入和库管理的存储入口：每个页面实例一个句柄，后台串行读写，结果统一回到主线程。
 * 存储与采集来源无关，公开最小录入入口供不同相机页面复用，避免重复实现覆盖与取消规则。
 * 两份批量清单只从 Demo assets 读取，不属于 SDK AAR 的资源或公开协议。
 * 图片清单仅供演示；业务接入时请换成已获授权的人脸测试图片 URL，并使用 CDN 加速。
 */
public final class FaceSearchStore implements AutoCloseable {
    static final int FEATURE_DEMO_COUNT = 10_000;
    static final int IMAGE_DEMO_COUNT = 200;
    private static final int DEMO_SCHEMA_VERSION = 1;
    private static final String FEATURE_FORMAT = "HF1";
    private static final String IMAGE_FORMAT = "url";
    private static final String FEATURE_DEMO_ASSET = "face_search/features_10000.json";
    private static final String IMAGE_DEMO_ASSET = "face_search/images_200.json";
    // Each screen opens its own connection. Keep a Demo write and its portrait update in the same order.
    private static final Object LIBRARY_WRITES = new Object();
    // Rows per database transaction; image imports flush smaller batches while extracting serially.
    private static final int WRITE_BATCH_SIZE = 1_000;
    private static final int IMAGE_WRITE_BATCH_SIZE = 100;
    private static final int IMAGE_PREFETCH_COUNT = imagePrefetchCount(Runtime.getRuntime().maxMemory());
    private static final int MAX_IMAGE_MIB = 15;
    private static final int MAX_IMAGE_BYTES = MAX_IMAGE_MIB * 1024 * 1024;
    private static final String IMAGE_TOO_LARGE = "Image exceeds " + MAX_IMAGE_MIB + " MiB";
    private static final String TAG = "FaceSearchImport";

    /**
     * Completion receiver for an asynchronous store operation. Delivery belongs to its request lifetime
     * and uses the store dispatcher.
     *
     * 异步库操作的完成接收器；交付归属对应请求生命周期，并通过库调度器执行。
     */
    public interface Callback<T> {
        void onResult(HiFaceResult<T> result);
    }

    /**
     * Receives import progress counters for presentation without transferring image or feature payloads.
     *
     * 接收导入进度计数供展示，不传递图像或特征负载。
     */
    interface ProgressCallback {
        void onProgress(ImportProgress progress);
    }

    /**
     * Token-scoped callback posting/removal boundary. Cancellation removes pending deliveries without
     * coupling store operations to a concrete UI dispatcher.
     *
     * 按标记投递/移除回调的边界；取消时移除待交付任务，使库操作不依赖具体 UI 调度器。
     */
    interface Dispatcher {
        boolean post(Object token, Runnable action);

        void remove(Object token);
    }

    /**
     * Connection-opening dependency returning either an owned SDK database connection or its explicit
     * error.
     *
     * 开库依赖，返回由调用方持有的 SDK 数据库连接或明确错误。
     */
    interface Opener {
        HiFaceResult<FaceSearchDatabase> open();
    }

    /**
     * Store operation executed with the worker-owned database and its cancellation-aware request
     * context.
     *
     * 使用工作线程持有的数据库及可感知取消的请求上下文执行的库操作。
     */
    private interface Task<T> {
        HiFaceResult<T> run(FaceSearchDatabase database, Request<?> request);
    }

    /**
     * Invalidate old tasks: skip work not yet started and suppress callbacks while preserving committed
     * database batches.
     *
     * 使旧任务失效：跳过尚未开始的工作并抑制结果回调；已提交的数据库批次保持有效。
     */
    public static final class Request<T> {
        private int blurry;
        // Cancellation suppresses delivery. A graceful import stop still publishes its final summary.
        private volatile boolean cancelled;
        private volatile boolean stopRequested;
        // Number of rows saved so far, including any batches that completed before a stop.
        private volatile int savedCount;
        private final boolean importOperation;
        private boolean finished;
        private Task<T> task;
        private Callback<T> callback;
        private HiFaceResult<T> result;
        private ProgressCallback progress;
        // Keep the newest progress update while one main-thread delivery is queued.
        private ImportProgress pendingProgress;
        private boolean progressPosted;
        private final Dispatcher main;
        // Owning store's live-request set; completion/cancellation detaches this request from it.
        private Set<Request<?>> owner;
        private boolean downloadsStopped;
        private final List<HttpURLConnection> connections = new ArrayList<>();

        Request() {
            main = null;
            importOperation = false;
        }

        private Request(Task<T> task, Callback<T> callback, ProgressCallback progress,
                Dispatcher main, Set<Request<?>> owner, boolean importOperation) {
            this.task = task;
            this.callback = callback;
            this.progress = progress;
            this.main = main;
            this.owner = owner;
            this.importOperation = importOperation;
        }

        /**
         * Stop new input but retain the completion callback so the import thread can save the extracted final
         * batch.
         *
         * 停止新输入但保留完成回调，让导入线程保存已提取的尾批。
         */
        @MainThread
        void stop() {
            stopRequested = true;
            synchronized (this) {
                if (connections.isEmpty()) {
                    downloadsStopped = true;
                    return;
                }
                if (downloadsStopped) {
                    return;
                }
                downloadsStopped = true;
            }
            new Thread(this::stopDownloads, "HiFaceDemo-StopDownload").start();
        }

        int savedCount() {
            return savedCount;
        }

        /**
         * Cancel later work and pending callbacks; allow SQL and image inference already running to finish.
         *
         * 取消后续工作及待交付回调；已经执行的 SQL 或图片推理自然结束。
         */
        @MainThread
        public synchronized void cancel() {
            cancelled = true;
            releaseLocked();
        }

        private synchronized Task<T> takeTask() {
            Task<T> value = task;
            task = null;
            return cancelled || finished ? null : value;
        }

        private synchronized void complete(HiFaceResult<T> value) {
            if (cancelled || finished) {
                return;
            }
            result = value;
            if (!main.post(this, this::deliverResult)) {
                cancel();
            }
        }

        private void deliverResult() {
            Callback<T> delivery;
            HiFaceResult<T> value;
            synchronized (this) {
                if (cancelled || finished) {
                    return;
                }
                delivery = callback;
                value = result;
                finished = true;
                releaseLocked();
            }
            if (delivery != null && value != null) {
                delivery.onResult(value);
            }
        }

        /**
         * Retain only the latest progress when the main thread is slow instead of queuing a callback for each image.
         *
         * 主线程慢时只保留最新进度，避免逐张积压图片的 UI 回调。
         */
        synchronized void postProgress(int processed, int total) {
            postProgress(processed, total, savedCount, 0);
        }

        synchronized void postProgress(int processed, int total, int imported, int failed) {
            savedCount = imported;
            if (cancelled || finished || progress == null) {
                return;
            }
            pendingProgress = new ImportProgress(processed, total, imported, failed);
            if (progressPosted) {
                return;
            }
            progressPosted = true;
            if (!main.post(this, this::deliverProgress)) {
                cancel();
            }
        }

        private void deliverProgress() {
            ProgressCallback delivery;
            ImportProgress value;
            synchronized (this) {
                if (cancelled || finished) {
                    return;
                }
                delivery = progress;
                value = pendingProgress;
                pendingProgress = null;
                progressPosted = false;
            }
            if (delivery != null && value != null) {
                delivery.onProgress(value);
            }
        }

        /**
         * Queued tasks retain only Request; cancellation immediately releases the screen, result, and
         * unstarted input.
         *
         * 排队任务只持有 Request；取消时立即释放页面、结果和尚未执行的输入。
         */
        private void releaseLocked() {
            task = null;
            callback = null;
            result = null;
            progress = null;
            pendingProgress = null;
            progressPosted = false;
            if (main != null) {
                main.remove(this);
            }
            if (owner != null) {
                owner.remove(this);
                owner = null;
            }
        }

        // Both signals stop new input. Only a graceful stop can commit the pending batch.
        private boolean isStopping() {
            return cancelled || stopRequested;
        }

        synchronized boolean trackDownload(HttpURLConnection connection) {
            if (isStopping() || downloadsStopped) {
                return false;
            }
            connections.add(connection);
            return true;
        }

        synchronized void untrackDownload(HttpURLConnection connection) {
            connections.remove(connection);
        }

        /**
         * Disconnect on the import thread to avoid blocking UI; synchronize registration and stopping so newly
         * started downloads are not missed.
         *
         * 在导入线程断开网络，避免关闭连接阻塞 UI；登记和停止互斥，不能漏掉刚启动的下载。
         */
        void stopDownloads() {
            List<HttpURLConnection> pending;
            synchronized (this) {
                downloadsStopped = true;
                pending = new ArrayList<>(connections);
                connections.clear();
            }
            for (HttpURLConnection connection : pending) {
                connection.disconnect();
            }
        }
    }

    /**
     * Lists need only ID, group, and tag; do not retain feature vectors on the main thread or in the
     * Adapter.
     *
     * 列表只需要 ID、分组和标签，不把特征向量保留到主线程或 Adapter。
     */
    static final class Person {
        final String id;
        final String group;
        final String tag;

        Person(FaceSearchMetadata entry) {
            id = entry.getFaceId();
            group = entry.getGroup();
            tag = entry.getTag();
        }
    }

    /**
     * Owned management-page metadata plus the whole-library count, detached from SDK result-buffer
     * lifetime.
     *
     * 独立持有的管理页资料及全库计数，不依赖 SDK 结果缓冲的寿命。
     */
    static final class Page {
        final long total;
        final List<Person> people;

        Page(long total, List<? extends FaceSearchMetadata> entries) {
            this.total = total;
            people = people(entries);
        }
    }

    /**
     * Immutable import counters separating processed inputs, declared total, committed entries, and
     * failures; progress never carries images or features to the screen.
     *
     * 不可变导入计数，区分已处理输入、声明总数、已提交条目及失败；进度不向页面传递图像或特征。
     */
    static final class ImportProgress {
        final int processed;
        final int total;
        final int imported;
        final int failed;

        ImportProgress(int processed, int total, int imported, int failed) {
            this.processed = processed;
            this.total = total;
            this.imported = imported;
            this.failed = failed;
        }
    }

    /**
     * Import completion counts and cooperative-stop status. Distinguish committed entries from
     * download/detection/extraction failures; stopping preserves completed writes.
     *
     * 导入完成计数及协作式停止状态，区分已提交条目与下载/检测/提取失败，停止保留已完成写入。
     */
    static final class ImportSummary {
        final int imported;
        final int failed;
        final boolean stopped;
        final int blurry;
        @Nullable final String singlePhotoId;

        ImportSummary(int imported, int failed) {
            this(imported, failed, false);
        }

        ImportSummary(int imported, int failed, boolean stopped) {
            this(imported, failed, stopped, null);
        }

        ImportSummary(int imported, int failed, boolean stopped, @Nullable String singlePhotoId) {
            this(imported, failed, stopped, singlePhotoId, 0);
        }

        ImportSummary(int imported, int failed, boolean stopped, @Nullable String singlePhotoId, int blurry) {
            this.blurry = blurry;
            this.singlePhotoId = singlePhotoId;
            this.imported = imported;
            this.failed = failed;
            this.stopped = stopped;
        }
    }

    /**
     * Image-import manifest record containing source URL, identity metadata, and optional update time
     * before download/extraction.
     *
     * 图片导入清单记录，下载/提取前保存来源 URL、身份资料及可选更新时间。
     */
    private static final class ImageEntry {
        String faceId;
        String imageUrl;
        String group = "";
        String tag = "";
        String extra = null;
        long updateTimeMillis;
    }

    /** One completed request. Only a successful result owns the decoder's pending bitmap. */
    private static final class PreparedImage {
        final ImageEntry entry;
        final Bitmap bitmap;
        final IOException error;

        PreparedImage(ImageEntry entry, Bitmap bitmap, IOException error) {
            this.entry = entry;
            this.bitmap = bitmap;
            this.error = error;
        }
    }

    private final ExecutorService worker;
    private final Dispatcher main;
    private final AssetManager assets;
    private final Opener opener;
    private final Set<Request<?>> requests = Collections.synchronizedSet(new HashSet<>());
    private FaceSearchDatabase database;
    private volatile boolean closed;
    private Context photoContext;

    /**
     * Create a serialized database thread for this screen and deliver all results on the main thread.
     *
     * 为页面创建串行数据库线程，任务结果统一投递到主线程。
     */
    public FaceSearchStore(Context context) {
        this(Executors.newSingleThreadExecutor(task -> new Thread(task, "HiFaceDemo-Database")),
                mainThreadDispatcher(),
                databaseOpener(context), context.getApplicationContext().getAssets());
        photoContext = context.getApplicationContext();
    }

    private static Dispatcher mainThreadDispatcher() {
        Handler handler = new Handler(Looper.getMainLooper());
        return new Dispatcher() {
            @Override
            public boolean post(Object token, Runnable action) {
                return handler.postAtTime(action, token, SystemClock.uptimeMillis());
            }

            @Override
            public void remove(Object token) {
                handler.removeCallbacksAndMessages(token);
            }
        };
    }

    /**
     * Retain only Application Context; the SDK chooses the database filename and storage path.
     *
     * 只保留 Application Context，由 SDK 决定人脸库文件名和存储路径。
     */
    private static Opener databaseOpener(Context context) {
        Context applicationContext = context.getApplicationContext();
        return () -> HiFaceSdk.openSearchDatabase(applicationContext);
    }

    // Allow host tests to control task and callback ordering without a camera or Android Looper.
    //
    // 允许主机测试控制任务与回调时序，不依赖相机或 Android Looper。
    FaceSearchStore(ExecutorService worker, Dispatcher main, Opener opener) {
        this(worker, main, opener, null);
    }

    private FaceSearchStore(ExecutorService worker, Dispatcher main, Opener opener,
            AssetManager assets) {
        this.worker = worker;
        this.main = main;
        this.assets = assets;
        this.opener = opener;
    }

    /**
     * Count first, then read the requested page and retain only the ID, group, and tag required by the UI.
     *
     * 先统计总数再读取指定页，将记录裁成界面所需的 ID、分组和标签。
     */
    @MainThread
    Request<Page> loadPage(int offset, int limit, Callback<Page> callback) {
        return execute((db, request) -> {
            HiFaceResult<Long> count = db.count(null, null);
            if (count.isFailure()) {
                return HiFaceResult.failure(count.requireError());
            }
            HiFaceResult<List<FaceSearchMetadata>> entries = db.listRecent(null, null, offset, limit);
            if (entries.isFailure()) {
                return HiFaceResult.failure(entries.requireError());
            }
            return HiFaceResult.success(new Page(count.requireValue(), entries.requireValue()));
        }, callback);
    }

    /**
     * Read a lightweight record by ID and pass not-found or other states unchanged to the screen.
     *
     * 按 ID 读取一条轻量记录，未找到等状态原样交给页面处理。
     */
    @MainThread
    Request<Person> find(String faceId, Callback<Person> callback) {
        return execute((db, request) -> {
            HiFaceResult<FaceSearchEntry> found = db.get(faceId);
            return found.isSuccess()
                    ? HiFaceResult.success(new Person(found.requireValue()))
                    : HiFaceResult.failure(found.requireError());
        }, callback);
    }

    /**
     * Update metadata only; do not create an inference SDK or modify HF1 features.
     *
     * 只修改客户资料，不创建推理 SDK，也不改 HF1 特征。
     */
    @MainThread
    Request<Boolean> updateMetadata(String faceId, String group, String tag, Callback<Boolean> callback) {
        return executeWrite((db, request) -> db.updateMetadata(faceId, group, tag, 0), callback);
    }

    /**
     * Delete the ID in the background; the return value indicates whether a record was actually removed.
     *
     * 后台删除指定 ID，返回值表示是否实际删除了记录。
     */
    @MainThread
    Request<Boolean> delete(String faceId, Callback<Boolean> callback) {
        return executeWrite((db, request) -> {
            HiFaceResult<Boolean> result = db.delete(faceId);
            if (result.isSuccess() && photoContext != null) {
                FacePhotoStore.SEARCH.remove(photoContext, faceId);
            }
            return result;
        }, callback);
    }

    /**
     * Stream HF1 text from bundled JSON and commit every 1,000 records atomically.
     *
     * 从 APK 内置 JSON 流式读取 HF1 文本，每 1000 条原子写入一次。
     */
    @MainThread
    Request<ImportSummary> importFeatureDemo(ProgressCallback progress, Callback<ImportSummary> callback) {
        return execute(this::importFeatureJson, callback, progress, true);
    }

    /**
     * Prefetch images from the bundled manifest and decode at most one image ahead of feature extraction.
     *
     * 按内置清单并发预取图片，最多提前解码一张，逐张提取特征。
     */
    @MainThread
    Request<ImportSummary> importImageDemo(FaceCaptureApi capture, ProgressCallback progress,
            Callback<ImportSummary> callback) {
        return execute((db, request) -> importImageJson(db, capture, request), callback, progress, true);
    }

    static final int LOCAL_PHOTO_LIMIT = 100;

    // Picker URIs are opaque. Only use names the provider exposes for the selected photo.
    private String photoId(Uri uri, String folder) throws IOException {
        if (ContentResolver.SCHEME_FILE.equals(uri.getScheme()) && uri.getPath() != null) {
            File file = new File(uri.getPath());
            File parent = file.getParentFile();
            return localPhotoId(folder, parent == null ? null : parent.getName(), file.getName());
        }
        try (Cursor row = photoContext.getContentResolver().query(uri, null, null, null, null)) {
            if (row == null || !row.moveToFirst()) throw new IOException("Missing photo metadata");
            int name = row.getColumnIndexOrThrow(OpenableColumns.DISPLAY_NAME);
            int bucket = row.getColumnIndex(MediaStore.Images.Media.BUCKET_DISPLAY_NAME);
            return localPhotoId(folder, bucket < 0 ? null : row.getString(bucket), row.getString(name));
        }
    }

    static String localPhotoId(String folder, @Nullable String bucket, String name) throws IOException {
        String prefix = folder.trim();
        if (prefix.isEmpty() && bucket != null) prefix = bucket.trim();
        if (name == null) throw new IOException("Missing photo name");
        int dot = name.lastIndexOf('.');
        String stem = (dot > 0 ? name.substring(0, dot) : name).trim();
        String id = prefix.isEmpty() ? stem : prefix + "_" + stem;
        if (stem.isEmpty() || id.indexOf('/') >= 0 || id.indexOf('\\') >= 0 || id.indexOf('\0') >= 0
                || id.indexOf('\n') >= 0 || id.indexOf('\r') >= 0 || id.getBytes(StandardCharsets.UTF_8).length > 1024) {
            throw new IOException("Invalid photo ID");
        }
        return id;
    }

    private static final class LocalPhoto {
        final String id;
        final Bitmap bitmap;

        LocalPhoto(String id, Bitmap bitmap) {
            this.id = id;
            this.bitmap = bitmap;
        }
    }

    @Nullable
    private LocalPhoto decodeLocalPhoto(Uri uri, String folder, Request<?> request) {
        if (request.isStopping()) return null;
        try {
            String id = photoId(uri, folder);
            if (request.isStopping()) return null;
            return new LocalPhoto(id, FacePhotoPicker.decode(photoContext.getContentResolver(), uri));
        } catch (IOException | RuntimeException unreadable) {
            return null;
        }
    }

    /** Decode at most one photo ahead. Inference, writes and progress stay in selection order. */
    @MainThread
    Request<ImportSummary> importPhotos(List<Uri> photos, String folder, FaceCaptureApi capture,
            ProgressCallback progress, Callback<ImportSummary> callback) {
        return execute((db, request) -> {
            if (photos.isEmpty() || photos.size() > LOCAL_PHOTO_LIMIT) return invalidImport("Choose 1 to 100 photos");
            int saved = 0, processed = 0;
            String singlePhotoId = null;
            try (PhotoLookahead<LocalPhoto> input = new PhotoLookahead<>(photos.size(),
                    index -> decodeLocalPhoto(photos.get(index), folder, request), photo -> photo.bitmap.recycle())) {
                while (processed < photos.size() && !request.isStopping()) {
                    LocalPhoto photo = input.next();
                    if (photo == null) {
                        if (request.isStopping() || Thread.currentThread().isInterrupted()) break;
                        processed++;
                        request.postProgress(processed, photos.size(), saved, processed - saved);
                        continue;
                    }
                    String id = photo.id;
                    Bitmap bitmap = photo.bitmap;
                    HiFaceResult<FaceCaptureResult> result;
                    try {
                        if (request.isStopping()) break;
                        result = capture.captureImageBlocking(bitmap, FaceCaptureConfig.builder().build());
                    } finally {
                        bitmap.recycle();
                    }
                    if (request.isStopping()) break;
                    if (result.isFailure()) {
                        HiFaceErrorCode code = result.requireError().getCode();
                        if (code == HiFaceErrorCode.IMAGE_FACE_TOO_BLURRY) request.blurry++;
                        else if (code != HiFaceErrorCode.IMAGE_NO_FACE && code != HiFaceErrorCode.IMAGE_FACE_TOO_SMALL) {
                            return HiFaceResult.failure(result.requireError());
                        }
                    } else {
                        FaceCaptureResult face = result.requireValue();
                        synchronized (LIBRARY_WRITES) {
                            HiFaceResult<Boolean> write = saveFeature(db, id, face.getFeature(), "", request);
                            if (write.isFailure()) return HiFaceResult.failure(write.requireError());
                            saved++;
                            if (photos.size() == 1) singlePhotoId = id;
                            FacePhotoStore.SEARCH.save(photoContext, id, face);
                        }
                    }
                    processed++;
                    request.postProgress(processed, photos.size(), saved, processed - saved);
                }
            }
            return HiFaceResult.success(new ImportSummary(saved, processed - saved, processed < photos.size(), singlePhotoId, request.blurry));
        }, callback, progress, true);
    }

    @MainThread
    public Request<Boolean> save(String faceId, String feature, String group,
            Callback<Boolean> callback) {
        return save(faceId, feature, null, group, callback);
    }

    /** Save the confirmed crop only after the feature commits. */
    @MainThread
    public Request<Boolean> save(String faceId, FaceCaptureResult capture, String group,
            Callback<Boolean> callback) {
        return save(faceId, capture.getFeature(), capture, group, callback);
    }

    private Request<Boolean> save(String faceId, String feature, @Nullable FaceCaptureResult capture, String group,
            Callback<Boolean> callback) {
        return executeWrite((db, request) -> {
            HiFaceResult<Boolean> result = saveFeature(db, faceId, feature, group, request);
            if (result.isSuccess() && photoContext != null) {
                if (capture == null) {
                    FacePhotoStore.SEARCH.remove(photoContext, faceId);
                } else {
                    FacePhotoStore.SEARCH.save(photoContext, faceId, capture);
                }
            }
            return result;
        }, callback);
    }

    private Request<Boolean> executeWrite(Task<Boolean> write, Callback<Boolean> callback) {
        return execute((db, request) -> {
            synchronized (LIBRARY_WRITES) {
                return request.cancelled ? HiFaceResult.failure(HiFaceErrorCode.CLOSED, "Library write cancelled")
                        : write.run(db, request);
            }
        }, callback);
    }

    private static HiFaceResult<Boolean> saveBatch(FaceSearchDatabase db, List<FaceSearchFeatureEntry> batch,
            @Nullable Context context, Request<?> request) {
        synchronized (LIBRARY_WRITES) {
            if (request.cancelled) {
                return HiFaceResult.failure(HiFaceErrorCode.CLOSED, "Import cancelled");
            }
            HiFaceResult<Boolean> result = db.saveFeatures(batch);
            if (result.isSuccess() && context != null) {
                FacePhotoStore.SEARCH.removeImported(context, batch);
            }
            return result;
        }
    }

    static HiFaceResult<Boolean> saveFeature(FaceSearchDatabase db, String faceId,
            String feature, String group, Request<?> request) {
        if (request.cancelled) {
            return HiFaceResult.failure(HiFaceErrorCode.CLOSED, "Enrollment save cancelled");
        }
        return db.saveFeature(faceId, feature, 0, null, group);
    }

    /**
     * Build an immutable display list without retaining feature arrays on the main thread.
     *
     * 提取不可修改的展示列表，避免把特征数组随列表一起保留到主线程。
     */
    static List<Person> people(List<? extends FaceSearchMetadata> entries) {
        List<Person> people = new ArrayList<>(entries.size());
        for (FaceSearchMetadata entry : entries) {
            people.add(new Person(entry));
        }
        return Collections.unmodifiableList(people);
    }

    /**
     * Records can move during paging; merge by ID, update metadata, and never append duplicates.
     *
     * 分页期间记录可能更新并移动位置；按 ID 合并，更新元数据且不向列表追加重复项。
     */
    static List<Person> mergePeople(List<Person> current, List<Person> page) {
        Map<String, Person> merged = new LinkedHashMap<>();
        for (Person person : current) {
            merged.put(person.id, person);
        }
        for (Person person : page) {
            merged.put(person.id, person);
        }
        return new ArrayList<>(merged.values());
    }

    private HiFaceResult<ImportSummary> importFeatureJson(FaceSearchDatabase db,
            Request<?> request) {
        if (request.stopRequested) {
            return HiFaceResult.success(new ImportSummary(0, 0, true));
        }
        if (assets == null) {
            return HiFaceResult.failure(HiFaceErrorCode.INTERNAL_ERROR, "Demo assets unavailable");
        }
        int imported = 0;
        List<FaceSearchFeatureEntry> batch = new ArrayList<>(WRITE_BATCH_SIZE);
        try (JsonReader reader = reader(FEATURE_DEMO_ASSET)) {
            reader.beginObject();
            int schemaVersion = -1;
            int entryCount = -1;
            String featureFormat = null;
            String featureSpaceId = null;
            boolean entriesFound = false;
            while (reader.hasNext()) {
                switch (reader.nextName()) {
                    case "schemaVersion":
                        schemaVersion = reader.nextInt();
                        continue;
                    case "entryCount":
                        entryCount = reader.nextInt();
                        continue;
                    case "featureFormat":
                        featureFormat = string(reader);
                        continue;
                    case "featureSpaceId":
                        featureSpaceId = string(reader);
                        continue;
                    case "entries":
                        break;
                    default:
                        reader.skipValue();
                        continue;
                }
                if (entriesFound) {
                    return invalidImport("Feature JSON contains duplicate entries");
                }
                if (schemaVersion != DEMO_SCHEMA_VERSION
                        || !FEATURE_FORMAT.equals(featureFormat)
                        || !FaceFeatureFormat.FEATURE_SPACE_ID.equals(featureSpaceId)
                        || entryCount != FEATURE_DEMO_COUNT) {
                    return invalidImport("Unsupported bundled feature JSON");
                }
                entriesFound = true;
                reader.beginArray();
                while (reader.hasNext()) {
                    if (request.isStopping()) {
                        return finishImport(db, request, batch, imported, 0, imported + batch.size(),
                                FEATURE_DEMO_COUNT, photoContext);
                    }
                    batch.add(readFeatureEntry(reader));
                    if (batch.size() == WRITE_BATCH_SIZE) {
                        HiFaceResult<Boolean> saved = saveBatch(db, batch, photoContext, request);
                        if (saved.isFailure()) {
                            return HiFaceResult.failure(saved.requireError());
                        }
                        imported += batch.size();
                        batch.clear();
                        request.postProgress(imported, FEATURE_DEMO_COUNT, imported, 0);
                    }
                }
                reader.endArray();
            }
            reader.endObject();
            if (!entriesFound) {
                return invalidImport("Feature JSON has no entries");
            }
            if (!batch.isEmpty()) {
                HiFaceResult<Boolean> saved = saveBatch(db, batch, photoContext, request);
                if (saved.isFailure()) {
                    return HiFaceResult.failure(saved.requireError());
                }
                imported += batch.size();
                request.postProgress(imported, FEATURE_DEMO_COUNT, imported, 0);
            }
            if (imported != FEATURE_DEMO_COUNT) {
                return invalidImport("Feature JSON entry count does not match its header");
            }
            return HiFaceResult.success(
                    new ImportSummary(imported, 0, request.stopRequested && imported < FEATURE_DEMO_COUNT));
        } catch (IOException | IllegalStateException | IllegalArgumentException error) {
            return HiFaceResult.failure(HiFaceErrorCode.INVALID_ARGUMENT,
                    "Invalid bundled feature JSON", error);
        }
    }

    private HiFaceResult<ImportSummary> importImageJson(FaceSearchDatabase db,
            FaceCaptureApi capture, Request<?> request) {
        if (request.stopRequested) {
            return HiFaceResult.success(new ImportSummary(0, 0, true));
        }
        if (assets == null) {
            return HiFaceResult.failure(HiFaceErrorCode.INTERNAL_ERROR, "Demo assets unavailable");
        }
        int processed = 0;
        int imported = 0;
        int failed = 0;
        List<FaceSearchFeatureEntry> batch = new ArrayList<>(IMAGE_WRITE_BATCH_SIZE);
        FaceCaptureConfig config = FaceCaptureConfig.builder().output(FaceCaptureOutput.FEATURE_ONLY).build();
        ExecutorService downloads = Executors.newFixedThreadPool(IMAGE_PREFETCH_COUNT,
                task -> new Thread(task, "HiFaceDemo-ImageDownload"));
        try (ImageDecoder decoder = new ImageDecoder(); JsonReader reader = reader(IMAGE_DEMO_ASSET)) {
            reader.beginObject();
            int schemaVersion = -1;
            int entryCount = -1;
            String imageFormat = null;
            boolean entriesFound = false;
            while (reader.hasNext()) {
                switch (reader.nextName()) {
                    case "schemaVersion":
                        schemaVersion = reader.nextInt();
                        continue;
                    case "entryCount":
                        entryCount = reader.nextInt();
                        continue;
                    case "imageFormat":
                        imageFormat = string(reader);
                        continue;
                    case "entries":
                        break;
                    default:
                        reader.skipValue();
                        continue;
                }
                if (entriesFound) {
                    return invalidImport("Image JSON contains duplicate entries");
                }
                if (schemaVersion != DEMO_SCHEMA_VERSION
                        || !IMAGE_FORMAT.equals(imageFormat)
                        || entryCount != IMAGE_DEMO_COUNT) {
                    return invalidImport("Unsupported bundled image JSON");
                }
                entriesFound = true;
                reader.beginArray();
                CompletionService<PreparedImage> completed =
                        new ExecutorCompletionService<>(downloads);
                int pending = prefetchImages(reader, completed, decoder, 0, request);
                while (pending > 0 && !request.isStopping()) {
                    PreparedImage prepared;
                    try {
                        // Check cancellation without waiting for a slow download to time out.
                        //
                        // 定时检查取消，不能等慢下载超时后才允许页面重新读库。
                        Future<PreparedImage> ready = completed.poll(200, TimeUnit.MILLISECONDS);
                        if (ready == null) {
                            continue;
                        }
                        prepared = ready.get();
                    } catch (InterruptedException error) {
                        Thread.currentThread().interrupt();
                        return cancelledImport();
                    } catch (ExecutionException error) {
                        return HiFaceResult.failure(HiFaceErrorCode.PROCESSING_FAILED,
                                "Demo image download failed", error);
                    }
                    // Refill the download window before handing the current bitmap to the SDK.
                    pending = prefetchImages(reader, completed, decoder, pending - 1, request);
                    if (request.isStopping()) {
                        break;
                    }
                    if (prepared.error != null) {
                        failed++;
                        Log.w(TAG, "Unable to prepare " + prepared.entry.faceId, prepared.error);
                    } else {
                        Bitmap bitmap = decoder.take(prepared);
                        try {
                            if (request.isStopping()) {
                                break;
                            }
                            FaceSearchFeatureEntry feature = extractImageFeature(
                                    capture, config, bitmap, prepared.entry, request);
                            if (feature == null) {
                                failed++;
                            } else {
                                batch.add(feature);
                            }
                        } finally {
                            bitmap.recycle();
                        }
                    }
                    processed++;
                    if (request.isStopping()) {
                        break;
                    }
                    if (batch.size() >= IMAGE_WRITE_BATCH_SIZE) {
                        HiFaceResult<Boolean> saved = saveBatch(db, batch, photoContext, request);
                        if (saved.isFailure()) {
                            return HiFaceResult.failure(saved.requireError());
                        }
                        imported += batch.size();
                        batch.clear();
                    }
                    // Only finishImport reports the final progress, after the last write.
                    if (processed < IMAGE_DEMO_COUNT) {
                        request.postProgress(processed, IMAGE_DEMO_COUNT, imported, failed);
                    }
                }
                // Stopping during prefetch can leave unread entries even when pending is zero.
                // Let finishImport distinguish cancellation from a stop before closing the array.
                if (request.isStopping()) {
                    return finishImport(db, request, batch, imported, failed, processed,
                            IMAGE_DEMO_COUNT, photoContext);
                }
                reader.endArray();
            }
            reader.endObject();
            if (!entriesFound) {
                return invalidImport("Image JSON has no entries");
            }
            if (processed != IMAGE_DEMO_COUNT) {
                return invalidImport("Image JSON entry count does not match its header");
            }
            return finishImport(db, request, batch, imported, failed, processed, IMAGE_DEMO_COUNT, photoContext);
        } catch (IOException | IllegalStateException | IllegalArgumentException error) {
            return HiFaceResult.failure(HiFaceErrorCode.INVALID_ARGUMENT,
                    "Invalid bundled image JSON", error);
        } finally {
            downloads.shutdownNow();
            request.stopDownloads();
        }
    }

    /** A bad image counts as one failure. Keep processing the remaining inputs. */
    @Nullable
    private static FaceSearchFeatureEntry extractImageFeature(FaceCaptureApi capture, FaceCaptureConfig config,
            Bitmap bitmap, ImageEntry entry, Request<?> request) {
        try {
            HiFaceResult<FaceCaptureResult> result = capture.captureImageBlocking(bitmap, config);
            if (result.isSuccess()) {
                return new FaceSearchFeatureEntry(entry.faceId, result.requireValue().getFeature(),
                        entry.updateTimeMillis, entry.tag, entry.group, FaceFeatureFormat.FEATURE_SPACE_ID, entry.extra);
            }
            HiFaceError error = result.requireError();
            if (error.getCode() == HiFaceErrorCode.IMAGE_FACE_TOO_BLURRY) {
                request.blurry++;
            }
            Log.w(TAG, entry.faceId + ": " + error);
        } catch (RuntimeException error) {
            Log.w(TAG, "Unable to extract " + entry.faceId, error);
        }
        return null;
    }

    /**
     * Save the tail on completion or graceful stop. Cancellation discards unsaved entries.
     *
     * 正常结束和主动停止都保存尾批。取消时丢弃未写入的记录。
     */
    static HiFaceResult<ImportSummary> finishImport(FaceSearchDatabase db, Request<?> request,
            List<FaceSearchFeatureEntry> batch, int imported, int failed, int processed,
            int total, @Nullable Context context) {
        if (request.cancelled) {
            return cancelledImport();
        }
        if (!batch.isEmpty()) {
            HiFaceResult<Boolean> saved = saveBatch(db, batch, context, request);
            if (saved.isFailure()) {
                return HiFaceResult.failure(saved.requireError());
            }
            imported += batch.size();
            batch.clear();
        }
        request.postProgress(processed, total, imported, failed);
        boolean stopped = request.stopRequested && processed < total;
        return HiFaceResult.success(new ImportSummary(imported, failed, stopped, null, request.blurry));
    }

    /**
     * Decode one image ahead on a download thread while the worker extracts the current face.
     * The worker owns a bitmap only after take(). Closing recycles an unclaimed result on every exit.
     *
     * 下载线程只提前解码一张，特征提取和写入仍然串行。未交给导入线程的图片在退出时统一释放。
     */
    private static final class ImageDecoder implements AutoCloseable {
        private Bitmap ready;
        private boolean closed;

        synchronized PreparedImage prepare(ImageEntry entry, byte[] encoded) throws IOException, InterruptedException {
            while (ready != null && !closed) {
                wait();
            }
            if (closed) {
                throw new InterruptedException("Import closed");
            }
            try {
                ready = FacePhotoPicker.decode(encoded);
            } catch (RuntimeException error) {
                throw new IOException("Unable to decode image", error);
            }
            return new PreparedImage(entry, ready, null);
        }

        synchronized Bitmap take(PreparedImage image) {
            if (ready == null || ready != image.bitmap) {
                throw new IllegalStateException("Unexpected image result");
            }
            ready = null;
            notifyAll();
            return image.bitmap;
        }

        @Override
        public synchronized void close() {
            closed = true;
            if (ready != null) {
                ready.recycle();
                ready = null;
            }
            notifyAll();
        }
    }

    static int imagePrefetchCount(long maxHeapBytes) {
        return maxHeapBytes >= 256L * 1024 * 1024 ? 6 : 5;
    }

    private static int prefetchImages(JsonReader reader,
            CompletionService<PreparedImage> downloads, ImageDecoder decoder, int pending,
            Request<?> request) throws IOException {
        while (!request.isStopping() && pending < IMAGE_PREFETCH_COUNT && reader.hasNext()) {
            ImageEntry entry = readImageEntry(reader);
            downloads.submit(() -> {
                try {
                    return decoder.prepare(entry, download(entry.imageUrl, request));
                } catch (IOException error) {
                    return new PreparedImage(entry, null, error);
                }
            });
            pending++;
        }
        return pending;
    }

    private JsonReader reader(String asset) throws IOException {
        return new JsonReader(new InputStreamReader(assets.open(asset), StandardCharsets.UTF_8));
    }

    private static FaceSearchFeatureEntry readFeatureEntry(JsonReader reader) throws IOException {
        String faceId = null;
        String feature = null;
        String group = "";
        String tag = "";
        String extra = null;
        long updateTimeMillis = 0;
        reader.beginObject();
        while (reader.hasNext()) {
            switch (reader.nextName()) {
                case "faceId":
                    faceId = string(reader);
                    break;
                case "feature":
                    feature = string(reader);
                    break;
                case "group":
                    group = string(reader);
                    break;
                case "extra":
                    extra = readExtra(reader);
                    break;
                case "tag":
                    tag = string(reader);
                    break;
                case "updateTimeMillis":
                    updateTimeMillis = reader.nextLong();
                    break;
                default:
                    reader.skipValue();
            }
        }
        reader.endObject();
        return new FaceSearchFeatureEntry(faceId, feature, updateTimeMillis, tag, group,
                FaceFeatureFormat.FEATURE_SPACE_ID, extra);
    }

    private static ImageEntry readImageEntry(JsonReader reader) throws IOException {
        ImageEntry entry = new ImageEntry();
        reader.beginObject();
        while (reader.hasNext()) {
            switch (reader.nextName()) {
                case "faceId":
                    entry.faceId = string(reader);
                    break;
                case "imageUrl":
                    entry.imageUrl = string(reader);
                    break;
                case "group":
                    entry.group = string(reader);
                    break;
                case "extra":
                    entry.extra = readExtra(reader);
                    break;
                case "tag":
                    entry.tag = string(reader);
                    break;
                case "updateTimeMillis":
                    entry.updateTimeMillis = reader.nextLong();
                    break;
                default:
                    reader.skipValue();
            }
        }
        reader.endObject();
        if (entry.faceId == null || entry.faceId.isEmpty()
                || entry.imageUrl == null || entry.imageUrl.isEmpty()) {
            throw new IllegalArgumentException("Image entry requires faceId and imageUrl");
        }
        return entry;
    }

    private static String readExtra(JsonReader reader) throws IOException {
        if (reader.peek() != JsonToken.NULL) return reader.nextString();
        reader.nextNull();
        return null;
    }

    private static String string(JsonReader reader) throws IOException {
        if (reader.peek() == JsonToken.NULL) {
            reader.nextNull();
            return "";
        }
        return reader.nextString();
    }

    /**
     * Bound compressed download size so an abnormal response cannot exhaust Demo memory.
     *
     * 下载阶段限制压缩数据大小，避免异常响应把 Demo 内存耗尽。
     */
    private static byte[] download(String value, Request<?> request) throws IOException {
        URL url = new URL(value);
        if (!"https".equals(url.getProtocol())) {
            throw new IOException("Only HTTPS image URLs are supported");
        }
        HttpURLConnection connection = (HttpURLConnection) url.openConnection();
        connection.setConnectTimeout(10_000);
        connection.setReadTimeout(20_000);
        connection.setInstanceFollowRedirects(true);
        try {
            if (!request.trackDownload(connection)) {
                throw new IOException("Import cancelled");
            }
            int status = connection.getResponseCode();
            if (status < 200 || status >= 300) {
                throw new IOException("HTTP " + status);
            }
            // The download cap fits in an int. getContentLengthLong() requires API 24.
            //
            // 下载上限在 int 范围内，使用 getContentLength() 兼容 API 23。
            int contentLength = connection.getContentLength();
            try (InputStream input = connection.getInputStream()) {
                return readImage(input, contentLength, request);
            }
        } finally {
            request.untrackDownload(connection);
            connection.disconnect();
        }
    }

    static byte[] readImage(InputStream input, int contentLength, Request<?> request) throws IOException {
        checkDownloadActive(request);
        if (contentLength > MAX_IMAGE_BYTES) {
            throw new IOException(IMAGE_TOO_LARGE);
        }
        // Known lengths need just one array. Reject truncated responses before decoding.
        // Content-Length may be absent, so also enforce the size cap on streamed responses.
        if (contentLength > 0) {
            byte[] bytes = new byte[contentLength];
            int offset = 0;
            while (offset < bytes.length) {
                int count = input.read(bytes, offset, bytes.length - offset);
                checkDownloadActive(request);
                if (count < 0) {
                    throw new IOException("Truncated image");
                }
                offset += count;
            }
            if (input.read() != -1) {
                throw new IOException("Unexpected image length");
            }
            return bytes;
        }
        ByteArrayOutputStream output = new ByteArrayOutputStream(16 * 1024);
        byte[] buffer = new byte[16 * 1024];
        int total = 0;
        int read;
        while ((read = input.read(buffer)) != -1) {
            checkDownloadActive(request);
            total += read;
            if (total > MAX_IMAGE_BYTES) {
                throw new IOException(IMAGE_TOO_LARGE);
            }
            output.write(buffer, 0, read);
        }
        return output.toByteArray();
    }

    // Avoid another blocking read (including the trailing length check) after the user stops.
    private static void checkDownloadActive(Request<?> request) throws IOException {
        if (request.isStopping()) {
            throw new IOException("Import stopped");
        }
    }

    private static HiFaceResult<ImportSummary> invalidImport(String message) {
        return HiFaceResult.failure(HiFaceErrorCode.INVALID_ARGUMENT, message);
    }

    private static HiFaceResult<ImportSummary> cancelledImport() {
        return HiFaceResult.failure(HiFaceErrorCode.CLOSED, "Import cancelled");
    }

    /**
     * Open and reuse the database on demand; do not cache an open failure, allowing the next refresh to
     * retry.
     *
     * 按需开库并复用连接；打开失败不缓存错误，下次刷新可以重试。
     */
    @MainThread
    private <T> Request<T> execute(Task<T> task, Callback<T> callback) {
        return execute(task, callback, null);
    }

    @MainThread
    private <T> Request<T> execute(Task<T> task, Callback<T> callback, ProgressCallback progress) {
        return execute(task, callback, progress, false);
    }

    private <T> Request<T> execute(Task<T> task, Callback<T> callback, ProgressCallback progress,
            boolean importOperation) {
        Request<T> request = new Request<>(task, callback, progress, main, requests, importOperation);
        if (closed) {
            request.cancel();
            return request;
        }
        requests.add(request);
        worker.execute(() -> {
            Task<T> work = request.takeTask();
            if (work != null && request.importOperation && request.stopRequested) {
                request.complete(work.run(null, request));
                return;
            }
            if (work == null || request.cancelled) {
                return;
            }
            if (closed) {
                if (request.importOperation) {
                    request.stop();
                    request.complete(work.run(null, request));
                }
                return;
            }
            HiFaceError error = null;
            if (database == null) {
                HiFaceResult<FaceSearchDatabase> opened = opener.open();
                if (opened.isSuccess()) {
                    database = opened.requireValue();
                } else {
                    error = opened.requireError();
                }
            }
            // Opening may take time; revalidate afterward to avoid executing a queued deletion after the screen
            // leaves.
            //
            // 开库也可能耗时，返回后再次校验，避免离开页面后执行排队的删除。
            if (request.cancelled) {
                return;
            }
            if (closed || request.stopRequested) {
                if (request.importOperation) {
                    request.stop();
                    request.complete(work.run(null, request));
                }
                return;
            }
            HiFaceResult<T> result = error == null
                    ? work.run(database, request) : HiFaceResult.failure(error);
            request.complete(result);
        });
        return request;
    }

    /**
     * Stop new import input, save the final batch, then close the database; invalidate other unstarted
     * tasks and UI callbacks.
     *
     * 导入停止新输入并保存尾批，再关库；其他未开始的任务及界面回调失效。
     */
    @MainThread
    @Override
    public void close() {
        if (closed) {
            return;
        }
        closed = true;
        List<Request<?>> pending;
        synchronized (requests) {
            pending = new ArrayList<>(requests);
        }
        for (Request<?> request : pending) {
            if (request.importOperation) {
                request.stop();
            } else {
                request.cancel();
            }
        }
        worker.execute(() -> {
            if (database != null) {
                try {
                    database.close();
                } finally {
                    database = null;
                }
            }
        });
        worker.shutdown();
    }
}
