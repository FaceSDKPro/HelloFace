package com.hiface.sdk.demo.recognition;

import android.content.Context;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.UUID;

final class FaceFlowVideoStore {
    private FaceFlowVideoStore() {}

    static File newDestination(Context context) {
        File directory = new File(context.getFilesDir(), "face-videos");
        return new File(directory, "HiFace-" + UUID.randomUUID() + ".mp4");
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
            return partial.renameTo(destination);
        } catch (IOException | RuntimeException failed) {
            return false;
        } finally {
            if (partial != null) partial.delete();
        }
    }
}
