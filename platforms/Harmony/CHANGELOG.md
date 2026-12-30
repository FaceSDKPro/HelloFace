# Changelog

## [0.8.80]

- 搜索期间人脸库发生变化时，后续查库读到更新后会丢弃更新前的候选帧，避免超时返回旧分数或旧画面。

## [0.8.75]

- 连续人脸搜索匹配成功后，默认等待 100 毫秒再开始下一轮。可设范围仍为 100–6000 毫秒，已设置的有效间隔保持不变。
- 图片录入、相机引导录入和单人搜索可按需返回检测置信度、左右眼睁眼分数、头部姿态、清晰度和亮度。五项默认关闭，多人搜索不支持质量配置。
- 搜索超时且无人匹配时，返回本轮有效相似度最高的整帧。同分取较新帧，无有效分数时返回超时当帧。人脸框、分数和可选图片来自同一帧。

## [0.8.71]

- 相机引导录入新增 `maxPoseAngle`，三轴默认各 ±18°，超出 15°～30° 时取最近边界。独立静默活体最终采样放宽至 ±20°。人脸搜索的匹配条件保持不变。
- 1:1 验证的最终阶段默认限时 4 秒。俯仰、左右转头和歪头的角度均以 ±25° 为正脸范围，包含边界。开启静默活体时，7 帧采样都须满足角度要求。仅比对身份时，角度只影响提示。

## [0.8.70]

- 沿用 0.8.61 的公开接口。使用 0.8.61 的应用升级时无需修改调用代码。

## [0.8.61]

- 人脸库按当前配额限制每个库可新增的记录数。已有记录数超过默认上限时，仍可搜索和更新已有 ID。请通过 maximumGalleryEntries 读取当前上限。

## [0.8.60]

- 五平台图片和相机录入统一使用 FaceCaptureConfig。默认返回对齐图和人脸特征编码，也可只取其中一项。需要清晰度检查的图片请调用 captureImage。普通图片采集和特征提取沿用原有行为。
- 录入清晰度阈值默认为 2，可设置为 0 到 6 之间的有限数，支持小数。分数等于阈值时通过。设为 0 仅关闭评分，此时分数为空。录入结果包含目标框、检测置信度和实际阈值。
- 多人照片只检查面积最大的有效人脸。最大脸模糊时整张照片不通过，批量录入继续处理下一张，并保留同 ID 的原记录和头像。
- 相机抓拍模糊时继续向同一请求送帧。SDK 重新判断稳定性并完整倒计时。800 毫秒内暂缓人脸不稳定和保持不动两类提示，其他引导、结果及超时照常交付。
- 独立活体、开启静默活体的 1:1 验证和单人 1:N 搜索的 RGB 静默活体阈值默认改为 0.88，范围仍为 0.80–0.99，包含边界。显式设置的阈值、身份相似度和红外活体配置保持不变。
- 相机录入原有的布尔参数改为录入配置。C 接口新增 hiface_session_capture_image_v1，HiFaceFlowConfigV1 和 HiFaceFlowResultV1 增加 capture 字段。请使用配套头文件和 SDK 重新编译应用。Swift 调用方重新编译后才能使用新的默认实参。

## [0.8.52]

- 五个平台均可为独立活体和 1:1 验证分别设置 RGB 静默活体阈值。与 1:N 搜索一致，默认 0.90，范围 0.80–0.99，包含边界。1:1 验证仅在开启静默活体时使用该阈值。请重新编译使用新版配置的应用。
- 1:1 验证开启静默活体且不要求动作时，人脸尺寸、关键点及姿态合格后才开始默认的 3 秒采集倒计时。俯仰角、偏航角和翻滚角均须在 ±25° 内。持续正脸时，默认在 400 毫秒采集第一帧，约 1.55 秒采完七帧。带动作的流程保持原有节奏。

## [0.8.51]

