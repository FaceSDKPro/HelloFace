#pragma once
#include <memory>
#include <string>

namespace hiface_linux_demo {
// Reports the backend actually linked into this executable, without touching hardware.
const char* lightingBackend() noexcept;
const char* lightingCapabilities() noexcept;
// One visible-camera illumination controller per capture worker, delegating hardware ownership to the
// selected desktop/board backend.
//
// 每个采集线程一份的可见相机补光控制器，由所选桌面/板级后端持有硬件。
class CameraLighting {
public:
    CameraLighting();
    ~CameraLighting();
    void bindCamera(const std::string& camera);
    bool setActive(bool active) noexcept;
private:
    struct Board;
    std::unique_ptr<Board> board_;
};

// Optional board infrared-light owner. Tie activation/cleanup to the IR capture lifetime rather than
// ordinary no-face preview-idle throttling.
//
// 可选板级红外灯持有者；启用/清理绑定 IR 采集生命周期，不随普通无人脸预览待机节流关闭。
class InfraredLighting {
public:
    explicit InfraredLighting(const std::string& camera);
    ~InfraredLighting();
    bool configured() const { return bool(board_); }
    bool setActive(bool active) noexcept;
private:
    struct Board;
    std::unique_ptr<Board> board_;
};

// Board search-status lamp colors, including an explicit off state.
//
// 板级搜索状态灯颜色，包含明确关闭状态。
enum class SearchLightColor { off, red, green, blue };

// Owner of the selected search-status lamp backend; color changes and destruction leave hardware cleanup
// inside that backend.
//
// 所选搜索状态灯后端的持有者，颜色切换及析构时的硬件清理留在后端。
class SearchStatusLighting {
public:
    SearchStatusLighting();
    ~SearchStatusLighting();
    void setColor(SearchLightColor color) noexcept;
private:
    struct Board;
    std::unique_ptr<Board> board_;
};
}
