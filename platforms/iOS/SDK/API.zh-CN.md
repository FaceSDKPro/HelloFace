[English](API.md) | **简体中文**

# HiFace iOS 0.8.80 SDK API 指南

## 快速开始

使用支持 Swift 6 的 Xcode 和 iOS 15+ 真机。在 Xcode 中将交付的 `SDK` 目录添加为本地 Swift Package，也可选择已发布的二进制 Swift Package 及版本。链接 `HiFace` product，其中同时包含 `HiFace` 和 `HiFaceNative`。

新建 SwiftUI iOS 应用并替换 `ContentView.swift`，在 iPhone 上运行。空白图应显示 `imageNoFace`。Apple Silicon 模拟器可编译和启动应用，推理需使用真机。接入相机流程时再配置 `NSCameraUsageDescription`。

```swift
import Foundation
import HiFace
import SwiftUI

struct ContentView: View {
    @State private var status = "Running…"

    var body: some View {
        Text(status).task { await extractFeature() }
    }

    private func extractFeature() async {
        let sdk = HiFaceSDK()
        defer { sdk.close() }
        do {
            let image = try HiFaceRGBAImage(
                rgba: Data(repeating: 0, count: 256 * 256 * 4),
                width: 256, height: 256
            )
            switch await sdk.extractFeature(from: image) {
            case .success:
                status = "Feature extracted"
            case .failure(let error):
                status = String(describing: error.code)
            }
        } catch {
            status = String(describing: error)
        }
    }
}
```

`HiFaceSDK()` 自动在后台初始化；静态调用会等待就绪，相机初始化期间的 `.notReady` 只需丢弃本帧。SDK 不管理相机或权限。单次图片可按上例创建后关闭；实时页面应持有同一实例，避免每帧创建。

| `HiFaceConfiguration` 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `cpuThreads` | `.automatic` / `.two` / `.four`，默认 `.automatic` | 同一进程的实例须使用相同策略；首个会话创建后不能切换。 |
| `modelDirectoryURL` | 本地文件目录 URL，默认 `nil` | 默认使用 SDK 随附资源。自定义时保留完整模型目录；手动集成须保留两份 Framework 及其资源。 |

## API 参考

### 人脸检测

调用 `sdk.processFrame(frame, configuration: config)`。成功返回人脸框、置信度和关键点，无人脸时返回空列表。坐标以旋转后、未镜像的画面为准。

| `FaceDetectionConfiguration` 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `maxFaces` | 1–10，默认 1 | 限制返回的人脸数。 |
| `includesDetailedLandmarks` | 布尔值，默认关闭 | 开启后附带详细轮廓和头部角度。 |

相机分析帧要求偶数宽高，长边不超过 1920、短边不超过 1080，旋转为 0°、90°、180° 或 270°。
用附带 BT.601/709 矩阵信息的双平面 NV12（`420v` 或 `420f`）创建 `HiFaceCameraFrame`，填写实际旋转角度。同步调用返回前保持像素缓冲区有效。

`isMirrored` 只描述预览，不会镜像识别输入或结果；应用自行转换画框坐标。`includesDetailedLandmarks` 开启后，`mesh` 和 `headPose` 仍需分别判空；角度单位为度。

检测结果中的 `imageWidth` 和 `imageHeight` 表示旋转后、未镜像的整帧像素宽高，旋转 90° 或 270° 时宽高互换。结果不保存图片。开启 `includesDetailedLandmarks` 后可读取 `headPose`。在复用像素缓冲区前按需调用 `try frame.toRGBAImage()` 或 `try frame.toJPEG(quality: 95)`。输出为独立的原分辨率整帧图片，JPEG 质量为 1–100。

实时检测拍照时，在复用像素缓冲区前调用 `try frame.toDetectionPhoto()`。SDK 将整帧等比缩小到横屏最大 640×480、竖屏最大 480×640，不裁剪、不放大。例如 1280×720 的输入生成 640×360 的照片。检测坐标仍以原分辨率整帧为准。

### 人脸录入与照片采集

