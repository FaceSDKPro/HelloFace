# HiFace iOS SDK 版本说明

发布状态以所选 SDK 渠道的固定版本入口为准；本文件记录对应版本的交付内容。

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

- 五平台 Demo 改进人脸识别页、活体检测说明和相机取景框。实时人脸搜索默认请求 1440×1080，实际回调由设备协商。选择过的相机档位优先。

## [0.8.16]

- 修复设备系统时间校准后的离线授权恢复。有效证书可在校时后恢复使用，已到期证书继续按原到期日处理。

## [0.8.15]

- 发布五平台 SDK 0.8.15。

## [0.8.14]

- 发布五平台 SDK 0.8.14，保留现行公开 API。
- 本轮完成制品、敏感资料及加固检查；未重新执行功能与主流程验收。

## [0.8.13]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.12]

- 授权状态切换到 HiFaceRuntimeV2/runtime_v2.db，覆盖安装保留原授权目录和业务数据。
- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.11]

- 已有七 Core 私有候选；合并构建与加固配置后须重建，完整验收及发布批准待完成。

## [0.8.9]

- 公开授权类型统一改名为 HiFaceAccess，查询、导入及导出方法保持原契约。
- 试用及正式证书可随 SDK 升级复用；最低兼容版本、原有效期、应用身份及功能范围保持，升级不重置状态。
- 保持 HiFaceRuntimeV1/runtime_v1.db、宿主签名 Team ID 绑定及时间完整性检查。

## [0.8.8]

- 授权状态使用 HiFaceRuntimeV1/runtime_v1.db，不查找、迁移或清理旧目录。
- 正式授权绑定宿主 App 的 Bundle ID + 主程序签名 Team ID；不绑定证书指纹，不兼容旧 access-group 授权身份。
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

- 五平台由公共 Core/SQLite 统一管理试用和正式授权；使用 runtime.db，不迁移旧状态。
- 修复授权状态跨功能期限的不一致，以及启动恢复遇到转正/续期时的错误 14；同证重复导入保持幂等。
- 简化人脸搜索双行状态展示与相机生命周期处理；保留完整 faceID 和活体分数。
- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.2]

- 人脸库新增按 ID 批量删除、按组删除和清空全部特征的接口。优化跨连接缓存刷新和清空操作。
- 更新 SQLite 至 3.55.0，更新 NCNN 至 20261020。六个模型统一使用新版 PNNX 的 FP16 权重转换流程。
- Demo 优先显示新录入的人脸。Linux Demo 增加摄像头预览停顿后的自动恢复。

## [0.8.1]

- 统一 Demo 的“SDK参数设置”入口，并在导出前核对本地框架与 Demo 的版本和构建序号。
- 加强版本同步、候选打包和跨平台回归检查；公开 API、特征空间和模型密文保持当前已审查基线。
- 本地候选准备中；二进制、设备验收及本次发布批准待完成。

## 0.8.0 — Preparation, not published

- 将授权状态持久化检查周期统一为 10 秒，同时继续在每次能力调用和输出边界校验时间、代次与能力范围。
- 同步五平台 SDK 与 Demo 版本；二进制、真机和完整公开树验收仍须绑定本次候选。

## 0.7.0 — Preparation, not published

- 同步 SDK 与 Demo 版本，保持精简的直接接入方式。
- 加强独立消费者、最终产物身份和公开资源检查；构建及设备验收仍待完成。

## 0.0.6 — Local candidate, not published

- 更新 SDK 与 Demo 集成，改善资源生命周期和运行状态处理。

## 0.0.5 — Local candidate, not published

- Bound the JDX feature preprocessing configuration to the authenticated BPHFM2 feature container. Existing feature spaces and databases are not automatically relabeled or migrated.
- Selected the reviewed NCNN A profile on iOS; retained the compile-only arm64 Simulator stub and separate device model resources.
- Fixed concurrent clock sampling, retained fail-closed runtime checks, and unified the default search database filename.
- Strengthened final App model integrity, ZIP entry checks and candidate release validation. Target-device acceptance remains separate.

## 0.0.4

- Added a separate GRAY8 infrared liveness API with explicit device-calibrated thresholds.
- Hardened Native runtime checks and release binaries.
- Replaced the Simulator runtime with an arm64 compile-only stub and removed models, inference dependencies, and Intel `x86_64` support from Simulator slices.
- Added bilingual Demo comments and synchronized generated English resources.
- Preserved offline RGB detection, capture, verification and search workflows.
