package com.hiface.sdk.demo.search.uvc;

import android.graphics.SurfaceTexture;
import android.view.Surface;
import android.view.TextureView;
import java.util.ArrayList;
import java.util.List;

/**
 * Main-thread owner of preview Surfaces/textures. Retain them until native capture cleanup has drained
 * before releasing display resources.
 *
 * 主线程中的预览 Surface/纹理持有者；先保留到原生采集清理排空，再释放显示资源。
 */
final class UvcPreviewSurfaces {
    private final List<Surface> surfaces = new ArrayList<>(2);
    private final List<SurfaceTexture> detachedTextures = new ArrayList<>(2);

    Surface open(TextureView preview) {
        Surface surface = new Surface(preview.getSurfaceTexture());
        surfaces.add(surface);
        return surface;
    }

    /** Retain a destroyed TextureView texture; its listener returns false to defer system release. */
    void retain(SurfaceTexture texture) {
        detachedTextures.add(texture);
    }

    void release() {
        for (Surface surface : surfaces) {
            surface.release();
        }
        surfaces.clear();
        for (SurfaceTexture texture : detachedTextures) {
            texture.release();
        }
        detachedTextures.clear();
    }
}
