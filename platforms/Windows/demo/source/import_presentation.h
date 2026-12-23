#pragma once
#include "data_exchange.h"
#include <algorithm>
namespace hiface_demo {
inline const char* importTitle(const ImportProgress& progress, bool active, bool error = false) {
    if (error) return uiText(u8"导入未完成，已保存的数据保留");
    if (progress.stopped) return uiText(u8"导入已停止");
    if (!active && progress.failed) return uiText(u8"导入结束，部分条目未保存");
    if (!active) return uiText(u8"导入完成");
    return progress.phase == ImportPhase::Reading ? uiText(u8"正在读取文件…")
        : progress.phase == ImportPhase::Validating ? uiText(u8"正在校验文件…") : uiText(u8"正在导入人员…");
}
inline std::string importCounts(const ImportProgress& p) {
    return uiText(u8"保存=") + std::to_string(p.saved)
        + uiText(u8" | 失败=") + std::to_string(p.failed)
        + (p.blurry ? uiText(u8" | 模糊=") + std::to_string(p.blurry) : "");
}
inline std::string importDetails(const ImportProgress& p) {
    std::string value;
    if (p.phase == ImportPhase::Reading || p.phase == ImportPhase::Validating)
        value = p.total_bytes < 1024 ? std::to_string(p.bytes) + " / " + std::to_string(p.total_bytes) + " B"
            : std::to_string(p.bytes / 1024) + " / " + std::to_string(p.total_bytes / 1024) + " KiB";
    else value = uiText(u8"已处理 ") + std::to_string(p.processed) + "/" + std::to_string(p.total);
    value += "\r\n" + importCounts(p);
    if (p.first_failed_row) value += "\r\n" + std::string(uiText(u8"首个问题：第 ")) + std::to_string(p.first_failed_row)
        + uiText(u8" 条，") + p.first_error;
    return value;
}
// Progress represents resolved/committed rows, never an uncommitted valid tail.
//
// 进度只计已处理失败及已提交条目，不把尚未落盘的尾批显示成已完成。
inline int importPosition(const ImportProgress& p) {
    return p.total ? static_cast<int>(std::min<size_t>(1000, (p.saved + p.failed) * 1000 / p.total))
        : p.phase == ImportPhase::Finished && !p.stopped ? 1000 : 0;
}
}
