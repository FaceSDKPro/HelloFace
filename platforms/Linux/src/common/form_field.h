#pragma once
#include <string>

namespace hiface_linux_demo {
// Editable form value paired with its stable field key and display label.
//
// 与稳定字段键及展示标签配对的可编辑表单值。
struct FormField { std::string key, label, value; };
}
