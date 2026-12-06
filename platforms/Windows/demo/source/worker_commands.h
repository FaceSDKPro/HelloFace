#pragma once
#include "types.h"
#include "navigation.h"
#include <algorithm>
#include <atomic>
#include <deque>
#include <optional>

namespace hiface_demo {
// Value snapshot of page, camera, flow/search options, and edit/query metadata admitted with a command.
// Invalid drafts may navigate but must not start fallback SDK work.
//
// 随命令接纳的页面、相机、流程/搜索选项及编辑/查询资料值快照；无效草稿可导航，但不能启动回退 SDK 参数流程。
struct Settings {
    Page page = Page::Home;
    SearchOptions search;
    FlowOptions flow;
    unsigned detection_max = 10, camera_index = 0, width = 640, height = 480;
    bool detailed = true, mirror = false;
    bool parameters_valid = true; // Invalid saved drafts may navigate, but must not start a fallback flow. / 无效草稿允许进页，但不自动启动回退参数的流程。
    bool open_preview_on_entry = true;
    bool import_overwrite = true;
    int rotation = 0;
    int zoom_percent = 100;
    std::wstring camera_link;
    std::wstring preferred_camera_link; // Used for automatic selection before the first device list reaches the UI.
    // id/group/tag are edit drafts; filter_group/filter_tag/query_id select management rows.
    std::string id = "person-001", group, tag, filter_group, filter_tag, query_id, reference_id;
};
// Worker command intent, separating navigation, cancellable reads/flows, and explicitly confirmed
// persistence.
//
// 工作线程命令意图，区分导航、可取消读取/流程及明确确认的持久化。
enum class Action { Apply, EnterPage, OpenCamera, CloseCamera, StartFlow, Cancel, Pause,
    LoadA, LoadB, Compare, SetImageReference, ImportReference,
    ExportFeature, ExportPreview, ImageEnroll, RefreshGallery, NextPage,
    DeletePerson, UpdatePerson, ImportJson, ExportJson, ImportImages, ImportImageUrls, SearchPhoto, SearchPhotoAgain, ReleaseMemory, SaveEnrollment, ReplaceEnrollment,
    SaveReference, SelectReference, DeleteReference, ClearComparisonA, ClearComparisonB };
inline bool isImportAction(Action action) {
    return action == Action::ImportJson || action == Action::ImportImages || action == Action::ImportImageUrls;
}
// Owned command payload with independent view generation, completion sequence, and photo-slot request
// identity.
//
// 独立持有的命令负载，分别携带页面代次、完成序号及图片槽位请求标识。
struct Command {
    Action action = Action::Apply;
    Settings settings;
    std::vector<std::filesystem::path> files;
    // generation identifies the view, sequence identifies the worker reply, and photo_request identifies a slot load.
    uint64_t generation = 0, sequence = 0, photo_request = 0;
};
// A new view/flow invalidates old work only after its command is admitted.
// SDK actions are validated before enqueueing; navigation may preserve a disabled draft.
//
// 命令入队后才使旧流程失效；动作先校验，导航可保留不启动的无效草稿。
inline bool replacesView(Action action) {
    switch (action) {
        case Action::EnterPage: case Action::Apply: case Action::OpenCamera:
        case Action::CloseCamera: case Action::StartFlow: case Action::Cancel: case Action::Pause:
        case Action::SelectReference: case Action::SearchPhoto:
        case Action::SearchPhotoAgain: case Action::RefreshGallery: return true;
        default: return false;
    }
}
// Confirmed single writes outlive page navigation; imports remain explicitly cancellable.
inline bool commitsData(Action action) {
    switch (action) {
        case Action::DeletePerson: case Action::DeleteReference: case Action::UpdatePerson:
        case Action::SaveEnrollment: case Action::ReplaceEnrollment: case Action::SaveReference: return true;
        default: return false;
    }
}
// Queue mutation/take requires App's mutex. Photo request epochs are atomic
// because a running extraction checks them outside that mutex.
//
// 队列读写由 App 的互斥锁保护；图片请求代次供进行中的提取读取，因此使用原子量。
class WorkerCommands {
public:
    // Call under App's queue mutex. Admit storage before retiring obsolete commands, then assign sequence
    // and view/photo epochs; a failed admission must not invalidate the currently active view.
    //
    // 在 App 队列互斥锁内调用；先接纳新任务存储，再淘汰过期命令并分配序号、页面/图片代次，入队失败不能使当前页面失效。
    uint64_t push(Command command, std::atomic<uint64_t>& generation) {
        const auto view = generation.load();
        const int slot = photoSlot(command);
        const bool replace = replacesView(command.action);
        const auto obsolete = [&](const Command& old) {
            return !commitsData(old.action) && (replace || old.generation != view || (slot >= 0 && photoSlot(old) == slot));
        };
        if (!replace && std::count_if(pending_.begin(), pending_.end(), [&](const Command& old) { return !obsolete(old); }) >= 4)
            throw std::runtime_error("Task queue is full; wait for the current task");
        command.generation = view;
        command.sequence = next_sequence_ + 1;
        // Allocate before dropping old work, so allocation failure cannot cancel it.
        //
        // 先取得新任务存储，再淘汰旧任务，分配失败不会丢失已入队工作。
        pending_.push_back(std::move(command));
        pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Command& old) {
            return old.sequence != next_sequence_ + 1 && obsolete(old);
        }), pending_.end());
        auto& admitted = pending_.back();
        if (replace) admitted.generation = ++generation;
        if (slot >= 0) admitted.photo_request = ++photo_requests_[slot];
        return ++next_sequence_;
    }
    bool empty() const { return pending_.empty(); }
    size_t size() const { return pending_.size(); }
    std::optional<Command> take() {
        if (empty()) return std::nullopt;
        auto command = std::move(pending_.front()); pending_.pop_front(); return command;
    }
    // Check before publishing or continuing cancellable work. Confirmed writes remain valid across
    // navigation; reads/photo operations must still match both the view lifetime and their independent
    // slot request.
    //
    // 发布或继续可取消任务前检查；已确认写入跨导航仍有效，读取/图片操作须同时匹配页面生命周期及各自槽位请求。
    bool current(const Command& command, uint64_t generation) const {
        const int slot = photoSlot(command);
        return commitsData(command.action) || (command.generation == generation
            && (slot < 0 || command.photo_request == photo_requests_[slot]));
    }
private:
    static int photoSlot(const Command& command) {
        if (command.settings.page != Page::Comparison) return -1;
        return command.action == Action::LoadA || command.action == Action::ClearComparisonA ? 0
            : command.action == Action::LoadB || command.action == Action::ClearComparisonB ? 1 : -1;
    }
    std::deque<Command> pending_;
    // Advance only after push succeeds so UI completion tracking never acknowledges rejected work.
    uint64_t next_sequence_ = 0;
    // Per-slot epochs are also read by extraction running outside App's queue mutex.
    std::atomic<uint64_t> photo_requests_[2]{{0}, {0}};
};
}