静态照片的宽高上限均为 2048 像素。任一边超出时，请先等比缩小再传入 SDK。提取特征要求缩放后的人脸宽高均至少为 100 像素。

| 接口 | 返回结果 |
|---|---|
| `await sdk.extractFeature(from: image)` | 提取最大人脸的特征，无人脸返回 `.imageNoFace`，人脸宽或高不足 100 像素返回 `.imageFaceTooSmall`。 |
| `await sdk.capture(image, includeFeature: false)` | 返回最大人脸的对齐图 `alignedFace`。只取图时 `feature` 为 `nil`。 |
| `await sdk.captureFaces(image, includeFeature: false)` | 返回最多 10 张脸的位置及各自的采集结果。没有人脸时成功返回空列表，小脸只影响对应条目。 |
| `await sdk.captureImage(image, config: config)` | 图片录入，选取面积最大的有效人脸，返回 `FaceCaptureResult`。 |
| `sdk.startCameraCapture(config: config, callbacks: callbacks)` | 相机引导录入，持续提交帧，成功后通过回调取得结果。 |

人脸库和 1:1 基准录入共用 `FaceCaptureConfig.enrollment()`。默认 `.both` 同时返回 333×333 对齐图和人脸特征编码。`.alignedOnly` 只取图，无需特征模型。`.featureOnly` 只取特征，不返回对齐图或相机整帧 JPEG。批量只取特征可用 `FaceCaptureConfig.enrollment(output: .featureOnly)`。

`minSharpness` 指定录入人脸所需的最低清晰度分数。**当人脸清晰度分数低于设定值时，SDK 会过滤该照片，不予录入。** 分数等于或高于设定值时，通过清晰度检查。

默认值为 `2`，取值范围为 `[0, 6]`，支持小数。阈值越高，对照片清晰度的要求越严格。设为 `0` 时关闭清晰度过滤，其他录入条件不变。

自定义阈值示例为 `try FaceCaptureConfig(output: .both, minSharpness: 2.5)`。

`maxPoseAngle` 仅用于相机引导录入。默认值为 `18`，俯仰、左右转头、歪头三个角度都须在 ±18° 内，包含边界。传入有限数，单位为度。小于 15 按 15 处理，大于 30 按 30 处理，区间内保留小数。传 `0` 会采用 ±15°。单张图片和批量导入忽略该参数。

以下配置允许三轴分别偏转至 ±20.5°。

```swift
let quality = FaceCaptureQualityConfig(detectionConfidence: true, eyeOpenScore: true,
    headPose: true, sharpness: true, brightness: true)
let config = try FaceCaptureConfig(maxPoseAngle: 20.5, quality: quality)
sdk.startCameraCapture(config: config, callbacks: callbacks)
```

**录入和 1:N 搜索的质量字段**

从录入结果的 `x`、`y`、`width`、`height` 读取目标框。`FaceCaptureResult.quality` 和相机录入的 `FaceFlowResult.quality` 都返回 `FaceCaptureQuality`，`FaceSearchFace.quality` 返回 `FaceSearchQuality`。

| 配置开关 | 在质量对象上读取 | 含义和范围 |
|---|---|---|
| `detectionConfidence` | `detectionConfidence` | 人脸检测置信度，0–1。与身份相似度、活体分数相互独立。 |
| `eyeOpenScore` | `eyeOpenScore?.left` / `eyeOpenScore?.right` | 按本人左右眼分别计分，各 0–1，越高表示睁得越充分。 |
| `headPose` | `headPose?.pitch` / `headPose?.yaw` / `headPose?.roll` | 采样帧的俯仰、偏航和翻滚角，单位为度。 |
| `sharpness` | `sharpness` | 越高越清晰，分数可超过 6。 |
| `brightness` | `brightness` | 人脸中心区域平均亮度，整数 0–255。 |

五项默认全关，此时质量对象为 `nil`。单项未请求或无法测量时，该项为 `nil`。左右眼独立判断，实际 0 分仍为 0。

