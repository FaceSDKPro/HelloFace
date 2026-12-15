#pragma once
#include "types.h"
#include <memory>
#include <optional>
namespace hiface_demo {
// Save a successful recording under the same private media permissions as the portraits.
std::filesystem::path saveFlowVideo(const std::vector<uint8_t>& mp4) noexcept;

// Confirmed crops in the Demo data directory with a protected current-user/SYSTEM DACL. Ordinary
// processes under the same account remain outside this isolation boundary; separate reference/search
// namespaces avoid cross-store portrait reuse.
//
// Demo 数据目录中的已确认裁剪图，使用受保护的当前用户/SYSTEM DACL；同账号普通进程不在此隔离边界内，参考/搜索命名空间分离以避免跨库头像混用。
class FacePhotoStore {
public:
    // Portrait-storage namespace selecting the search library or confirmed 1:1 references.
    //
    // 选择搜索库或已确认 1:1 基准的头像存储命名空间。
    enum class Library { Search, Reference };
    static std::filesystem::path databasePath(Library library);
    static std::optional<Library> libraryForDatabase(const std::filesystem::path& database);
    // Synchronously save the optional confirmed portrait under the selected library. Failure returns
    // false and does not undo a separately committed feature; callers keep the source image alive for
    // this call.
    //
    // 在所选库同步保存可选确认头像，失败返回 false，不撤销独立提交的特征，同步调用期间由调用方保持原图存活。
    static bool save(const std::string& face_id, const Image* image, Library library = Library::Search) noexcept;
    // Return a shared owned portrait or an empty pointer when optional data is missing/unreadable. The
    // image does not borrow a file or SDK result buffer.
    //
    // 可选数据缺失/不可读时返回空指针，否则返回共享持有的独立头像，不借用文件或 SDK 结果缓冲。
    static std::shared_ptr<const Image> load(const std::string& face_id, Library library = Library::Search) noexcept;
    static void remove(const std::string& face_id, Library library = Library::Search) noexcept;
};
}
