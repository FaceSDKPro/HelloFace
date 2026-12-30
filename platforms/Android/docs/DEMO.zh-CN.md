[English](DEMO.md) | **简体中文**

# HiFace Android Demo 使用指南


接口与接入要求见 [SDK API](SDK.zh-CN.md)。

在首页打开 **SDK参数设置**，选择默认前置或后置摄像头、分析分辨率、坐标镜像校正和变焦倍率。设置自动保存，重新进入相机页面后生效。镜像校正只影响标记位置。前后摄像头均默认使用 1.0×，按当前镜头支持的范围显示可选倍率。设置只作用于内置相机，双目 USB 摄像头在双目页单独设置。

`CameraSettingsActivity` 负责显示选项，`CameraSettings` 保存设置，`CameraPreviewFragment` 在打开相机时应用设置。匹配门限、活体和成功间隔在人脸搜索页单独配置。

人脸搜索在成功间隔内提示“搜索成功”，不显示倒计时。旧评分过期后，人脸框恢复灰色。人脸离开画面时清除身份与评分，提示“请正对镜头”。活体失败、单人模式下多人入镜或相机异常时，优先显示相应提示。

人脸识别页的 1:1 验证与独立活体检测默认开启动作活体，预选“眨眼、点头”，可手动关闭或修改动作。

相机验证和独立活体使用系统文字转语音播报正脸与动作提示。Demo 提供英文（`en-US`）和中文（`zh-CN`）提示，能否播报取决于设备是否有匹配的语音。提示文字相同则继续当前播报，提示变化时切换到新播报。屏幕会持续显示相机引导。

## 人脸识别页的静默活体阈值

[FaceLivenessActivity](../demo/src/main/java/com/hiface/sdk/demo/liveness/FaceLivenessActivity.java) 和 [FaceVerificationActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceVerificationActivity.java) 分别通过 `.rgbLivenessThreshold(0.88f)` 设置本次请求的阈值。1:1 的静默活体开关是 `enableSilentLiveness`。

Demo 使用 SDK 默认值 0.88，可在代码中改为 0.80–0.99，含边界。独立活体始终执行静默检测，1:1 仅在开启静默活体时检查。SDK 从 7 帧中各去掉一个最高分和最低分，其余 5 帧均分达到阈值即通过活体检测。1:1 还须满足身份相似度阈值（默认 0.80）。搜索页的 1:N 设置独立生效。

1:1 验证的最终阶段默认限时 4 秒。俯仰、左右转头和歪头的角度均以 ±25° 为正脸范围，包含边界。开启静默活体时，7 帧采样都须满足角度要求。仅比对身份时，角度只影响提示。

配置动作后，从最后一个动作完成时起算。两种活体都关闭时，从锁定人脸起算。关闭动作活体、保留静默活体时，从人脸尺寸、关键点和姿态首次合格时起算。此时持续保持正脸，最早在 400 毫秒采集第 1 帧，约 1.55 秒采齐 7 帧。调整分数阈值不会延长采样时间。

## 1:1 参考录入

在人脸识别页选择有序动作与 1:1 静默活体开关后再进入相机。左右滑动已录入人员的头像列表，点击 Face ID 直接验证。独立活体始终执行静默检测，可叠加动作。验证与活体结果返回本页展示，不再弹出结果对话框。新录入的 Face ID 排在最前面，更新同一 ID 的头像会保留原位置。确认采集后保存私有头像，参考记录缺少头像时显示占位图。点击「相册添加」直接打开系统相册，点击「相机录入」进入引导采集。合照选取最大脸，请核对头像。两种方式共用确认框，核对对齐头像并确认 Face ID 后才保存。

[FaceRecognitionActivity](../demo/src/main/java/com/hiface/sdk/demo/recognition/FaceRecognitionActivity.java) 打开相册并调用 SDK 提取照片中的人脸。[CameraFlowActivity](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraFlowActivity.java) 检查相机是否就绪，并在页面停止时取消请求。两种参考录入方式都通过 [ReferenceConfirmation](../demo/src/main/java/com/hiface/sdk/demo/verification/ReferenceConfirmation.java) 保存特征，并尝试保存对齐头像。

## 示例代码

| 模块 | 示例入口 |
|---|---|
| 首页导航 | [DemoHomeActivity](../demo/src/main/java/com/hiface/sdk/demo/DemoHomeActivity.java) |
| 相机预览与参数 | [CameraPreviewFragment](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraPreviewFragment.java) · [CameraSettingsActivity](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraSettingsActivity.java) |
| 实时人脸检测 | [FaceDetectionActivity](../demo/src/main/java/com/hiface/sdk/demo/detection/FaceDetectionActivity.java) |
| 1:1 参考录入 | [FaceRecognitionActivity](../demo/src/main/java/com/hiface/sdk/demo/recognition/FaceRecognitionActivity.java) · [FaceEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceEnrollmentActivity.java) |
| 1:1 验证与独立活体 | [FaceVerificationActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceVerificationActivity.java) · [FaceLivenessActivity](../demo/src/main/java/com/hiface/sdk/demo/liveness/FaceLivenessActivity.java) |
| 图片比对 | [FaceComparisonActivity](../demo/src/main/java/com/hiface/sdk/demo/comparison/FaceComparisonActivity.java) |
| 相机搜索与录入 | [FaceSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchActivity.java) · [FaceSearchEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchEnrollmentActivity.java) |
| RGB/IR 双目搜索与录入 | [UVCCameraFaceSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/uvc/UVCCameraFaceSearchActivity.java) · [UVCCameraFaceEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/search/uvc/UVCCameraFaceEnrollmentActivity.java) |
| 图片搜索 | [FaceImageSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceImageSearchActivity.java) |
| 人脸库管理 | [FaceSearchLibraryActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchLibraryActivity.java) |
| 导入与业务字段 | [FaceSearchStore](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchStore.java) |