`minSharpness = 2` 时，即使关闭 `sharpness`，分数低于 2 仍会被过滤。设为 0 并开启 `sharpness` 可只取分数。关闭 `headPose` 后相机仍按 `maxPoseAngle` 检查平滑角度，开启时返回抓拍帧实测角度。照片和仅取特征的录入也支持这五项。

评分会降低噪声和运动拖影对清晰度判断的干扰。评分过程不会改变头像或用于提取特征的图像。建议先用默认值 2，在目标设备上用清晰、失焦、运动模糊和暗光样本验证后再调整。

- 图片只检查最大脸，模糊时返回 `.imageFaceTooBlurry`（1204），不切换到其他人。本地和网络批量导入都应跳过该图、累计模糊数并继续，保留同 ID 的旧记录和头像。
- 普通图片采集、特征提取、搜索、比对和活体沿用原规则。导入已有的人脸特征编码不检查清晰度。

照片调用前先处理图像方向。每个 SDK 的静态队列可同时处理一个任务，另有四个等待名额。批量处理时逐张提交。照片接口无需相机权限，无活体判定。

**相机录入的进度与取消**

在 `onProgress` 中读取 `progress.stage`。默认要求画面中只有一张合格人脸。尺寸和姿态合格后，SDK 用最近 500 ms 内至少 3 帧的人脸框判断稳定性。样本足够即可判断，无需固定等待 500 ms。

| 阶段 | 界面与送帧处理 |
|---|---|
| `.faceUnstable` | 样本不足或人脸晃动。提示保持稳定，清除界面倒计时。 |
| `.holdStill` | 人脸稳定，开始显示 700 ms 倒计时并继续送帧。期间失去稳定性会重新计时。 |
| `.faceTooBlurry` | 本轮抓拍未达阈值。提示“人脸模糊，请保持稳定”，清除倒计时并继续向原请求送帧。SDK 从下一帧重新检查人脸、姿态和稳定性，达标后重新开始完整倒计时。 |

抓拍模糊后，SDK 会在 800 ms 内暂缓“人脸不稳定”和“请保持不动”两类提示。采样和倒计时照常进行。收到其他引导、结果或超时通知时，请立即更新界面。

启用清晰度检查时，每轮仅在倒计时结束后对抓拍帧评分一次。预览和倒计时期间不评分。模糊只触发进度回调，本轮不提取特征、不交付结果。无需再次调用 `startCameraCapture` 或定时重试。收到 `onResult` 后再展示确认界面，确认时直接保存本次结果。

引导录入默认没有超时或次数上限。持续模糊时可提示用户改善光线或检查对焦。用户退出时调用 `request.cancel()`，相机资源由应用释放。

相机可使用 `FaceCaptureCallbacks` 或 `FaceFlowCallbacks`。两个回调的结果都包含 `quality`。

相机录入回调的 `FaceCaptureResult` 同时提供 `frameJPEG`、`frameWidth` 和 `frameHeight`。
JPEG 是与 333×333 对齐图同一结束帧的完整画面，质量 95、等比缩小且宽高均不超过 720。
仅取特征、静态图片入口、无有效帧或编码失败时 JPEG 为 `nil`，宽高为 0；有效特征与对齐图仍可使用。SDK 不落盘或缓存历史画面。

`HiFaceRGBAImage(rgba:width:height:)` 接受连续 RGBA8888，字节数须等于 `width * height * 4`，构造时固定像素快照；也可直接传 `CGImage`。展示对齐图用 `alignedFace?.makeCGImage()`。

### 活体与 1:1 验证

静态比对和相机 1:1 均需要“特征与比对”授权。开启静默检测或配置任一动作都需要 RGB 活体授权。独立活体会在所选动作完成后执行静默检测。1:1 验证由静默活体开关决定是否执行此步骤。

分别使用 `sdk.startCameraLiveness(configuration:callbacks:)` 和 `sdk.startCameraVerification(configuration:callbacks:)` 启动流程，再持续送入相机帧。已有两份特征时，`await sdk.compare(feature:with:)` 返回 0–1 的相似度。相似度仅反映特征接近程度。

