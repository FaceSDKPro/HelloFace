#pragma once

#include "camera.h"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <linux/videodev2.h>
#include <map>
#include <sys/ioctl.h>
#include <unistd.h>

namespace hiface_linux_demo {
namespace demo_camera_devices {
namespace fs = std::filesystem;

inline std::vector<fs::path> entries(const fs::path& directory) {
    std::error_code error;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error))
        paths.push_back(it->path());
    std::sort(paths.begin(), paths.end());
    return paths;
}

inline bool query(int fd, unsigned long code, void* value) {
    int result;
    do { result = ioctl(fd, code, value); } while (result < 0 && errno == EINTR);
    return result == 0;
}

template <std::size_t N>
std::string text(const __u8 (&value)[N]) {
    return std::string(value, std::find(value, value + N, 0));
}

inline std::vector<CameraDevice> enumerate() {
    std::map<fs::path, fs::path> aliases;
    // Prefer a USB device's own identifier to its connection port.
    for (const auto* directory : {"/dev/v4l/by-id", "/dev/v4l/by-path"}) {
        for (const auto& alias : entries(directory)) {
            std::error_code error;
            const auto target = fs::canonical(alias, error);
            if (!error) aliases.try_emplace(target, alias);
        }
    }
    std::vector<CameraDevice> devices;
    for (const auto& node : entries("/dev")) {
        const auto filename = node.filename().string();
        if (filename.rfind("video", 0) != 0 || filename.size() <= 5 ||
            filename.find_first_not_of("0123456789", 5) != std::string::npos) continue;
        const int fd = ::open(node.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        // Scope guard closing the temporary device-probe descriptor on every exit.
        //
        // 在所有退出路径关闭临时设备探测描述符的作用域守卫。
        struct Close { int fd; ~Close() { ::close(fd); } } close{fd};
        v4l2_capability capability{};
        if (!query(fd, VIDIOC_QUERYCAP, &capability)) continue;
        const auto caps = capability.capabilities & V4L2_CAP_DEVICE_CAPS ? capability.device_caps : capability.capabilities;
        if (!(caps & V4L2_CAP_STREAMING) || !(caps & (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_VIDEO_CAPTURE_MPLANE)) ||
            caps & (V4L2_CAP_VIDEO_M2M | V4L2_CAP_VIDEO_M2M_MPLANE)) continue;
        v4l2_fmtdesc format{};
        format.type = caps & V4L2_CAP_VIDEO_CAPTURE_MPLANE ? V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE : V4L2_BUF_TYPE_VIDEO_CAPTURE;
        bool supported = false;
        for (; query(fd, VIDIOC_ENUM_FMT, &format); ++format.index) {
            if (format.pixelformat == V4L2_PIX_FMT_YUYV || format.pixelformat == V4L2_PIX_FMT_MJPEG ||
                format.pixelformat == V4L2_PIX_FMT_NV12 || format.pixelformat == V4L2_PIX_FMT_NV21) {
                supported = true;
                break;
            }
        }
        if (!supported) continue;

        std::string name = text(capability.card);
        if (name.empty()) name = filename;
        auto id = node.string() + ':' + name;
        const auto alias = aliases.find(node);
        if (alias != aliases.end()) {
            id = alias->second.string();
        } else {
            const auto bus = text(capability.bus_info);
            std::string index;
            std::ifstream index_file(fs::path("/sys/class/video4linux") / filename / "index");
            if (!bus.empty() && index_file >> index) id = "bus:" + bus + ':' + index;
        }
        devices.push_back({std::move(id), std::move(name), node.string()});
    }
    std::map<std::string, unsigned> id_counts, name_counts;
    for (const auto& camera : devices) {
        ++id_counts[camera.id];
        ++name_counts[camera.name];
    }
    for (auto& camera : devices) {
        if (id_counts[camera.id] > 1) camera.id = camera.path + ':' + camera.name;
        if (name_counts[camera.name] > 1) camera.name += " (" + fs::path(camera.path).filename().string() + ')';
    }
    std::sort(devices.begin(), devices.end(), [](const auto& left, const auto& right) {
        return left.name != right.name ? left.name < right.name : left.path < right.path;
    });
    return devices;
}

inline std::string resolve(const std::vector<CameraDevice>& devices, const std::string& preferred,
                           const std::string& startup) {
    const auto selected = std::find_if(devices.begin(), devices.end(), [&](const auto& item) { return item.id == preferred; });
    if (selected != devices.end()) return selected->path;
    std::error_code error;
    const auto startup_node = fs::canonical(startup, error);
    if (devices.empty() || (!error && std::any_of(devices.begin(), devices.end(),
            [&](const auto& item) { return item.path == startup_node; }))) return startup;
    return devices.front().path;
}
}
}
