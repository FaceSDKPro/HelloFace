package com.hiface.sdk.demo.storage;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Handler;
import android.os.Looper;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import androidx.annotation.Nullable;
import com.hiface.sdk.capture.FaceCaptureResult;
import com.hiface.sdk.search.FaceSearchFeatureEntry;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.regex.Pattern;

/**
 * Demo-owned confirmed portraits stored in internal no-backup storage, separate for references and the
 * search library. Expose no shared URI or image-history cache.
 *
 * Demo 持有的已确认头像，存于内部不备份目录，参考库与搜索库分离；不提供共享 URI 或图像历史缓存。
 */
public final class FacePhotoStore {
    /**
     * Receives a loaded portrait Bitmap or null when unavailable; a delivered Bitmap belongs to the
     * recipient.
     *
     * 接收加载后的头像 Bitmap，不可用时为 null；交付的 Bitmap 由接收方持有。
     */
    public interface Callback {
        void onLoaded(@Nullable Bitmap bitmap);
    }

    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final Pattern NUMERIC_ID = Pattern.compile("[0-9]+");
    private static final Object LOCK = new Object();
    private static final ExecutorService IO = Executors.newSingleThreadExecutor(
            r -> new Thread(r, "HiFaceDemo-Photos"));
    public static final FacePhotoStore SEARCH = new FacePhotoStore("search");
    public static final FacePhotoStore REFERENCE = new FacePhotoStore("reference");
    private final String library;

    private FacePhotoStore(String library) {
        this.library = library;
    }

    // Numeric IDs keep their readable filenames. Other UTF-8 IDs use reversible hex encoding,
    // avoiding path traversal, reserved Windows names and case-insensitive filename collisions.
    static String key(String id) {
        if (id == null || id.isEmpty() || id.indexOf('\0') >= 0) {
            throw new IllegalArgumentException("Invalid Face ID");
        }
        if (NUMERIC_ID.matcher(id).matches()) {
            return id;
        }
        StringBuilder out = new StringBuilder("~");
        for (byte b : id.getBytes(StandardCharsets.UTF_8)) {
            out.append(Character.forDigit((b & 255) >>> 4, 16)).append(Character.forDigit(b & 15, 16));
        }
        return out.toString();
    }

    private File directory(Context context) {
        return new File(context.getNoBackupFilesDir(), "face-photos-v1/" + library);
    }

    private static File file(File directory, String id) {
        String encoded = key(id);
        while (encoded.length() > 120) {
            directory = new File(directory, encoded.substring(0, 120));
            encoded = encoded.substring(120);
        }
        return new File(directory, encoded + ".jpg");
    }

    /** Call on a worker after the feature transaction succeeds; owns/recycles its own preview copy. */
    public boolean save(Context context, String id, FaceCaptureResult capture) {
        Bitmap bitmap = capture.getAlignedFace();
        try {
            return save(context, id, bitmap);
        } finally {
            bitmap.recycle();
        }
    }

    /**
     * Synchronously persist a borrowed Bitmap through a temporary JPEG file without recycling the caller
     * image. On failure remove the previous portrait so a newly committed feature cannot display an old
     * face; feature persistence is a separate operation.
     *
     * 同步经临时 JPEG 保存借用 Bitmap，不回收调用方图像；失败时删除旧头像，防止新特征显示旧人脸，特征持久化是独立操作。
     */
    public boolean save(Context context, String id, Bitmap bitmap) {
        synchronized (LOCK) {
            File temporary = null;
            try {
                File target = file(directory(context), id);
                File parent = target.getParentFile();
                if (parent == null || (!parent.isDirectory() && !parent.mkdirs())) {
                    throw new IOException("Cannot create private photo directory");
                }
                temporary = File.createTempFile("photo-", ".tmp", parent);
                try (FileOutputStream stream = new FileOutputStream(temporary)) {
                    if (!bitmap.compress(Bitmap.CompressFormat.JPEG, 95, stream)) {
                        throw new IOException("JPEG encoding failed");
                    }
                    stream.getFD().sync();
                }
                if (!temporary.renameTo(target)) {
                    throw new IOException("Cannot replace private photo");
                }
                return true;
            } catch (IOException | RuntimeException error) {
                // A newly committed feature must never keep the previous person's photo.
                remove(context, id);
                return false;
            } finally {
                if (temporary != null) {
                    temporary.delete();
                }
            }
        }
    }

