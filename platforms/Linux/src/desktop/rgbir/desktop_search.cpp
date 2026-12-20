#include "desktop_search.h"
#include "camera_recovery.h"
#include "live_search.h"
#include "frame_pool.h"
#include "lighting.h"
#include "search_power.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <sys/stat.h>

namespace hiface_linux_demo::rgbir {
namespace {
// Only the managed T92P supervisor can create this directory in /run.
bool cameraServicePaused() {
    static const bool managed = [] {
        const char* enabled = std::getenv("HIFACE_SEARCH_WATCHDOG");
        return enabled && std::string_view(enabled) == "1";
    }();
    struct stat info{};
    return managed && lstat("/run/hiface-camera.rgbir-hold", &info) == 0 &&
        S_ISDIR(info.st_mode) && info.st_uid == 0;
}
}

DesktopSearch::DesktopSearch(std::string database, RgbIrSettings settings, Publish publish, bool diagnostics)
    : worker_(&DesktopSearch::run, this, std::move(database), std::move(settings), std::move(publish), diagnostics) {}

DesktopSearch::~DesktopSearch() {
    stop_.store(true, std::memory_order_relaxed);
    worker_.join();
}

void DesktopSearch::run(const std::string& database, const RgbIrSettings& settings,
                        const Publish& publish, bool diagnostics) {
    // Preview and inference have different writers. Publish both through one
    // snapshot so neither overwrites the other's latest state.
    std::mutex mutex;
    RgbIrView state;
    PairedOverlay overlay;
    CameraFramePool rgb_pool;
    auto update = [&](auto change) {
        std::lock_guard<std::mutex> lock(mutex);
        if (stop_.load(std::memory_order_relaxed)) return;
        change();
        publish(std::make_shared<const RgbIrView>(state));
    };
    const auto fail = [&](const std::string& message) {
        std::fprintf(stderr, "[RGB/IR] search stopped: %s\n", message.c_str());
        update([&] {
            state = {};
            state.running = false;
            state.guidance = message;
        });
    };

    try {
        update([] {}); // Arm the board monitor before touching GPIO or opening a camera.
        SearchBacklight backlight;
        CameraLighting white_light;
        white_light.bindCamera(settings.rgb_device);
        InfraredLighting infrared_light(settings.ir_device);
        CameraRecovery recovery;
        SearchCallbacks callbacks;
        callbacks.camera_service_paused = cameraServicePaused;
        callbacks.interruption_grace_ms = pair_gap_ms;
        if (diagnostics)
            callbacks.opened = [](const std::string& rgb, const std::string& ir) {
                std::fprintf(stderr, "[RGB/IR] streams open: RGB=%s; IR=%s\n", rgb.c_str(), ir.c_str());
            };
        if (infrared_light.configured())
            callbacks.lighting = [&](bool infrared_on, bool white_on) {
                white_light.setActive(white_on);
                require(infrared_light.setActive(infrared_on), "Infrared light GPIO write failed; search stopped");
            };
        PreviewGap preview_gap;
        callbacks.preview = [&](const RawCameraFrame& rgb, const RawCameraFrame&) {
            auto color = rgb_pool.acquire();
            if (color) try {
                Camera::decodePreview(rgb, *color);
            } catch (const DemoError&) {
                color.reset();
            }
            if (!color) {
                const auto gap = preview_gap.miss(nowMs());
                if (gap >= pair_timeout_ms) throw CameraStreamError{"No usable RGB preview for 5 seconds"};
                if (gap >= pair_gap_ms && preview_gap.hideOnce())
                    update([&] { state.rgb.reset(); overlay.clear(state); state.guidance = "Waiting for RGB/IR frames"; });
                return;
            }
            preview_gap.reset();
            update([&] {
                state.rgb = std::move(color);
                overlay.advance(state, nowMs());
                ++state.preview_sequence;
            });
        };
        callbacks.sample = [&](const Sample& sample, bool idle) {
            recovery.retry(nowMs(), true);
            backlight.update(true, idle);
            auto feedback = searchFeedback(sample);
            update([&] {
                ++state.analysis_sequence;
                state.idle = idle;
                overlay.update(state, sample, feedback, nowMs());
                state.frame_image = sample.frame_image;
            });
        };
        const auto clear_preview = [&](const std::string& guidance, bool waiting_to_reopen) {
            backlight.restore();
            update([&] {
                state.idle = false;
                state.waiting_to_reopen = waiting_to_reopen;
                state.guidance = guidance;
                overlay.clear(state);
                state.frame_image.reset();
                state.rgb.reset();
            });
        };
        callbacks.interrupted = [&] { clear_preview("Waiting for RGB/IR frames", false); };
        while (!stop_.load(std::memory_order_relaxed)) {
            if (cameraServicePaused()) {
                // No camera or SDK session is held here. Acknowledge only after
                // runSearch has joined the capture thread and closed both devices.
                clear_preview("Restarting camera service...", true);
                const auto deadline = nowMs() + 75000;
                while (cameraServicePaused()) {
                    if (stop_.load(std::memory_order_relaxed)) return;
                    if (nowMs() >= deadline) throw DemoError{"Camera service did not restart. Reopen dual search."};
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                if (stop_.load(std::memory_order_relaxed)) break;
                update([&] { state.waiting_to_reopen = false; });
            }
            try {
                preview_gap.reset();
                runSearch(database, settings, CameraRotation::settings, stop_, diagnostics, callbacks);
                break;
            } catch (const CameraStreamError& error) {
                if (stop_.load(std::memory_order_relaxed)) break;
                // Both streams and the old SDK search session have closed before retrying.
                std::fprintf(stderr, "[RGB/IR] camera recovery: %s\n", error.message.c_str());
                if (cameraServicePaused()) continue;
                clear_preview("Reconnecting both cameras...", true);
                while (!stop_.load(std::memory_order_relaxed) && !recovery.retry(nowMs(), false))
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (stop_.load(std::memory_order_relaxed)) break;
                update([&] { state.waiting_to_reopen = false; });
                std::fprintf(stderr, "[RGB/IR] reopening cameras, attempt=%u\n", recovery.attempt());
            }
        }
    } catch (const DemoError& error) {
        fail(error.message);
    } catch (const std::exception& error) {
        fail(error.what());
    }
}
}
