#pragma once
#include "hiface/frame.hpp"
#include "hiface/error.hpp"
#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace hiface {
struct Person {
    std::string id, group, tag, feature;
    int64_t updated = 0;
    // 缺省值在覆盖时保留已有 extra，空字符串清空。读取结果始终带值。
    std::optional<std::string> extra = std::nullopt;
};
struct SearchMatch { Person entry; float score = 0; };
// Database operations do not initialize inference or load models. Use one worker
// per owner; strings returned here own their bytes beyond the C result lifetime.
//
// IDs are nonempty; IDs/group/tag/extra are at most 1024 UTF-8 bytes and contain no NUL.
// Metadata and paths are never silently truncated at the C string boundary.
//
// 数据库操作不初始化推理或加载模型；每个持有者使用一个工作线程，返回字符串独占字节，生命周期超出 C 结果。
//
// ID 非空；ID/分组/标签/extra 最多 1024 个 UTF-8 字节且不得包含 NUL，路径和元数据不静默截断。
class Database {
public:
    explicit Database(const std::filesystem::path& path);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    HiFaceSearchDatabaseHandle nativeHandle() const { return database_; }
    uint64_t count(const std::string& group = {}, const std::string& tag = {}) const;
    // Pages use ID order by default. Recent pages contain metadata only.
    // Setting both features and recent throws std::invalid_argument.
    //
    // 默认按 ID 分页，可选带特征。按最近更新时间分页只返回元数据。
    // features 和 recent 同时为 true 时抛出 std::invalid_argument。
    std::vector<Person> list(uint32_t offset = 0, uint32_t limit = 100,
        const std::string& group = {}, const std::string& tag = {}, bool features = false, bool recent = false) const;
    Person get(const std::string& id) const;
    // 原子保存 1..1000 条。同 ID 按输入顺序更新，任一记录无效或写入失败时整批回滚。
    void save(const std::vector<Person>& people);
    uint64_t remove(const std::string& id);
    // 以下操作原子提交，返回实际删除条数。每批 1..1000 个 ID，分组名必须非空且精确匹配。
    uint64_t deleteFeatures(const std::vector<std::string>& ids);
    uint64_t deleteByGroup(const std::string& group);
    uint64_t clearAll();
    void updateMetadata(const std::string& id, const std::string& group, const std::string& tag);
    void updateExtra(const std::string& id, const std::string& extra);
    void releaseMemory();
    bool contains(const std::string& id) const;
    // Exact HF1 search, using the shared Q7 decoder and Core similarity.
    // Matches own their metadata; no model or camera session is needed.
    //
    // 使用共享 Q7 解码和 Core 相似度进行精确 HF1 搜索；匹配结果独占元数据，不需要模型或相机会话。
    std::vector<SearchMatch> search(const std::string& feature, uint32_t top_k = 1,
        float threshold = HIFACE_DEFAULT_VERIFICATION_THRESHOLD,
        const std::string& group = {}, const std::string& tag = {}) const;
private:
    HiFaceSearchDatabaseHandle database_ = nullptr;
};
std::string encodeFeature(const Feature& feature);
Feature decodeFeature(const std::string& text);
float compareFeatureText(const std::string& left, const std::string& right);
}
