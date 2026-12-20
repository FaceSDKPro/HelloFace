#pragma once
#include "sdk_helpers.h"
#include "file_io.h"
#include <functional>
#include <memory>
#include <optional>

namespace hiface_linux_demo {
// Owned gallery record with metadata, optional requested HF1 text, display similarity, and portrait
// reference. Callers choose whether database reads include feature payloads.
//
// 独立持有的库记录，含资料、按需读取的 HF1、展示相似度及头像引用；调用方决定查询是否包含特征负载。
struct GalleryEntry {
    std::string id, feature, group, tag;
    int64_t updated = 0;
    float similarity = 0;
    std::shared_ptr<const Image> photo{};
    std::optional<std::string> extra{};
};
using SearchResults = std::unique_ptr<HiFaceSearchResultsOpaque, decltype(&hiface_search_results_destroy_v1)>;
std::vector<GalleryEntry> readResults(HiFaceSearchResultsHandle results);
std::vector<GalleryEntry> listGallery(Database& db, const std::string& group, const std::string& tag,
    uint32_t offset, uint32_t limit, decltype(&hiface_search_list_v1) query = hiface_search_list_v1);
GalleryEntry getEntry(Database& db, const std::string& id);
// Save one atomic batch in input order. Matching IDs take the last record.
void saveEntries(Database& db, const std::vector<GalleryEntry>& entries, size_t offset, size_t count);
void saveEntry(Database& db, const GalleryEntry& entry);
std::vector<GalleryEntry> readFeatureFile(const std::string& path);
void exportFeatureFile(Database& db, const std::string& path, const std::string& group = {}, const std::string& tag = {});
std::string jsonQuote(const std::string& value);
}
