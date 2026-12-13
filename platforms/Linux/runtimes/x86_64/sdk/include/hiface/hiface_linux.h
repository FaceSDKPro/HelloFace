#ifndef HIFACE_LINUX_H
#define HIFACE_LINUX_H

#include <hiface/hiface_c_api.h>
#include <hiface/hiface_rgbir.h>

#define HIFACE_LINUX_HAS_RGBIR_SEARCH_V1 1

#ifdef __cplusplus
extern "C" {
#endif

/** 图形宿主启动时登记一次。SDK 在专用工作线程查询前台状态，再投递票据。
 * 两个回调均须快速返回。present 将票据交给界面线程，在展示时选择当前前台窗口，
 * 并调用 hiface_access_notice_current_v1 复核。在工作线程调用 hiface_access_notice_finish_v1。
 * Dialog 显示时传 HIFACE_ACCESS_NOTICE_DIALOG_VISIBLE，关闭时传 1。
 * Toast 显示后传 1，未能展示时立即传 0。
 * 传入两个 NULL 注销并等待正在执行的回调退出，再释放 context。回调内注册或注销返回 BUSY。
 * 命令行和无窗口应用无需注册。
 */
typedef int32_t (HIFACE_CALL *HiFaceNoticeForegroundV1)(void* context);
typedef void (HIFACE_CALL *HiFaceNoticePresentV1)(void* context, uint64_t ticket);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_linux_set_access_notice_presenter_v1(
        HiFaceNoticeForegroundV1 foreground, HiFaceNoticePresentV1 present, void* context);

/** 检测模型总会加载，附加模型按位组合。RGB 活体同时加载 S 和 M。 */
#define HIFACE_LINUX_LOAD_FEATURE 1u
#define HIFACE_LINUX_LOAD_LANDMARKS 2u
#define HIFACE_LINUX_LOAD_RGB_LIVENESS 4u
#define HIFACE_LINUX_LOAD_ALL_RGB 7u

/** 按需准备内置 CPU 模型，已加载模型随会话复用。普通搜索只需 FEATURE，
 * 单人 RGB 活体搜索另加 RGB_LIVENESS，双目搜索另调 IR 加载接口。
 * 与其他会话操作串行调用。报告可为空，非空时先设置 struct_size。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_linux_load_builtin_models_v1(
        HiFaceSessionHandle session, uint32_t additional_models, HiFaceModelLoadReportV1* out_report);

/** Load only protected FLIR. No detector, feature or landmarks are needed.
 * Then call hiface_session_evaluate_infrared_liveness_v1. Does not start a flow. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_linux_load_infrared_model_v1(
        HiFaceSessionHandle session, HiFaceModelLoadReportV1* out_report);

/** Prepare only permanent detector/landmark capabilities. No feature/liveness
 * key is released. Advanced operations still enforce their own license gates. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_linux_load_base_models_v1(
        HiFaceSessionHandle session, HiFaceModelLoadReportV1* out_report);

/** SDK-verified native package identity reference (<=4096 UTF-8 bytes).
 * Does not contain a machine ID, key, boot ID or biometric data. No host facts,
 * storage path, clock or backend override can be registered through this API. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_linux_license_profile_v1(
        char* output, size_t capacity, size_t* size);

#ifdef __cplusplus
}
#endif
#endif