    /**
     * Decode a bounded thumbnail or return null for a missing/corrupt optional portrait. The caller owns
     * a returned Bitmap; no process-wide image cache extends its lifetime.
     *
     * 解码受限缩略图，缺失/损坏的可选头像返回 null；返回 Bitmap 由调用方持有，不通过进程级图像缓存延长寿命。
     */
    @Nullable
    public Bitmap load(Context context, String id) {
        synchronized (LOCK) {
            try {
                File target = file(directory(context), id);
                if (!target.isFile() || target.length() > 1024 * 1024) {
                    return null;
                }
                BitmapFactory.Options options = new BitmapFactory.Options();
                options.inJustDecodeBounds = true;
                BitmapFactory.decodeFile(target.getPath(), options);
                if (options.outWidth < 1 || options.outHeight < 1 || options.outWidth > 720 || options.outHeight > 720) {
                    return null;
                }
                options.inJustDecodeBounds = false;
                options.inSampleSize = 2;
                return BitmapFactory.decodeFile(target.getPath(), options);
            } catch (RuntimeException error) {
                return null;
            }
        }
    }

    /**
     * Cancellable portrait-load delivery. Clear the completion on cancel and recycle any Bitmap that
     * finishes after its recipient has gone away.
     *
     * 可取消的头像加载交付；取消时清除完成回调，接收方已退出后才加载完成的 Bitmap 会被回收。
     */
    public static final class Request {
        private Callback completion;

        private Request(Callback completion) {
            this.completion = completion;
        }

        /**
         * Cancel delivery and release the callback recipient. An already running disk read may finish;
         * its Bitmap is discarded rather than delivered afterward.
         *
         * 取消交付并释放回调接收方，已开始的磁盘读取可自然完成，之后图像会被丢弃而非继续交付。
         */
        public synchronized void cancel() {
            completion = null;
        }

        private synchronized boolean active() {
            return completion != null;
        }

        private synchronized void deliver(Bitmap bitmap) {
            Callback callback = completion;
            completion = null;
            if (callback != null) {
                callback.onLoaded(bitmap);
            } else if (bitmap != null) {
                bitmap.recycle();
            }
        }
    }

    /**
     * Load on the photo IO queue using application Context, then transfer Bitmap ownership through a
     * main-thread callback. Cancel the returned Request when rebinding/leaving; an undeliverable image
     * is recycled.
     *
     * 以 Application Context 在头像 IO 队列加载，再经主线程回调转交 Bitmap；重绑/离页时取消返回的 Request，无法交付的图像会回收。
     */
    public Request loadAsync(Context context, String id, Callback completion) {
        Context app = context.getApplicationContext();
        Request request = new Request(completion);
        IO.execute(() -> {
            if (!request.active()) {
                return;
            }
            Bitmap image = load(app, id);
            if (!MAIN.post(() -> request.deliver(image)) && image != null) {
                image.recycle();
            }
        });
        return request;
    }

    public static void execute(Runnable work) {
        IO.execute(work);
    }

    // After a successful batch, only remove portraits for the IDs just overwritten.
    //
    // 特征批次提交后只清理本批覆盖的头像。空库一次判断，缺图时避免逐条抛出 ENOENT。
    public void removeImported(Context context, List<FaceSearchFeatureEntry> batch) {
        synchronized (LOCK) {
            File root;
            try {
                root = directory(context);
                if (!root.isDirectory()) {
                    return;
                }
            } catch (RuntimeException unavailable) {
                return;
            }
            for (FaceSearchFeatureEntry entry : batch) {
                try {
                    File target = file(root, entry.getFaceId());
                    if (target.delete()) {
                        pruneEmptyParents(root, target);
                    }
                } catch (IllegalArgumentException | SecurityException ignored) {
                    // A failed optional photo cleanup must not invalidate the committed batch.
                }
            }
        }
    }

    private static void pruneEmptyParents(File root, File target) {
        for (File parent = target.getParentFile(); parent != null && !parent.equals(root);
                parent = parent.getParentFile()) {
            if (!parent.delete()) {
                break;
            }
        }
    }

    public boolean remove(Context context, String id) {
        synchronized (LOCK) {
            try {
                File root = directory(context);
                File target = file(root, id);
                try {
                    Os.remove(target.getPath());
                } catch (ErrnoException e) {
                    if (e.errno != OsConstants.ENOENT) return false;
                }
                pruneEmptyParents(root, target);
                return true;
            } catch (RuntimeException ignored) {
                return false;
            }
        }
    }
}
