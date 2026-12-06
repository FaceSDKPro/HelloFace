#pragma once
#include "types.h"
#include <functional>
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
    size_t processed = 0, total = 0, saved = 0, failed = 0, skipped = 0;
    size_t bytes = 0, total_bytes = 0;
    // First failed entry is 1-based within entries[], not a physical JSON line.
    size_t first_failed_row = 0;
    std::string first_error;
    ImportPhase phase = ImportPhase::Reading;
    bool stopped = false;
};
// The CLI retains its overwrite default; the GUI passes the user's explicit choice.
struct ImportOptions { bool overwrite = true; };
using ImportCallback = std::function<bool(const ImportProgress&)>;
using ImportSavedCallback = std::function<void(const std::string&)>;
struct ImageImportEntry {
    std::string id, group, tag, url;
    int64_t updated = 0;
};
// Validate the complete URL manifest before any download/write. Import only after explicit UI consent;
// extraction stays outside the database transaction and cancellation never admits a later image.
std::vector<ImageImportEntry> readImageDataset(const std::filesystem::path& file);
ImportProgress importImageDataset(Gallery& database, const std::filesystem::path& file,
    const std::function<std::string(const std::string&)>& extract,
    const ImportCallback& progress = {}, const ImportSavedCallback& saved = {}, ImportOptions options = {});
// Validate the complete HF1 envelope before writing. Core atomically validates/saves batches of 256;
// rejected invalid/duplicate rows are isolated without dropping the other rows. The caller explicitly
// chooses overwrite or keep-existing. Returning false cancels preparation without writes, or flushes
// only the accepted tail during saving. Saved counts and callbacks refer to committed entries.
//
// 写库前校验完整 HF1 外层格式，Core 每批原子校验/保存 256 条，仅隔离坏行/重复项，不丢弃其他有效行。
// 调用方明确选择覆盖或保留已有记录。progress 返回 false 时准备阶段不写库，保存阶段只提交已接受的尾批；成功数与回调均对应已提交记录。
ImportProgress importDataset(Gallery& database, const std::filesystem::path& file,
    const ImportCallback& progress = {}, const ImportSavedCallback& saved = {}, ImportOptions options = {});
// Export the filtered gallery to a sibling temporary file, verify the row count, and replace the
// destination only after a complete write. Serialize writers during export; a changed row count fails
// without committing the temporary file.
//
// 将筛选后的库导出到同目录临时文件，核对条数并完整写完后再替换目标；导出期间应串行写库，条数变化时不提交临时文件。
size_t exportDataset(const Gallery& database, const std::filesystem::path& file, const std::string& group = {}, const std::string& tag = {});
}
