#include "window.h"
#include "navigation.h"
#include "camera.h"
#include "search_power.h"
#include "lighting.h"
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
using namespace hiface_linux_demo;
namespace {
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int) { interrupted = 1; }
void logMessage(HiFaceLogLevel level, const char* tag, const char* message, void*) {
    if (level == HIFACE_LOG_INFO && tag && std::strcmp(tag, "HelloFace") == 0 && message)
        std::fprintf(stderr, "%s\n", message);
    else if (level >= HIFACE_LOG_WARNING)
        std::fprintf(stderr, "[%s] %s\n", tag, message);
}

// The board supervisor owns the directory and creates a new tmpfs file per
// launch. Only publish numeric progress, never frame pixels or search results.
class SearchHealth {
public:
    explicit SearchHealth(bool embedded) {
        const auto* enabled = std::getenv("HIFACE_SEARCH_WATCHDOG");
        if (!embedded || !enabled || std::string_view(enabled) != "1") return;
        fd_ = open("/run/hiface-search.health", O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        struct stat info{};
        if (fd_ < 0) return;
        if (fstat(fd_, &info) || !S_ISREG(info.st_mode) || info.st_uid != geteuid() || info.st_nlink != 1) {
            close(fd_);
            fd_ = -1;
        }
    }
    ~SearchHealth() { if (fd_ >= 0) close(fd_); }
    void report(const ViewState* state = nullptr, uint64_t presented = 0) {
        if (fd_ < 0) return;
        const char* mode = state ? "rgb" : "off";
        if (state && state->rgbir) mode = state->rgbir->waiting_to_reopen ? "closed" : "rgbir";
        const auto now = monotonicMilliseconds();
        if (mode == mode_ && (!state || now < next_)) return;
        const uint64_t analysis = state ? (state->rgbir ? state->rgbir->analysis_sequence : state->analysis_sequence) : 0;
        char record[160];
        const int n = std::snprintf(record, sizeof(record),
            "%ld %s %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRId64 "\n",
            static_cast<long>(getpid()), mode,
            epoch_ + (mode != mode_), presented, analysis, now);
        // A single write replaces the first line. Readers ignore any old suffix.
        if (n <= 0 || n >= int(sizeof(record)) || pwrite(fd_, record, n, 0) != n) return;
        if (mode != mode_) ++epoch_;
        mode_ = mode;
        next_ = now + 1000;
    }
private:
    int fd_ = -1;
    std::string_view mode_;
    uint64_t epoch_ = 0;
    int64_t next_ = 0;
};
}
int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--capabilities") {
        std::cout << lightingCapabilities() << '\n';
        return 0;
    }
    const bool help = argc == 2 && std::string(argv[1]) == "--help";
    const bool camera_test = argc == 3 && std::string(argv[1]) == "--camera-test";
    const bool preview_test = argc == 5 && std::string(argv[1]) == "--preview-test";
    if (help || (!camera_test && !preview_test && (argc < 3 || argc > 4))) {
        std::cout << "Usage: hiface_desktop MODEL_DIR DATABASE [CAMERA_DEVICE|--smoke-test]\n"
                     "       hiface_desktop --capabilities\n"
                     "       hiface_desktop --camera-test CAMERA_DEVICE\n"
                     "       hiface_desktop --preview-test CAMERA_DEVICE OUTPUT_WIDTH OUTPUT_HEIGHT\n"
                     "Home shows the features available in this display profile; Back or Esc returns to the previous page and stops its flow. F1 Search, F2 Photos / comparison, F3 Face capture, F4 SDK Settings, Ctrl+F5 Image search; F5 refreshes the library or selected search photo.\n"
                     "Camera shortcuts: D detection page, C capture, L liveness, V verify, E enroll, S search, P pause, X stop, M mirror, N next camera, Q quit.\n";
        return help ? 0 : 2;
    }
    bool restart = false;
    try {
        const char* ir_gpio = std::getenv("HIFACE_IR_LIGHT_GPIO_VALUE");
        const char* ir_camera = std::getenv("HIFACE_IR_LIGHT_CAMERA_DEVICE");
        if ((ir_gpio && *ir_gpio) || (ir_camera && *ir_camera))
            require(std::string(lightingBackend()) == "t92p", "This Demo does not include the required T92P infrared lighting backend");
        if (camera_test) {
            Camera camera; CameraFrame frame;
            camera.open(argv[2]);
            const auto deadline = monotonicMilliseconds() + 5000;
            unsigned frames = 0;
            while (frames < 3 && monotonicMilliseconds() < deadline) {
                if (camera.read(frame)) ++frames;
                else std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            require(frames == 3, "Camera test timed out waiting for three frames");
            const auto view = frame.view();
            require(view.y.data && view.u.data && view.v.data, "Camera test produced invalid YUV planes");
            std::cout << "Camera test passed: " << camera.description() << ", " << frames
                      << " NV12/I420 adapter frames\n";
            return 0;
        }
        if (preview_test) {
            const int output_width = std::stoi(argv[3]), output_height = std::stoi(argv[4]);
            Camera camera; CameraFrame frame;
            camera.open(argv[2], 1280, 720, 25, false);
            const auto deadline = monotonicMilliseconds() + 5000;
            unsigned frames = 0;
            while (frames < 3 && monotonicMilliseconds() < deadline) {
                if (camera.readPreview(frame, output_width, output_height)) ++frames;
                else std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            require(frames == 3 && frame.rgba.size() == static_cast<size_t>(output_width) * output_height * 4
                    && frame.i420.empty() && frame.x11_bgrx, "RGA preview test failed");
            std::cout << "RGA preview test passed: " << camera.description() << " -> "
                      << output_width << 'x' << output_height << " X11 BGRX, " << frames << " frames\n";
            return 0;
        }
        DesktopWindow window;
        std::signal(SIGTERM, interrupt);
        std::signal(SIGINT, interrupt);
        hiface_set_log_callback_v1(logMessage, nullptr);
        const bool smoke = argc == 4 && std::string(argv[3]) == "--smoke-test";
        const char* assets_env = std::getenv("HIFACE_DEMO_ASSETS_DIR");
        std::error_code error;
        auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
        if (error) executable = std::filesystem::absolute(argv[0]);
        const auto assets = assets_env ? std::string(assets_env) : (executable.parent_path().parent_path() / "assets").string();
        DesktopApp app(argv[1], argv[2], argc == 4 && !smoke ? argv[3] : "/dev/video0", smoke, assets);
        SearchHealth health(!smoke && embeddedDisplay());
        unsigned smoke_frames = 0;
        const unsigned smoke_pages_available=smokePageCount(embeddedDisplay());
        const bool performance_log = std::getenv("HIFACE_PERF_LOG") != nullptr;
        const auto start = monotonicMilliseconds();
        SearchPaintSchedule paint_schedule;
        int64_t next_preview = start, last_performance_log = start, paint_ms = 0;
        unsigned paints = 0;
        unsigned rgbir_preview_frames = 0;
        uint64_t last_rgbir_preview = 0;
        while (window.open() && !interrupted) {
            const auto tick = monotonicMilliseconds();
            auto state = app.snapshot();
            auto commands = window.events(*state);
            const bool user_command = !commands.empty();
            const bool watch = !user_command && window.watchingSearch(*state);
            if (!watch) health.report(state->rgbir && state->rgbir->waiting_to_reopen ? state.get() : nullptr);
            for (auto& command : commands) {
                if (command.type == "restart") { restart = true; break; }
                app.post(std::move(command));
            }
            if (restart) break;
            // Read the pending state before painting the first frame of a new page.
            if (user_command) state = app.snapshot();
            const auto paint_now = monotonicMilliseconds();
            const bool search_idle = state->search_idle || (state->rgbir && state->rgbir->idle);
            const auto paired_preview = state->rgbir && state->rgbir->rgb ? state->rgbir->preview_sequence : 0;
            // An early pointer event must leave the next camera deadline in place.
            const bool camera_tick = tick >= next_preview;
            const bool preview_due = (camera_tick || user_command) &&
                paint_schedule.take(paint_now, search_idle, user_command, paired_preview);
            window.paint(*state, preview_due);
            if (watch) health.report(state.get(), window.presentedSequence());
            if (performance_log && preview_due) {
                paint_ms += monotonicMilliseconds() - paint_now;
                ++paints;
                const auto& rgbir = state->rgbir;
                const auto rgbir_preview = rgbir && rgbir->rgb ? window.presentedSequence() : 0;
                if (rgbir_preview && rgbir_preview != last_rgbir_preview) ++rgbir_preview_frames;
                last_rgbir_preview = rgbir_preview;
                if (monotonicMilliseconds() - last_performance_log >= 5000) {
                    const double rgbir_preview_fps = 1000.0 * rgbir_preview_frames /
                        (monotonicMilliseconds() - last_performance_log);
                    // Dual-camera search publishes its own stream state and guidance.
                    const bool connected = rgbir ? bool(rgbir_preview) : state->connected;
                    const bool failed = rgbir ? !rgbir->running : state->failed;
                    const auto& status = rgbir ? rgbir->guidance : state->status;
                    std::fprintf(stderr, "[Performance] preview=%.1f rgbir_preview=%.1f recognition=%.1f analysis_ms=%.1f paint_ms=%.1f faces=%zu search_idle=%d ready=%d connected=%d failed=%d status=%s\n",
                        state->fps, rgbir_preview_fps, state->analysis_fps, state->milliseconds, double(paint_ms) / paints, state->liveBoxes().size(), search_idle,
                        state->ready, connected, failed, status.c_str());
                    last_performance_log = monotonicMilliseconds(); paint_ms = 0; paints = 0;
                    rgbir_preview_frames = 0;
                }
            }
            if (smoke) {
                require(monotonicMilliseconds() - start < 60000, "Desktop smoke test timed out during initialization");
                if (state->ready) {
                    if (++smoke_frames % 5 == 0) window.smokePage((smoke_frames/5)%smoke_pages_available);
                    if (smoke_frames == (smoke_pages_available + 1) * 5) { std::cout << "Desktop smoke test passed: home and all " << (smoke_pages_available - 1) << " feature pages rendered\n"; return 0; }
                }
            }
            if (camera_tick) {
                const int interval = state->mode == 'S' && state->connected ? 1000 / kSearchActivePreviewFps : 40;
                next_preview = advanceSearchDeadline(next_preview, tick, interval);
            }
            // Wake at the 100 ms idle paint deadline too, avoiding 25 Hz polling rounding it to 120 ms.
            //
            // 同时按待机 100 ms 绘制截止时间唤醒，避免 25 Hz 轮询将它量化成 120 ms。
            if (search_idle) next_preview = std::min(next_preview, paint_schedule.next());
            const auto now = monotonicMilliseconds();
            if (next_preview <= now) next_preview = now;
            else window.waitForInput(int(next_preview - now));
        }
        if (!restart) return 0;
    } catch (const DemoError& error) { std::cerr << error.message << '\n'; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; }
    catch (...) { std::cerr << "Unexpected desktop failure\n"; }
    if (restart) {
        // A fresh process reruns SDK validation; never delete/reset its state.
        //
        // 新进程重新执行 SDK 校验；不删除数据库或重置试用。
        std::error_code error;
        auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
        if (error) executable = argv[0];
        const auto loader = executable.parent_path() / "hiface_startup";
        execv(loader.c_str(), argv);
        std::cerr << "Restart failed. " << supportEmail << '\n';
    }
    return 1;
}
