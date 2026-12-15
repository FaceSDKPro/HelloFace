package com.hiface.sdk.demo.recognition;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import androidx.core.content.FileProvider;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.UUID;
import java.util.concurrent.TimeUnit;
import java.util.regex.Pattern;

final class FaceFlowVideoStore {
    private static final Pattern RECORDING = Pattern.compile(
            "HiFace-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\\.mp4");

    private FaceFlowVideoStore() {}

    static File newDestination(Context context) {
        File directory = new File(context.getFilesDir(), "face-videos");
        return new File(directory, "HiFace-" + UUID.randomUUID() + ".mp4");
    }

    static boolean isRecording(Context context, File file) {
        return new File(context.getFilesDir(), "face-videos").equals(file.getParentFile())
                && RECORDING.matcher(file.getName()).matches() && file.isFile();
    }

    /** Grant the selected app temporary read access to this recording only. */
    static Intent shareIntent(Context context, File video) {
        if (!isRecording(context, video)) {
            throw new IllegalArgumentException("Invalid recording");
        }
        Uri uri = FileProvider.getUriForFile(context, context.getPackageName() + ".recordings", video);
        return new Intent(Intent.ACTION_SEND).setType("video/mp4")
                .putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    }

    /** Take ownership of the SDK descriptor. Publish the final path only after the entire copy closes. */
    static boolean save(ParcelFileDescriptor video, File destination) {
        File partial = null;
        try {
            long copiedBytes = 0;
            try (InputStream input = new ParcelFileDescriptor.AutoCloseInputStream(video)) {
                long expectedBytes = video.getStatSize();
                File directory = destination.getParentFile();
                if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory()) {
                    return false;
                }
                partial = File.createTempFile(".hiface-", ".part", directory);
                try (FileOutputStream output = new FileOutputStream(partial)) {
                    byte[] buffer = new byte[16 * 1024];
                    int count;
                    while ((count = input.read(buffer)) != -1) {
                        output.write(buffer, 0, count);
                        copiedBytes += count;
                    }
                    if (copiedBytes == 0 || (expectedBytes >= 0 && copiedBytes != expectedBytes)) {
                        return false;
                    }
                    output.getFD().sync();
                }
            }
            if (!partial.renameTo(destination)) return false;
            partial = null;
            removeExpired(destination, System.currentTimeMillis());
            return true;
        } catch (IOException | RuntimeException failed) {
            return false;
        } finally {
            if (partial != null) partial.delete();
        }
    }

    /** Run on the save worker. A failed cleanup must never turn a successful save into an error. */
    static void removeExpired(File saved, long nowMillis) {
        File folder = saved.getParentFile();
        if (folder == null || !"face-videos".equals(folder.getName())) return;
        long cutoff = TimeUnit.MILLISECONDS.toSeconds(nowMillis) - TimeUnit.DAYS.toSeconds(31);
        try {
            if (!OsConstants.S_ISDIR(Os.lstat(folder.getPath()).st_mode)) return;
            String[] names = folder.list();
            if (names == null) return;
            for (String name : names) {
                if (name.equals(saved.getName()) || !RECORDING.matcher(name).matches()) continue;
                File file = new File(folder, name);
                try {
                    StructStat info = Os.lstat(file.getPath());
                    if (OsConstants.S_ISREG(info.st_mode) && info.st_mtime > 0 && info.st_mtime < cutoff) {
                        file.delete();
                    }
                } catch (ErrnoException | SecurityException ignored) {
                    // Retry inaccessible recordings after the next save.
                }
            }
        } catch (ErrnoException | SecurityException ignored) {
            // The directory may have been removed or become unavailable.
        }
    }
}