## 演示数据

`features_10000.json` 提供 1 万条离线特征；`images_200.json` 提供 200 张网络图片的地址。它们不进入 SDK AAR。

Demo 录入本地和网络图片时，统一校正方向，仅在最长边超过 1080 像素时等比缩小。宽或高为奇数时，裁去最右一列或最下一行，保留其余像素的细节。默认使用 `minSharpness = 2`，低于该分数的照片会被过滤。下载失败的图片未参与评分，不计入模糊过滤数。

从 `FaceSearchLibraryActivity` 的人脸库菜单进入，`importFeatureDemo` 和 `importImageDemo` 分别导入特征和网络图片。内置样例省略了 `extra`。自定义清单中，`entries` 的每条记录都可添加工号 `"extra": "staff-001"` 或昵称 `"extra": "小林"`。

同时导入工号和昵称时，将 JSON 字符串中的双引号转义，例如 `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"小林\"}"`。长度按解析清单后得到的 `extra` 字符串计算，最多 1024 个 UTF-8 字节，不得含 NUL。此例占 43 字节。

`FaceSearchStore` 的 `readFeatureEntry` 和 `readImageEntry` 分别处理特征和图片清单，保存时会带上该字段。省略 `extra` 或传 `null` 时，新记录写入空串，已有记录保留原值。传 `""` 清空。`readExtra` 区分 `null` 和空串。`saveBatch` 调用 `db.saveFeatures(batch)` 批量保存。人脸库页面仅显示 ID、分组和标签。编辑分组或标签时保留 `extra`。

图片搜索命中后，`FaceImageSearchActivity` 用 `match.getEntry().getFaceId()` 和 `match.getScore()` 生成标签。如需读取业务文本，可在同一处调用 `match.getEntry().getExtra()`。

搜索录入时只需填写 Face ID 和分组，核对预览后确认保存。更新同一 ID 时会替换特征和分组、清空原标签，保留已有 `extra`。

人脸库菜单按以下顺序提供三种导入方式。三种方式都会更新相同 Face ID 的记录。

1. **导入本地人脸图** 可单选或多选，每次最多 100 张。Demo 在设备上逐张处理，提取最大人脸并保存头像，跳过无法读取或未检测到人脸的图片。
2. **导入人脸特征编码** 离线导入 1 万条内置演示特征。
3. **导入网络人脸图** 确认后下载 200 张图片。Demo 最多并发预取 6 张图片，应用堆上限低于 256 MiB 时降为 5 张。单张下载上限为 15 MiB。录入逐张进行，最多提前解码下一张。默认跳过人脸清晰度分数低于 `2` 的照片，继续处理下一张。每累计 100 条成功结果保存一次，最后不足 100 条也会保存。

本地图片的 Face ID 使用“文件夹名_去掉最后一个扩展名的文件名”。例如，`研发部/张三.正面.jpg` 生成 `研发部_张三.正面`。Android 能读取照片所在的文件夹时会自动使用它，手动填写的文件夹名优先。没有文件夹名时只用去掉扩展名的文件名。不同目录的同名照片请分批导入并填写不同的文件夹名。

导入时返回可选择继续或停止。停止后保存已完成数据，并显示保存和失败数量；单张图片失败跳过，写库失败保留此前保存的数据。

1:1 基准使用 MMKV 保存；业务接入时替换固定演示密钥。HF1 是人脸特征编码。上线前替换测试数据，并实现业务的数据保护和删除策略。

## 流程结果图片

`FaceFlowResult` 保留 333×333 对齐人脸图，并增加本轮结束帧的完整画面 JPEG。画面等比例缩小、不放大，宽高均不超过 720，JPEG 编码质量固定为 95（高质量有损）；已旋转、未镜像。两张图片来自同一结束帧，不做多帧图片候选；相似度及七帧活体分数仍按原规则计算，最高相似度可能来自较早的帧。

无脸、多人、丢脸、动作超时和比对拒绝等业务终态也尽量返回画面。无可裁剪人脸时，对齐图为空；无有效画面或图片生成失败时，相应图片为空。技术错误仍走 `onError`，取消与关闭不补发结果。不以图片是否存在判断通过。

图片只在结束时生成一次，不写磁盘、不缓存多轮图片；SDK 清理后，已交付的结果仍独立有效。宿主用完后应释放结果及自行创建的显示图片。

读取 `getFrameJpeg()`、`getFrameWidth()`、`getFrameHeight()`；对齐图继续使用 `getAlignedFace()`。`getFrameJpeg()` 每次返回独立字节副本。
