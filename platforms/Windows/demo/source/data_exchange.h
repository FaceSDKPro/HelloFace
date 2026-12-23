#pragma once
#include "types.h"
#include <functional>
#include <optional>
#include <unordered_map>
namespace hiface_demo {
// Worker-owned filtered gallery list, separate from edit-form selection. Track database offset
// independently from visible-row count because overlapping pages merge by Face ID instead of appending
// duplicates.
//
// 工作线程持有的筛选列表，与编辑表单选择分离；数据库偏移独立于展示行数，因为重叠分页按 Face ID 合并而不重复追加。
class GalleryListing {
public:
    std::vector<Person> people;
    // total counts the whole library; filtered counts only the current management query.
    uint64_t total = 0, filtered = 0;
    // Database offset consumed so far, independent of duplicate IDs merged into visible rows.
    uint32_t next = 0;
    bool more = false;
    // Reset filters and paging for exact ID lookup or ordinary gallery browsing. The query string selects
    // rows; it must not be replaced with the currently edited person ID.
    //
    // 重置精确 ID 查询或普通浏览所用的筛选和分页；query 决定展示行，不能拿当前编辑人员 ID 替代查询条件。
    void reset(const Gallery& database, const std::string& query, const std::string& group = {}, const std::string& tag = {});
    // Consume the next database page and merge rows by ID, optionally notifying thumbnail loading. Advance
    // the database cursor by rows consumed even when existing visible rows are updated.
    //
    // 读取下一数据库页并按 ID 合并，可回调加载头像；即使只更新已有展示行，也按实际消费条数推进数据库游标。
    void append(const Gallery& database, const std::function<void(const std::string&)>& on_row = {});
private:
    std::string query_, group_, tag_;
    // Face ID to visible-row index, used to update a repeated ID without appending a duplicate.
    std::unordered_map<std::string, size_t> positions_;
};
// Processed/total input counts, committed saves, failures, and graceful-stop state reported by dataset
// import.
//
// 数据集导入报告的处理数/总输入数、已提交数、失败数及平滑停止状态。
enum class ImportPhase { Reading, Validating, Saving, Finished };
struct ImportProgress {
    size_t processed = 0, total = 0, saved = 0, failed = 0;
    size_t bytes = 0, total_bytes = 0;
    // One-based position in the input list.
    size_t first_failed_row = 0;
    size_t blurry = 0;
    std::string first_error;
    ImportPhase phase = ImportPhase::Reading;
    bool stopped = false;
    void failRow(size_t row, const char* reason) {
        ++failed;
        if (!first_failed_row || row < first_failed_row) { first_failed_row = row; first_error = reason; }
    }
};
using ImportCallback = std::function<bool(const ImportProgress&)>;
using ImportSavedCallback = std::function<void(const std::string&)>;
struct ImageImportEntry {
    std::string id, group, tag, url;
    int64_t updated = 0;
    std::optional<std::string> extra{};
};
// Validate the complete URL manifest before any download/write. Import only after explicit UI consent;
// extraction stays outside the database transaction and cancellation never admits a later image.
std::vector<ImageImportEntry> readImageDataset(const std::filesystem::path& file);
ImportProgress importImageDataset(Gallery& database, const std::filesystem::path& file,
    const std::function<std::string(const std::string&)>& extract,
    const ImportCallback& progress = {}, const ImportSavedCallback& saved = {});
// Commit up to 256 records at a time. The last input for each ID wins.
// An error aborts the current batch. Callbacks only report committed rows.
// Stopping during import commits the accepted tail before returning.
ImportProgress importDataset(Gallery& database, const std::filesystem::path& file,
    const ImportCallback& progress = {}, const ImportSavedCallback& saved = {});
// Export the filtered gallery to a sibling temporary file, verify the row count, and replace the
// destination only after a complete write. Serialize writers during export; a changed row count fails
// without committing the temporary file.
//
// 将筛选后的库导出到同目录临时文件，核对条数并完整写完后再替换目标；导出期间应串行写库，条数变化时不提交临时文件。
size_t exportDataset(const Gallery& database, const std::filesystem::path& file, const std::string& group = {}, const std::string& tag = {});
}