- 实时检测支持按需从输入帧获取整帧图片或 JPEG。图片按输入旋转角度校正，方向和尺寸与检测坐标系一致。Demo 仅在主脸的俯仰角、偏航角和翻滚角绝对值都小于 20° 时启用快门。置信度百分比和角度按整数显示，拍照判断使用原始角度。
- 人脸采集可以只返回对齐图。需要人脸特征编码时请显式开启 includeFeature。Android 必须传入此参数，iOS 和 HarmonyOS 默认为 false。Windows C++ 的 capture 现在返回 CaptureResult。只提取特征请改用 extractFeature，原 captureWithPreview 调用请改为 capture(image, true)。
- 图片采集和引导采集属于基础能力。提取特征和 1:1 验证需要特征权限，独立 RGB 活体和红外活体可分别使用。移动端关闭活体后，人脸搜索不再受上次活体权限错误影响。
- Demo 前后摄像头默认使用 1.0× 变焦，保留已保存的手动倍率。可用倍率取决于设备。iOS 实时检测拍照使用 toDetectionPhoto()，横屏最大 640×480，竖屏最大 480×640，等比缩小，不裁剪、不放大。通用整帧接口保留原分辨率。
- 改善 iOS、Windows 和 Linux Demo 快速返回实时检测页时的响应速度，优化 Linux 的人脸标签布局和鼠标指针刷新。

## [0.8.50]

- 五个平台的人脸库均支持可选的 extra 字段。可保存工号、昵称或 JSON 字符串，最多 1024 个 UTF-8 字节。省略 extra 会保留已有值，传入空串会清空。该字段不参与匹配。
- 连续人脸搜索在匹配成功后默认间隔 200 毫秒，设置范围为 200–5000 毫秒。间隔内继续检测人脸。Demo 显示“搜索成功”，无需倒计时。
- Demo 可选择默认摄像头并调整变焦倍率。支持的倍率取决于设备和采集方式。
- 正式授权允许在同一大版本内升级 SDK，运行版本须不低于签发版本。升级不改变授权范围或期限。
- 相机搜索可按需使用 RGB 活体，无须额外开通人脸采集。相机 1:1 验证配置动作时会检查 RGB 活体权限。

## [0.8.41]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.40]

- 精简离线授权存储。应用更新到本版后会新建授权库，原有业务数据保留。使用正式授权的应用需要重新导入有效证书。
- 加强正式授权的应用身份、功能范围和图库容量检查。存储繁忙时，到期提醒会间隔重试。
- 活体检测和 1:1 验证 Demo 默认要求单人脸。可选静音录像，验证通过并保存成功后可预览。每次保存成功后，Demo 会清理专用目录中超过 31 天的录像。

## [0.8.30]

- 相机搜索支持设置 RGB 活体阈值和按需返回结果帧 JPEG，活体未通过时不返回匹配身份。
- 超过 5 万条的图库仍可搜索全部记录，新增后会超出容量时返回图库已满错误。
- 修复了更新正式授权时，数据库繁忙导致状态查询过早返回成功的问题。

## [0.8.21]

- 优化 SDK。

## [0.8.20]

- 加强五个平台优化构建对内部符号和诊断信息的保护。Windows SDK 验包新增内置模型资源、区段权限和完整交付目录检查。
- 五个平台的双照片 1:1 比对页面提示建议默认阈值为 0.8。
- Linux Demo 简化了人脸搜索和活体设置，Windows Demo 改进了人脸库批量导入和窗口缩放时的页面布局。

## [0.8.19]

- 动作活体及带静默活体的 1:1 统一回正续采规则，高相似度时减少重复特征提取。

## [0.8.18]

- 五平台统一相机录入照片。同一帧可返回原画面 JPEG 和对齐图，原画面 JPEG 长边上限为 720 像素。

## [0.8.17]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.16]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.15]

- Release SDK 0.8.15 for all five platforms.

## [0.8.14]

- Release SDK 0.8.14 with the current public API.
- Artifact, sensitive-content and hardening checks completed; functional and main-flow acceptance was not repeated.

## [0.8.13]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.12]

- Store authorization in hiface-runtime-v2/runtime_v2.db and preserve the existing authorization directory and app data on upgrade.
- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.11]

- 已有七 Core 私有候选；合并构建与加固配置后须重建，完整验收及发布批准待完成。

## [0.8.9]

- Rename public access types to HiFaceAccess and preserve the existing method contracts.
- Reuse trial and commercial certificates across SDK upgrades without extending validity or resetting authorization state.
- Preserve the optional AccessUI declarations for binary consumers and retain the existing runtime storage and identity checks.

