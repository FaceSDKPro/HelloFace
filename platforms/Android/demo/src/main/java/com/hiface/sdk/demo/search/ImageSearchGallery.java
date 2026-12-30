package com.hiface.sdk.demo.search;

import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.search.FaceSearchDatabase;

/** One image-search screen, accessed only by its serial database worker. */
final class ImageSearchGallery implements AutoCloseable {
    interface Opener {
        HiFaceResult<FaceSearchDatabase> open();
    }

    private final Opener opener;
    private HiFaceResult<FaceSearchDatabase> ready;

    ImageSearchGallery(Opener opener) {
        this.opener = opener;
    }

    // Start only after a photo was selected. On failure, allow a normal open at lookup time.
    void prepare() {
        if (ready != null) return;
        HiFaceResult<FaceSearchDatabase> result = get();
        if (result.isSuccess() && result.requireValue().warmUp().isFailure()) close();
    }

    HiFaceResult<FaceSearchDatabase> get() {
        if (ready != null) return ready;
        HiFaceResult<FaceSearchDatabase> result = opener.open();
        if (result.isSuccess()) ready = result;
        return result;
    }

    @Override
    public void close() {
        if (ready == null) return;
        ready.requireValue().close();
        ready = null;
    }
}
