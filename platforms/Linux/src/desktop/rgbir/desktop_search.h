#pragma once
#include "rgbir/page.h"
#include "rgbir/settings.h"
#include <atomic>
#include <functional>
#include <thread>

namespace hiface_linux_demo::rgbir {
// Workflow-owned dual-camera search run. Destruction joins search/capture threads before either borrowed
// camera can be reused.
//
// 工作流持有的一轮双目搜索，析构等待搜索/采集线程退出后，借用相机才可复用。
class DesktopSearch {
public:
    using Publish = std::function<void(std::shared_ptr<const RgbIrView>)>;
    DesktopSearch(std::string database, RgbIrSettings settings, Publish publish, bool diagnostics);
    ~DesktopSearch();
private:
    void run(const std::string& database, const RgbIrSettings& settings, const Publish& publish, bool diagnostics);
    std::atomic<bool> stop_{false};
    std::thread worker_;
};
}
