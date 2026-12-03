/**
 * UVC Demo capture/presentation for RGB/IR search and RGB-only enrollment. Settings helpers own
 * forms/device choices; display helpers own guidance and bounded numeric diagnostics.
 *
 * Activities/forms run on main; frame callbacks borrow pixels synchronously. Each capture has a
 * generation rejecting old callbacks before cleanup drains native work. UvcCameraCloseBarrier
 * coordinates replacement/recreation, and UvcPreviewSurfaces releases display resources only after
 * draining. Images/features never enter saved state or logs.
 *
 * RGB/IR 搜索及仅 RGB 录入的 UVC Demo 采集/展示模块；设置助手持有表单/设备选择，展示助手管理引导及有界数值诊断。
 *
 * Activity/表单在主线程执行，帧回调同步借用像素；每轮采集以代次先拒绝旧回调，再排空原生任务。UvcCameraCloseBarrier 协调替换/重建，UvcPreviewSurfaces 排空后才释放显示资源，图像/特征不进入保存状态或日志。
 */
package com.hiface.sdk.demo.search.uvc;
