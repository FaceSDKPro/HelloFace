#pragma once
#include "types.h"
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace hiface_demo {
// Current Media Foundation device display name and symbolic link used for selection/opening.
//
// 当前 Media Foundation 设备的展示名及用于选择/打开的符号链接。
struct CameraDevice { std::wstring name, symbolic_link; };
struct CameraList {
    std::vector<CameraDevice> devices;
    std::string error;
};
// Media Foundation camera owner used by the Demo worker with COM initialized. Keep the latest pending
// capture and copy frames into caller-owned storage; SDK inference and outcome decisions are outside this
// adapter. Clear imaging is required; face search recommends wide dynamic range above 105 dB.
//
// Demo 工作线程在 COM 已初始化后使用的 Media Foundation 相机持有者；保留最新待处理采样并将帧复制到调用方存储，SDK 推理与终态判断在适配层之外。相机须清晰成像，人脸搜索建议宽动态大于 105 dB。
class Camera {
public:
    // Enumerate current device names and symbolic links for selection. Re-enumerate after hotplug; a saved
    // link can identify the preferred device, but availability must still be checked when opening.
    //
    // 枚举当前设备名称及符号链接供选择；热插拔后重新枚举，已保存链接可定位偏好设备，但打开时仍须检查是否可用。
    static std::vector<CameraDevice> devices();
    explicit Camera(unsigned device_index = 0, const std::wstring& symbolic_link = {}, unsigned width = 640,
        unsigned height = 480, unsigned preferred_fps = 30);
    ~Camera();
    Camera(const Camera&) = delete;
    Camera& operator=(const Camera&) = delete;
    // At most one pending frame; false means a bounded wait elapsed. Device
    // errors throw, allowing the worker to close the source and release SDK.
    //
    // The optional timestamp is sample arrival, before buffer copying or inference.
    //
    // 最多保留一帧待处理数据；false 表示有界等待超时。设备错误抛出异常，由工作线程关闭相机源并释放 SDK。
    //
    // 可选时间戳记录样本到达时刻，不包含缓冲复制与推理耗时。
    bool next(CameraFrame& frame, std::chrono::milliseconds timeout,
        std::chrono::steady_clock::time_point* captured_at = nullptr, int zoom_percent = 100);
    uint64_t capturedFrames() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
