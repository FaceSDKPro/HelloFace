#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace hiface_demo {
// Explicit Demo-only GET, never called by offline SDK processing. No cookies/default credentials,
// HTTPS downgrade, cached image files, or unbounded response buffers.
std::vector<uint8_t> downloadImage(const std::string& url, const std::function<bool()>& current);
}
