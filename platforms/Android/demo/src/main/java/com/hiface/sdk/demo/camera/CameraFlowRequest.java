package com.hiface.sdk.demo.camera;

import com.hiface.sdk.common.FaceRequest;
import java.util.Objects;

/**
 * Main-thread owner of a single camera request. STARTING reserves the slot before the SDK returns, because
 * completion/cancellation/retry may happen synchronously inside the start call.
 *
 * 主线程中单次相机请求的持有者；SDK 返回前先用 STARTING 预占槽位，因为启动调用内可能同步发生完成、取消或重试。
 */
public final class CameraFlowRequest {
    /**
     * Return one SDK request handle to the main-thread owner; completion may occur synchronously during
     * start(). This custom callback retains API 23 support without java.util.function.Supplier from API
     * 24.
     *
     * 向主线程持有者返回一份 SDK 请求句柄，start() 内可能同步完成；自定义回调不依赖 API 24 的 java.util.function.Supplier，保留 API 23 支持。
     */
    @FunctionalInterface
    public interface Starter {
        FaceRequest start();
    }

    // Reserve ownership so the SDK can complete synchronously before returning a handle.
    private static final FaceRequest STARTING = () -> {
    };
    private FaceRequest request;

    boolean isActive() {
        return request != null;
    }

    /**
     * Reserve ownership, invoke the starter, and retain its handle only if this start still owns the slot.
     * Return true when frames may be enabled; cancel a late handle if synchronous completion/cancellation
     * already replaced that ownership.
     *
     * 预占槽位后调用启动器，仅本次启动仍持有槽位时接纳句柄；返回 true 才可开启送帧，同步完成/取消已改变持有关系时取消晚到句柄。
     */
    boolean start(Starter starter) {
        if (isActive()) {
            return false;
        }
        request = STARTING;
        try {
            FaceRequest next = Objects.requireNonNull(starter.start(), "request");
            // A synchronous completion may already have started a retry with its own handle.
            if (request == STARTING) {
                request = next;
                return true;
            }
            next.cancel();
            return false;
        } catch (RuntimeException | Error error) {
            if (request == STARTING) {
                request = null;
            }
            throw error;
        }
    }

    /**
     * Consume active ownership without cancelling a normally completed SDK result. Return false after any
     * prior completion/cancellation so the caller can discard duplicate terminal callbacks.
     *
     * 消费活动所有权，不取消已正常结束的 SDK 结果；先前已完成/取消时返回 false，供调用方丢弃重复终态回调。
     */
    boolean finish() {
        if (!isActive()) {
            return false;
        }
        request = null;
        return true;
    }

    /**
     * Clear ownership before invoking SDK cancellation. If cancellation synchronously invokes user code or
     * starts another request, that new ownership cannot be overwritten by cleanup of the old handle.
     *
     * 先清除持有关系，再调用 SDK 取消；取消若同步回调用户代码或启动另一请求，旧句柄清理不会覆盖新的持有关系。
     */
    void cancel() {
        FaceRequest previous = request;
        request = null;
        if (previous != null) {
            previous.cancel();
        }
    }
}