| 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `referenceFeature` | 1:1 验证必填 | 传入已录入的人脸特征。 |
| `threshold` | 建议 0.75–0.85，默认 0.80 | 1:1 相似度门槛。低于门槛时，完成比对的流程返回身份不匹配。 |
| `rgbLivenessThreshold` | 0.80–0.99，默认 0.88 | 独立活体和开启静默活体的 1:1 使用。分数等于阈值时通过。设置此值不会开启活体。 |
| `actions` | 0–4 步，默认空 | 活体接口空动作时执行静默活体。 |
| `requiresSilentLiveness` | 布尔值，1:1 验证默认关闭 | 开启后还要求静默活体通过。 |
| `allowsMultipleFaces` | 布尔值，默认关闭 | 控制流程是否允许画面中出现多人。 |
| `actionTimeoutMilliseconds` | 2,000–30,000 ms，默认 3,000 ms | 每步动作时限。 |
| `faceAcquisitionTimeoutMilliseconds` | 1,000–60,000 ms，默认 10,000 ms | 首次取脸时限。 |

`actions` 顺序执行并允许重复，取值为 `.shakeHead`、`.nodHead`、`.blink`、`.openMouth`。1:1 动作为空且 `requiresSilentLiveness=false` 时只验证身份，不包含活体。`FaceFlowResult.passed` 才表示通过；`similarity`、`livenessScore` 为 `nil` 表示未产生，不能当作 0；图片存在不表示通过。`frameWidth`、`frameHeight` 是 JPEG 像素尺寸，无图时为 0。

相似度建议范围为 0.75–0.85，默认配置值为 0.80；1:1 验证和按特征查库的 API 实际允许 0–1，相机连续搜索仅允许 0.75–0.85。

独立活体和 1:1 验证分别设置 RGB 静默活体阈值。7 帧去掉最高分和最低分后，其余 5 帧的平均分达到阈值即通过活体检测。1:1 的身份相似度阈值、相机搜索阈值及红外阈值独立设置。

以下示例将两种流程的活体阈值都设为 0.92，保持 1:1 相似度阈值为 0.80。省略 `rgbLivenessThreshold` 时使用默认值 0.88。

```swift
let live = try FaceLivenessConfiguration(rgbLivenessThreshold: 0.92)
let combined = try FaceVerificationConfiguration(
    referenceFeature: referenceFeature, threshold: 0.80,
    requiresSilentLiveness: true, rgbLivenessThreshold: 0.92)
```

活体和验证的 `onResult` 会交付通过或拒绝的结果，先读 `outcome`。只有本轮执行了对应步骤才会返回相似度或活体分数。独立近红外活体使用 `await sdk.evaluateInfraredLiveness(_:realThreshold:)`，传入真实 GRAY8 红外帧、图中人脸框和按设备标定的阈值（建议 0.80–0.99，初始值 0.90，API 实际允许大于 0 且不超过 1）。阈值必填。

### 人脸库与搜索

入库或搜索需要“特征与比对”和“人脸搜索与特征入库”两项授权。图片搜索与相机搜索的要求相同。若无需活体，请设置 `needsLiveness: false`。开启 RGB 静默检测还需 RGB 活体授权。

用 `HiFaceSDK.openSearchDatabase()` 打开独立人脸库。通过 `saveFeature` 或 `saveFeatures` 按 Face ID 新增或更新，单批可保存 1–1,000 条。用 `search` 按特征查库。`entries` / `recentEntries` 返回元数据，`featureEntries` 分页读取含特征的记录。由调用方关闭显式打开的人脸库。人脸库由 actor 管理，按需使用 `try await` 调用。

每个不同的 Face ID 占一条记录。批量导入前，请查看 SDK 返回的 `maximumGalleryEntries`，确认当前单库上限。已有库超过默认上限时，仍可搜索和更新已有 ID。显式指定的配额同时限制搜索和特征写入。

