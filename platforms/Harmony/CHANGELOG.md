# Changelog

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