## [0.8.8]

- Authorization state uses hiface-runtime-v1/runtime_v1.db; prototype state is never read, migrated or deleted.
- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.7]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.6]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.5]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.3]

- Unified trial and commercial authorization in the shared Core/SQLite runtime.db; old state is not migrated.
- Fixed inconsistent status at feature expiry and startup error 14 during concurrent activation/renewal; identical certificate import remains idempotent.
- Simplified the two-line face-search status, retaining complete face IDs and liveness scores.
- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.2]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.1]

- Aligned the Demo SDK Settings entry with the other platforms.
- Check release inputs before building and bind the delivery report and README to the exact packaged HAR bytes.
- Retain the reviewed public API, feature space and encrypted model baseline. Candidate builds, device acceptance and publication approval remain pending.

## [0.8.0] - Preparation, not published

- Changed the authorization-state persistence checkpoint to 10 seconds while retaining per-use and output-boundary validation.
- Aligned the five SDK and Demo identities; binary, device and full public-tree acceptance remain pending for this candidate.

## [0.7.0] - Preparation, not published

- Aligned SDK and Demo release identities while preserving direct SDK ownership and lifecycle cleanup.
- Strengthened candidate and public-resource validation; fresh builds and device acceptance remain pending.

## [0.0.6] - Local candidate, not published

- Updated SDK and Demo integration, runtime state handling and package validation.

## [Unreleased]

## [0.0.5] - Local candidate, not published

- Bound the JDX feature preprocessing configuration to the authenticated BPHFM2 feature container. Existing feature spaces and databases are not automatically relabeled or migrated.
- Selected the reviewed NCNN A profile on HarmonyOS and retained the existing public signature baseline.
- Fixed concurrent clock sampling, retained fail-closed runtime checks, and unified the default search database filename.
- Strengthened candidate validation and require a valid freshly packaged HAR before negative release tests. Device acceptance remains separate.

## [0.0.4]

- Added a separate GRAY8 infrared liveness API with explicit device-calibrated thresholds.
- Hardened Native runtime checks and release binaries.
- Added bilingual Demo comments and synchronized generated English resources.
- Preserved offline RGB detection, capture, verification and search workflows.

## [0.0.1] - Release candidate

- Exposed SDK-owned capabilities as public interfaces returned by HiFaceSdk; removed internal port constructors and unreachable internal HAR declarations.
- Kept EAR/MAR and derived action metrics internal; public detection provides boxes, confidence, landmarks and optional pose/mesh.
- Froze public signatures and verified the previous integration example against the updated Release HAR.
- Preserved original HF1 features with explicit feature-space IDs; added lightweight metadata pages, existence checks and metadata-only updates.
- Moved closing the face database and releasing its cache to background work, rejecting queued operations after close.
- Rejected integer truncation at the N-API boundary and aligned search thresholds with Core float32 semantics.

- Aligned SDK and Demo versions with the Android/iOS 0.0.1 release train; verified local zero-major HAR build and OHPM prepublish (registry review pending).
- Added customer Demo checksums and commercial license; the SDK remains in iterative public Beta testing and should be upgraded promptly.
- Removed the pre-release fixed build-stage probe; runtime compatibility diagnostics use `getApiVersion()` and readiness uses `whenReady()`.

- Hardened customer Demo export and Release verification so only a fully validated HAR with all five encrypted models embedded exactly once can be delivered.
- Fixed Demo capture/liveness/search startup by passing the shared SDK as a plain ArkUI component input, avoiding `@Prop` copies of live Promises and session state.
- Moved camera-flow/search start, stop and SDK destruction off the ArkUI thread; invalidate stale work immediately and order replacement starts after pending controls.

- Aligned liveness flow defaults and `hasActions()` with the Android SDK contract.
- Hardened camera-flow Native argument validation, Demo retry behavior and result-dialog frame suspension.
- Prepared the initial HarmonyOS release candidate of the HiFace bytecode HAR.
- Added offline face detection, capture, liveness, 1:1 verification and 1:N/M:N search.
- Added an independent face database, realtime frame backpressure and stable lifecycle errors.
- Added an arm64-v8a N-API library with embedded authenticated HFM2 models.
- Added consumer obfuscation rules and Release artifact hardening checks.
