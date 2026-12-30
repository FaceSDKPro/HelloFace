package com.hiface.sdk.demo.search;

import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/** A single consumer takes photos in order. Only the next decode may overlap inference. */
final class PhotoLookahead<T> implements AutoCloseable {
    interface Decoder<T> { T decode(int index); }
    interface Releaser<T> { void release(T value); }

    private final Decoder<T> decoder;
    private final Releaser<T> releaser;
    private final int count;
    private final ExecutorService worker;
    private Future<?> pending;
    private int index;
    private T ready;
    private boolean closed;

    PhotoLookahead(int count, Decoder<T> decoder, Releaser<T> releaser) {
        this.count = count;
        this.decoder = decoder;
        this.releaser = releaser;
        worker = count > 1 ? Executors.newSingleThreadExecutor(r -> new Thread(r, "HiFaceDemo-PhotoDecode")) : null;
    }

    T next() {
        if (index >= count) throw new IllegalStateException("No more photos");
        if (worker == null) return decoder.decode(index++);
        if (pending == null) schedule(index);
        try {
            pending.get();
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            return null;
        } catch (ExecutionException error) {
            throw new IllegalStateException("Photo decode failed", error.getCause());
        }
        T current = ready;
        ready = null;
        if (++index < count) schedule(index);
        return current;
    }

    private void schedule(int position) {
        pending = worker.submit(() -> {
            T decoded = decoder.decode(position);
            synchronized (this) {
                if (!closed) ready = decoded;
                else if (decoded != null) releaser.release(decoded);
            }
        });
    }

    // The provider may finish after a stop even when its thread has been interrupted.
    @Override
    public synchronized void close() {
        closed = true;
        if (worker != null) worker.shutdownNow();
        if (ready != null) {
            releaser.release(ready);
            ready = null;
        }
    }
}
