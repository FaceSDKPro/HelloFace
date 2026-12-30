#pragma once
#include "camera.h"
#include "rgbir/settings.h"
#include "hiface/hiface_linux.h"
#include <optional>
#include "search_frame_image.h"

#if !HIFACE_LINUX_HAS_RGBIR_SEARCH_V1
#error "This Demo requires the Linux SDK with public RGB/IR paired search v1"
#endif

namespace hiface_linux_demo::rgbir {
struct Pair;

// One completed RGB/IR batch's SDK results plus an owned scene copy. Consume borrowed result data during
// sample handling; neither result is a reusable pass for later frames.
//
// 一轮已完成 RGB/IR 批次的 SDK 结果及独立场景副本；借用结果须在样本处理期间消费，不能作为后续帧可复用的放行凭据。
struct Sample {
    // Both results belong to one completed RGB/IR batch; neither is a reusable pass for later frames.
    HiFaceSearchCameraResultV1 search{};
    HiFaceSearchInfraredResultV1 infrared{};
    // The presence probe can wake the display and white light. It never supplies an IR verdict.
    bool ir_only_face = false;
    // Owned scene copy survives destruction of the SDK's temporary search batch.
    std::shared_ptr<const SearchFrameImage> frame_image;
    // Only populated for a timeout that selected an earlier RGB/IR pair.
    std::shared_ptr<const Sample> preview;
    const Sample& live() const { return preview ? *preview : *this; }
};

// One worker's SDK paired-search session borrowing the caller's database. Keep that database alive
// through the session; Core decides paired-frame search and IR gating.
//
// 单个工作线程使用的 SDK 配对搜索会话，借用调用方数据库；会话期间保持数据库存活，配对搜索及 IR 门禁由 Core 决定。
class SearchSession {
public:
    SearchSession(Database& database, const RgbIrSettings& settings);
    // Process one paired RGB/IR sample using the caller's current monotonic milliseconds, on the session
    // owner thread. Return no sample for SDK-skipped work; consume returned SDK views before advancing
    // the next batch.
    //
    // 在会话持有线程，以调用方当前单调毫秒处理一份 RGB/IR 配对；SDK 跳过时无样本，推进下一批前须消费返回 SDK 视图。
    std::optional<Sample> process(const CameraFrame& rgb, const CameraFrame& ir, const Pair& pair, int64_t now);
    bool detectInfraredPresence(CameraFrame& ir);
private:
    Database& database_;
    bool return_frame_jpeg_ = false;
    Session session;
};

struct SearchFeedback {
    CameraSearchScores scores;
    bool rejected = false;
    const char* guidance = "Searching...";
};
SearchFeedback searchFeedback(const Sample& sample);
}