保存相同 Face ID 会更新特征、时间、分组和标签。保存时未提供分组或标签，对应字段写入空串。同批出现重复 ID 时，这四项取最后一条记录的值，与时间戳大小无关。所有输入都须有效，校验或写入失败时整批回滚，此前已提交的批次保留。`contains(faceID:)` 返回是否存在，`entry(faceID:)` 不存在时抛出 `.notFound`，`delete(faceID:)` 返回是否实际删除。

`deleteFeatures` 每批删除 1–1,000 个非空 ID，重复或不存在的 ID 不多计。`deleteByGroup` 按非空组名精确匹配，`clearAll()` 清空当前人脸库并保留连接。三种操作分别原子提交，成功时返回实际删除条数。

分页 `offset` 为 0…`Int32.max`，默认 0；`limit` 为 1–1,000，默认 100。`entries` / `featureEntries` 按 Face ID 排序，`recentEntries` 按更新时间倒序。`updateTimeMilliseconds` 使用 Unix 毫秒，默认 0 表示当前时间，负数无效。关闭连接使用 `await database.close()`；关闭 SDK 不会关闭独立打开的连接。

**人脸记录与筛选**

| 字段 | UTF-8 长度与默认值 | 用途 |
|---|---|---|
| Face ID（`faceID`） | 必填，1–1024 个 UTF-8 字节 | 应用分配的记录 ID，全库唯一，区分大小写。不同分组使用同一 ID 也会更新同一条记录。 |
| `group` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 分组，例如 `building-A`。查询时精确匹配，`nil` 或空串表示不限分组。 |
| `tag` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 业务标签，例如 `staff`。查询时精确匹配，`nil` 或空串表示不限标签。 |
| `extra` | 可选，最多 1024 个 UTF-8 字节，新记录默认空串 | 业务文本，可存放工号 `staff-001`、昵称 `小林` 或 JSON 字符串。不参与筛选、相似度计算或排序。 |

四个字段各自最多 **1024 个 UTF-8 字节**，内容不得含 NUL。例如，`中` 占 3 字节，连续 341 个占 1023 字节，342 个占 1026 字节。超限会导致保存失败，SDK 不会自动截短。

同时指定分组和标签时，两项都必须匹配。均不指定时搜索全库。

**保存、修改和读取 `extra`**

要同时保存工号和昵称，可将它们序列化为一个 JSON 字符串，例如 `{"staffId":"staff-001","nickname":"小林"}`（43 个 UTF-8 字节）。1024 字节的上限适用于整个字符串，包括键名、引号、标点和空格。Swift 用 `extra.utf8.count` 计算字节数。

SDK 按普通文本读写 `extra`。只修改昵称时，应用需先解析原值，再写回修改后的完整 JSON 字符串。

单条 `saveFeature` 和批量 `FaceSearchFeatureEntry` 都可用 `extra:` 指定业务文本。

省略 `extra` 或传 `nil` 时，新记录写入空串，已有记录保留原值。传 `""` 清空。同批重复 ID 的 `extra` 以最后一次显式传入的字符串为准，包括空串。

`updateMetadata` 至少指定 `group`、`tag`、`extra` 之一。`nil` 保留对应字段，`""` 清空。下面只修改已有记录的 `extra`，并使用当前时间。特征、分组和标签保持不变。

```swift
try await database.updateMetadata(faceID: "face-001", extra: "staff-001")
```

从 `entry(faceID:)`、`entries`、`recentEntries` 和 `featureEntries` 返回的记录读取 `.extra`。按特征搜索命中后用 `match.entry.extra`。相机实时结果不含 `extra`，可按命中的 Face ID 查询当前记录。

**按已有特征查库（`FaceSearchConfiguration`）**

| 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `topK` | 1–100，默认 1 | 最多返回的匹配数。 |
| `threshold` | 建议 0.75–0.85，默认 0.80 | 仅用于按已有特征查库。返回相似度达到门槛的记录，无匹配时返回空列表；相机连续搜索使用下表的范围。 |

连续搜索使用 `sdk.startCameraSearch(configuration:callbacks:)`，它自行管理人脸库连接。

