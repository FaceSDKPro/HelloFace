#pragma once
#include "hiface/hiface_c_api.h"
#include <stdexcept>
#include <string>
namespace hiface {
class Error : public std::runtime_error {
public:
    HiFaceStatus status;
    Error(HiFaceStatus value, const std::string& operation);
    /** 跨平台授权错误码，其他错误返回 0。status 保留原始诊断值。 */
    HiFaceAccessErrorCode accessErrorCode() const noexcept {
        return hiface_access_error_code_v1(status);
    }
};
void check(HiFaceStatus status, const char* operation);
// Process-wide C ABI callback; caller owns context and callback lifetime.
//
// 进程级 C ABI 回调；调用方负责上下文与回调的生命周期。
inline void setLogCallback(HiFaceLogCallback callback, void* context = nullptr) {
    hiface_set_log_callback_v1(callback, context);
}
}
