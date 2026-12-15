#pragma once
#include "file_io.h"
#include <charconv>
#include <ctime>
#include <dirent.h>
#include <random>

namespace hiface_linux_demo {
// Only accept the two canonical decimal values emitted by saveFlowVideo.
inline bool isFlowVideoName(std::string_view name) noexcept {
    constexpr std::string_view prefix = "HiFace-", suffix = ".mp4";
    if (name.size() < prefix.size() + suffix.size() || name.substr(0, prefix.size()) != prefix ||
        name.substr(name.size() - suffix.size()) != suffix) return false;
    name.remove_prefix(prefix.size());
    name.remove_suffix(suffix.size());
    const auto separator = name.find('-');
    const auto number = [](std::string_view digits) {
        if (digits.empty() || (digits.size() > 1 && digits.front() == '0')) return false;
        std::random_device::result_type value;
        const auto end = digits.data() + digits.size();
        const auto parsed = std::from_chars(digits.data(), end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    };
    return separator != std::string_view::npos && number(name.substr(0, separator)) && number(name.substr(separator + 1));
}

// Pin the private directory while inspecting and unlinking only its direct, regular MP4 entries.
inline void removeExpiredFlowVideos(const std::filesystem::path& folder, std::string_view saved, time_t now) noexcept {
    constexpr time_t lifetime = 31 * 24 * 60 * 60;
    if (now <= lifetime) return;
    const int fd = ::open(folder.c_str(), O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return;
    DIR* files = ::fdopendir(fd);
    if (!files) { ::close(fd); return; }
    while (const auto* entry = ::readdir(files)) {
        const char* name = entry->d_name;
        if (saved == name || !isFlowVideoName(name)) continue;
        struct stat info{};
        if (::fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(info.st_mode) &&
            info.st_uid == ::geteuid() && info.st_mtime > 0 && info.st_mtime < now - lifetime)
            ::unlinkat(fd, name, 0);
    }
    ::closedir(files);
}

// Write the SDK's MP4 directly from the owned result. A storage failure leaves the verdict unchanged.
inline std::string saveFlowVideo(const std::filesystem::path& root, const uint8_t* data, size_t size) noexcept {
    if (root.empty() || !data || !size) return {};
    try {
        const auto directory = std::filesystem::absolute(root / "face-videos");
        if (::mkdir(directory.c_str(), 0700) < 0 && errno != EEXIST) return {};
        struct stat info{};
        if (::lstat(directory.c_str(), &info) || !S_ISDIR(info.st_mode) ||
            info.st_uid != ::geteuid() || (info.st_mode & 077)) return {};
        std::random_device random;
        const auto name = "HiFace-" + std::to_string(random()) + "-" + std::to_string(random()) + ".mp4";
        const auto path = (directory / name).string();
        atomicWrite(path, std::string_view(reinterpret_cast<const char*>(data), size), false);
        removeExpiredFlowVideos(directory, name, std::time(nullptr));
        return path;
    } catch (...) { return {}; }
}
}