| 连续搜索参数 | 范围与默认值 | 用途 |
|---|---|---|
| `mode` | `.singleFace` / `.multiFace`，默认 `.singleFace` | 单人模式只处理最大人脸；多人模式按 `maxFacesPerFrame` 限制处理人数。 |
| `needsLiveness` | `true` / `false`；单人默认 `true`，多人默认 `false` | 是否开启 RGB 静默活体；多人模式不能设为 `true`。 |
| `rgbLivenessThreshold` | 0.80–0.99，默认 0.88 | 只影响单人 RGB 活体搜索，分数等于阈值时通过。设置此值不会开启活体。 |
| `returnFrameJPEG` | 默认 `false` | 设为 `true` 时才请求本轮结果帧 JPEG。关闭时跳过结果图缩放和编码，检测框仍按原图坐标返回。 |
| `quality` | 默认 `nil` | 仅 1:N 可选。M:N 设置质量项会报参数错误。 |
| `threshold` | 0.75–0.85（含端点），默认 0.80 | 相机连续搜索的身份匹配门槛；相似度大于等于该值才算身份匹配，活体仍须单独通过。 |
| `searchIntervalMilliseconds` | 100–6,000 ms，默认 100 ms | 仅匹配成功后等待，期间继续检测人脸。低于 100（含 0）按 100 处理，高于 6,000 按 6,000 处理。 |
| `searchTimeoutMilliseconds` | 1,000–15,000 ms，默认 3,000 ms | 从首次选中人脸开始计算的单轮时限。低于 1,000（含 0）按 1,000 处理，高于 15,000 按 15,000 处理。 |
| `maxFacesPerFrame` | 1–5，默认 3 | 多人模式处理上限。单人模式仅处理最大脸。 |

**单人搜索质量**

仅 1:N 可传入 `quality`。M:N 必须省略该配置，即使五项都关闭。字段和单位见录入部分的质量表。仅对已评分帧和有脸的本轮结果按需测量。纯检测预览和成功间隔内不测量。返回质量无需开启 JPEG，也不影响匹配和活体阈值。

睁眼分数根据眼部几何比例估算。左右眼和头姿在同一帧共用一次模型推理，两项都关闭时跳过该模型。

```swift
let config = try FaceSearchSessionConfiguration(
    mode: .singleFace, quality: FaceSearchQualityConfiguration(
        detectionConfidence: true, eyeOpenScore: true, headPose: true,
        sharpness: true, brightness: true))
```

未开启质量时 `face.quality` 返回 `nil`。单项未请求或无法测量时对应值为 `nil`，左右眼可独立缺测。

在 `onResult` 中从 `FaceSearchResult` 读取左右眼。只使用结果帧的数据，避免混入最新 `onFrame` 的测量值。

```swift
let eyes = result.frame.faces.first?.quality?.eyeOpenScore
let left = eyes?.left
let right = eyes?.right
```

**超时返回哪一帧**

人脸库中有候选记录且不在成功间隔内时，从首次选中人脸开始计时。等待人脸出现不占用时限，未匹配重试不重新计时。轮内检测到整帧无人脸时，本轮直接结束。

`.timeout` 优先保留截止前完成的有效匹配。没有达标项时，返回本轮最高有效相似度所在的整帧。同分取较新帧，没有有效分数时返回超时当帧。多人模式保留同一帧的所有选中人脸。结果可能早于当前预览，请按 `frame.frameID` 关联人脸框、分数和可选 JPEG。

有效相似度要求在截止前完成查库，启用活体时还须通过同帧活体检查。实测 0 分也参与比较。

例如阈值为 0.80，本轮只有 0.76 和 0.71 两个有效分数，超时返回 0.76 所在帧，身份 ID 为空。若请求了质量，测量值也来自该帧。

**如何判断一次新的匹配**

先检查本轮结束原因。只有 `.matchFound` 和 `.timeout` 可能包含有效匹配。再逐脸检查 `thresholdPassed`，仅使用达标人脸的身份。只有 `.matchFound` 会启动成功间隔。

