#pragma once
#include "gallery.h"
namespace hiface_linux_demo {
// Owned per-face photo-search result with source bounds, capture/search statuses, preview, matches, and
// display label.
//
// 独立持有的逐脸图片搜索结果，含原图位置、采集/搜索状态、预览、匹配和展示标签。
struct ImageFaceMatch {
    float x = 0, y = 0, width = 0, height = 0;
    HiFaceStatus capture_status = HIFACE_STATUS_OK, search_status = HIFACE_STATUS_OK;
    Image preview;
    std::vector<GalleryEntry> matches;
    std::string label;
    bool matched() const { return capture_status == HIFACE_STATUS_OK && search_status == HIFACE_STATUS_OK && !matches.empty(); }
};
// Offline image-search aggregate retaining per-face results, library count, match total, and
// cancellation status.
//
// 离线图片搜索汇总，保留逐脸结果、库计数、匹配总数及取消状态。
struct ImageSearchReport {
    std::vector<ImageFaceMatch> faces;
    uint64_t library_count = 0;
    uint32_t matched = 0;
    bool cancelled = false;
};
// Android image search policy: at most ten faces, largest first; Top-1 over the
// whole library at the shared default identity threshold. No camera/liveness gates.
// Results own their pixels/strings, and never retain borrowed SDK pointers.
//
// 沿用 Android 图片搜索策略：最多十张脸，最大脸优先，全库按共享默认身份阈值取 Top-1，不执行相机或活体门禁。结果独占像素和字符串，不保留借用的 SDK 指针。
ImageSearchReport searchImage(Session& session, Database& database, const Image& image,
    const std::function<bool()>& cancelled = {});
}