例如将 `searchIntervalMilliseconds` 设为 `5000`。命中后继续送帧，间隔内仍检测人脸。收到 `.successInterval` 时，本帧没有新的查库结果，请勿重复签到或放行。间隔结束后，SDK 在下一张符合条件的帧上重新搜索。

`startCameraSearch` 立即返回会话，准备期间继续送帧。`update(configuration:)` 替换配置并作废旧结果。`onFrame` 用于显示，业务读取 `onResult`。运行中的技术错误会暂停搜索，修复后可用 `resume()` 恢复。

开启活体后，人脸框宽或高超过旋转后画面对应边长的 70% 时提示后退，等待新帧。关闭活体的 1:N 和 M:N 搜索沿用原尺寸规则。

Demo 用最新检测坐标画框。成功间隔内，若相邻检测相隔不超过 300 毫秒且人脸框能唯一对应，绿框和评分从原评分到达起最多保留 1 秒。框移动时，底部结果保持稳定。新判定会替换旧结果，丢脸或关联不明确时清除旧评分。超过 1.2 秒没有新帧时清除人脸框。业务判断始终使用 `onResult`。

先看 `endReason`。`.spoofDetected` 表示活体未通过。本轮直接结束，保留活体分数，不提取特征、不查库，也不返回身份或相似度。`frameID` 标识同一次采样。`frameJPEG` 是可选的结束帧整图，绘制人脸框时按原始帧尺寸换算。

人脸特征应原样保存。更换为不兼容的模型时，从原照片重新提取并导入。应用负责取得用户同意，以及保护和删除照片和特征。

**打卡后切换流程**

`onResult` 只表示本轮搜索结束，`pause()` 仍占用相机流程。同一 SDK 实例切换到相机录入、独立活体或 1:1 验证前，先停止送帧并调用 `faceSearchSession.close()`，否则新请求会报 `.busy`（1401）。新流程结束或取消后，用 `startCameraSearch` 新建会话。

## 错误处理与资源释放

静态图和实时接口返回 Swift `Result`，配置初始化和人脸库接口可能抛错。按 `HiFaceError.code` 处理。相机回调在 `MainActor` 交付。功能页复用同一个 SDK，用完调用 `close()`。

| 情况 | 处理方式 |
|---|---|
| `.notReady` | 模型初始化、运行时正忙或相机跳帧时，丢弃当前帧，继续送入最新帧。 |
| `.busy` (1401) | 静态任务繁忙时等任务完成。相机流程冲突时，对搜索会话调用 `close()`，对未完成的单次请求调用 `cancel()`。 |
| `.invalidArgument` | 检查参数、帧格式与缓冲区。 |
| `.deviceClockInvalid` (1608) | 核对并校准设备时间。 |
| `.closed` | 停止向此实例继续提交任务。 |
| `.resourceExhausted` | 减少并发任务并检查内存、磁盘和容量，处理后再重试。 |
| `.databaseError` | 检查人脸库路径、权限及存储状态；保留原数据，避免自动删库。 |
| `.internalError` | 停止本次请求，记录 SDK 版本及错误码并联系支持。 |

同一 SDK 实例一次只能运行一个相机流程。切换时无需关闭 SDK。相机和预览由应用管理。`onError` 用于技术失败，业务结果读取对应结论。

相机输入须在同步送帧调用返回前保持有效。静态图任务在 `await` 返回前保留输入。结果图片可能为空，不代表失败或通过。

相机方法返回的 `FaceRequest` 可用 `cancel()` 取消。取消相机流程或关闭 SDK 时不会补发相机终态回调。

静态图片调用没有取消句柄。取消 Swift `Task` 后，SDK 作业仍会继续。`await` 返回后先确认任务未取消且页面仍有效。

`close()` 不等待在途调用结束。如果 SDK 在静态图片请求或特征比较完成前关闭，等待中的任务会收到错误码为 `.closed` 的失败结果。请停止向已关闭的实例提交任务。

当前模型不支持 12 周岁以下儿童人脸识别，不能用于金融场景。室外人脸搜索使用宽动态范围大于 105 dB 的相机。
