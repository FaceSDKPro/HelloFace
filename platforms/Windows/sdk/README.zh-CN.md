[English](README.md) | **简体中文**

# HiFace Windows SDK · 0.8.80


## 快速开始

使用 Windows 10/11 x64、Visual Studio 2022 桌面 C++ 工具和 CMake 3.22.1+。在 PowerShell 中进入 SDK 目录并运行：

```powershell
cmake -S ../examples -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$PWD"
cmake --build build --config Release --target hiface_model_consumer
./build/bin/Release/hiface_model_consumer.exe
```

[model_consumer.cpp](../examples/model_consumer.cpp) 加载内置 CPU 模型并检测空白图。成功时输出 `Built-in CPU models and blank RGBA detection passed without external model files`。示例构建会把 DLL 复制到可执行文件所在目录。

在自己的项目中，将 `CMAKE_PREFIX_PATH` 指向 SDK 目录，调用 `find_package(HiFace 0.8.80 CONFIG REQUIRED COMPONENTS C)` 并链接 `HiFace::HiFace`。先用 `hiface_runtime_configure_v1` 配置运行时，再用 `hiface_session_create_v1` 创建会话，通过 `hiface_windows_session_load_model_v1` 加载需要的模型，最后调用 `hiface_session_prepare_loaded_models_v1`。部署时把 `bin/` 的 x64 DLL 放到程序旁，并部署应用所需的 CRT。

## API 参考

函数签名和结构体定义见 `include/hiface/hiface_c_api.h` 与平台头文件。含 `struct_size` 的结构体填 `sizeof(...)`。 带 `api_version` 的结构体填 `HIFACE_C_API_VERSION_V1`。C API 的配置由调用方填写，下表中的建议值可作为初始配置。

先将配置清零，再显式设置必填字段。初始化与模型加载是同步调用，放在工作线程；每次模型报告都先设置 `struct_size`。首个 Session 创建后，进程级配置不能改成另一组值。

| 配置字段 | 范围与建议值 | 用途 |
|---|---|---|
| `HiFaceRuntimeConfigV1.cpu_threads` | 0、2、4，推荐 0 | 0 自动选择线程数；同一进程须保持一致。 |
| `HiFaceConfigV1.compute_mode` | `HIFACE_COMPUTE_CPU` | 当前交付使用 CPU。 |
| `HiFaceConfigV1.enable_feature` | 0 或 1 | 提取特征、相机身份验证和搜索所需的特征能力；使用前设为 1 并加载相应模型。 |
| `HiFaceConfigV1.enable_landmark` | 0 或 1 | 详细关键点与动作所需能力；开启时还须填写下面两个门槛。 |
| `HiFaceConfigV1.eye_closed_ear_threshold` | 0.05–0.45，推荐 0.18 | 眨眼判定门槛，关闭关键点能力时忽略。 |
| `HiFaceConfigV1.mouth_open_mar_threshold` | 0.05–0.80，推荐 0.22 | 张嘴判定门槛，关闭关键点能力时忽略。 |

先加载检测模型；提取特征、比对图像或搜索时再加载特征模型，详细关键点和动作再加载关键点模型，RGB 活体同时需要两份静默活体模型。仅把能力字段设为 1 不代表模型已加载，加载后仍须检查 prepare 结果。

### 人脸检测

照片用 `hiface_session_process_rgba_v1`，相机用 `hiface_session_process_camera_yuv420_v1`。传入实际行步长和旋转角度。成功时读取 `faces[0..count)`；无人脸时 `count=0`。人脸框为左上角和宽高，单位是像素。相机结果对应旋转后、未镜像的画面。

| `HiFaceDetectionRequestV1` 参数 | 范围与建议值 | 用途 |
|---|---|---|
| `max_faces` | 1–10，建议从 1 开始 | 限制返回的人脸数，`capacity` 至少等于此值。 |
| `detailed_landmarks` | 0 或 1，建议从 0 开始 | 开启后附带详细关键点及头部角度，须启用对应模型。 |

`HiFaceFrameResultV1.faces` 指向调用方的人脸数组，`capacity` 填数组容量，结果结构体先填 `struct_size`。`pose_valid`、`mesh_valid`、`metrics_valid` 分别表示对应字段是否有效，不从数值 0 推断有效性；头部角度单位为度。输入像素及步长仅在同步调用期间借用，返回后可复用。

检测结果不保存图片。`image_width` 和 `image_height` 是旋转后、未镜像的整帧像素宽高，旋转 90° 或 270° 时宽高互换。若 `pose_valid` 有效且角度符合条件，可在复用原输入平面前对同一个 `HiFaceYuv420FrameV1` 调用 `hiface_yuv420_to_rgba_v1` 或 `hiface_yuv420_to_jpeg_v1`。两者都同步输出原分辨率整帧。RGBA 缓冲区由调用方提供，至少需要 `width * height * 4` 字节。JPEG 质量为 1–100，若需保留数据，请在回调返回前复制。Windows C++ 的 `CameraFrame` 也提供 `toRgba()` 和 `toJpeg(95)`，返回独立副本。

### 人脸录入与照片采集

静态照片的宽高上限均为 2048 像素。任一边超出时，请先等比缩小再传入 SDK。提取特征要求缩放后的人脸宽高均至少为 100 像素。

包含 `<hiface/hiface_result_envelope.h>`。需要对齐图的相机引导录入、活体和验证可通过 `hiface_session_face_flow_copy_result_with_media_v1` 返回同一结束采样的完整 JPEG。读取 `HiFaceFlowMediaV1.jpeg`、`jpeg_size`、`width` 和 `height`；由共享 Core 以质量 95 编码，等比缩小且不放大，宽高均不超过 720。无图或编码失败时为 NULL/0，特征和 333×333 对齐图继续按原结果返回。结果字节在停止或下一轮开始后仍有效，使用完调用 `hiface_flow_media_release_v1`；不落盘、不复用历史画面。静态照片可按需返回对齐图、特征或两者，不生成相机结束帧。

#### 人脸库和 1:1 基准录入

用 `HIFACE_CAPTURE_ENROLLMENT_INIT` 初始化 `HiFaceCaptureConfigV1`。默认 `HIFACE_CAPTURE_BOTH` 同时返回对齐图和特征。`HIFACE_CAPTURE_ALIGNED_ONLY` 只取图，无需特征模型。`HIFACE_CAPTURE_FEATURE_ONLY` 只取特征，不返回对齐图或场景 JPEG。不请求的缓冲区传 `NULL, 0`。以下示例适合批量导入。

```c
HiFaceCaptureConfigV1 config = HIFACE_CAPTURE_ENROLLMENT_INIT;
config.output = HIFACE_CAPTURE_FEATURE_ONLY;
config.quality = HIFACE_CAPTURE_QUALITY_SHARPNESS | HIFACE_CAPTURE_QUALITY_BRIGHTNESS;
HiFaceCaptureResultV1 target = {0};
float feature[HIFACE_FACE_FEATURE_DIMENSION];
HiFaceStatus status = hiface_session_capture_image_v1(
    session, rgba, rgba_size, width, height, &config, &target,
    feature, HIFACE_FACE_FEATURE_DIMENSION, NULL, 0);
```

`min_sharpness` 指定录入人脸所需的最低清晰度分数。**当人脸清晰度分数低于设定值时，SDK 会过滤该照片，不予录入。** 分数等于或高于设定值时，通过清晰度检查。

默认值为 `2`，取值范围为 `[0, 6]`，支持小数。阈值越高，对照片清晰度的要求越严格。设为 `0` 时关闭清晰度过滤，其他录入条件不变。仅提取特征时也应用相同的阈值。

在 `target.x/y/width/height` 读取目标框，在 `target.quality` 读取测量值。相机将选项写入 `flow.capture.quality`，从 `HiFaceFlowResultV1.capture` 读取同一结构。默认全部关闭，`quality.requested` 为 0。使用 `HIFACE_CAPTURE_QUALITY_ALL` 打开全部五项。`quality.requested` 只记录请求项，实际是否有值由对应的 `has_*` 表示。单眼缺测只影响该侧，实际 0 分保留。

| 可按位组合的返回项 | `quality` 字段 | 读取前检查 |
|---|---|---|
| `HIFACE_CAPTURE_QUALITY_DETECTION_CONFIDENCE` | `detection_confidence`，人脸检测置信度，0–1 | `has_detection_confidence` |
| `HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE` | `left_eye_open_score`、`right_eye_open_score`，本人左右眼各 0–1 | `has_left_eye` / `has_right_eye` |
| `HIFACE_CAPTURE_QUALITY_HEAD_POSE` | `pitch`、`yaw`、`roll`，抓拍帧角度，单位为度 | `has_head_pose` |
| `HIFACE_CAPTURE_QUALITY_SHARPNESS` | `sharpness`，可超过 6 | `has_sharpness` |
| `HIFACE_CAPTURE_QUALITY_BRIGHTNESS` | `brightness`，人脸中心区域平均亮度，0–255 | `has_brightness` |

`min_sharpness = 2` 时，即使不请求清晰度，低于 2 仍会被过滤。关闭头姿返回也不影响相机的 `max_pose_angle` 检查。将 `min_sharpness` 设为 0 并请求清晰度可只测量、不过滤。照片请求眼睛或头姿时须加载 `HIFACE_MODEL_LANDMARKS`。

评分会降低噪声和运动拖影对清晰度判断的干扰。评分过程不会改变头像或用于提取特征的图像。建议先用默认值 2，在目标设备上用清晰、失焦、运动模糊和暗光样本验证后再调整。

- 图片只检查最大有效脸。只有 `HIFACE_STATUS_OK` 可以保存特征。`HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY` 时可读取质量信息，批量导入应累计模糊数并跳过本图，保留同 ID 的旧记录和头像。
- 通用图片采集、特征提取、搜索、比对、活体和已有特征编码导入都不执行录入清晰度检查。

**相机引导录入**

以下示例同时请求对齐图和特征，使用已就绪的 `session`。`now_ms` 和后续相机帧的时间戳取自同一单调时钟，单位为毫秒。

```c
HiFaceCaptureConfigV1 enrollment = HIFACE_CAPTURE_ENROLLMENT_INIT;
HiFaceFlowConfigV1 flow = {0};
flow.struct_size = sizeof(flow);
flow.api_version = HIFACE_C_API_VERSION_V1;
flow.mode = HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE;
flow.capture = enrollment;
flow.has_max_pose_angle = 1;
flow.max_pose_angle = 20.5f;
flow.min_face_size_pixels = HIFACE_FLOW_DEFAULT_MIN_FACE_SIZE_PIXELS;
flow.frontal_hold_ms = HIFACE_CAPTURE_FRONTAL_HOLD_MS;
HiFaceStatus started = hiface_session_face_flow_start_v1(session, &flow, now_ms);
```

- 只取图时将 `flow.mode` 改为 `HIFACE_FLOW_GUIDED_CAPTURE`，并将 `flow.capture.output` 设为 `HIFACE_CAPTURE_ALIGNED_ONLY`。只取特征时保留示例的模式，改用 `HIFACE_CAPTURE_FEATURE_ONLY`。
- `flow.capture` 全为零时，SDK 根据模式选择输出，清晰度阈值仍为 2。要关闭清晰度过滤，保留有效的 `output`，设置 `flow.capture.min_sharpness = 0`。
- `flow.has_max_pose_angle = 0` 使用默认值 18°。设为 `1` 时，`flow.max_pose_angle` 指定俯仰、偏航和翻滚各自允许的最大绝对角度，包含边界。仅用于相机引导录入，须为有限数，支持小数。低于 15 取 15（包括显式传入的 0），高于 30 取 30。
- 示例显式设置了 `HIFACE_CAPTURE_FRONTAL_HOLD_MS`（700 ms）。直接调用 C 接口时，`frontal_hold_ms = 0` 会跳过保持时长，仍须通过稳定性检查。

启动成功后持续调用 `hiface_session_process_camera_yuv420_v1`。默认要求一张合格人脸，SDK 在最近 500 ms 内至少收集 3 帧人脸框判断稳定性。检查 `out_event.kind` 和 `out_event.stage` 来更新界面。

| 进度或结果 | 应用处理 |
|---|---|
| `HIFACE_STAGE_FACE_UNSTABLE` | 样本不足或人脸晃动，清除界面倒计时。 |
| `HIFACE_STAGE_HOLD_STILL` | 按 `frontal_hold_ms` 显示倒计时。启用评分时，每轮仅在保持结束后对抓拍帧评分一次。 |
| `HIFACE_STAGE_FACE_TOO_BLURRY` | 这是 `HIFACE_FLOW_EVENT_PROGRESS`。提示人脸模糊，清除界面倒计时，继续向同一请求送帧。SDK 从下一帧重新判断人脸、姿态和稳定性，再完整倒计时。本轮不提取特征，不复制结果。 |
| `HIFACE_FLOW_EVENT_RESULT_AVAILABLE` | 复制结果并检查 `outcome`。仅在 `HIFACE_FLOW_OUTCOME_PASSED` 时读取 `HiFaceFlowResultV1.capture` 和所请求的输出。确认保存时不再评分。 |

抓拍模糊后，SDK 会在 800 ms 内暂缓“人脸不稳定”和“请保持不动”两类提示。采样和倒计时照常进行。收到其他引导、结果或超时通知时，请立即更新界面。

示例中采集时限为 0，持续模糊时会一直等待。无需重新启动流程或定时重试。退出时调用 `hiface_session_face_flow_stop_v1`。如果设置了 `final_capture_timeout_ms`，模糊不会延长该时限。

**Windows C++**

使用 `auto config = hiface::FaceCaptureConfig::enrollment();`，按需设置 `config.output` 和 `config.minSharpness`。人脸清晰度分数低于 `config.minSharpness` 时，SDK 会过滤该照片，不予录入。

`maxPoseAngle` 仅用于相机引导录入。默认值为 `18`，俯仰、左右转头、歪头三个角度都须在 ±18° 内，包含边界。传入有限数，单位为度。小于 15 按 15 处理，大于 30 按 30 处理，区间内保留小数。传 `0` 会采用 ±15°。单张图片和批量导入忽略该参数。

```cpp
auto config = hiface::FaceCaptureConfig::enrollment();
config.maxPoseAngle = 20.5f;
config.quality = HIFACE_CAPTURE_QUALITY_ALL;
client.startCameraCapture(config);
```

- 未请求质量时，照片的 `quality` 为 `std::nullopt`，相机的 `quality()` 返回 `nullptr`。人脸框仍可从照片结果或相机的 `metadata.capture` 读取。
- 图片调用 `client.captureImage(image, config)`，成功后读取 `CaptureResult::quality`。错误通过 `hiface::Error::status` 判断。
- 相机调用 `client.startCameraCapture(config)`。调用 `client.process(frame)` 后读取 `FrameUpdate::event`，成功后从 `FrameUpdate::result` 取得 `FlowResult::quality()`。退出时调用 `client.cancelFlow()`。
- C++ 默认保持 700 ms。自定义时将配置写入 `FlowOptions::capture`，设置 `frontal_hold_ms` 后调用 `beginFlow`。Windows Demo 使用 1000 ms。

**相机帧取消**

检测、搜索和单次流程都可调用 `client.process(frame, is_current)`。在帧入队时记录页面代次，让 `is_current()` 比较该代次与当前值。工作线程可能多次调用它，只做快速检查，不要在检查中调用同一个 `Client`。

检查返回 `false` 时，客户端丢弃整帧结果，返回的 `FrameUpdate` 只设置 `cancelled = true`。正在进行的采集、活体或验证会结束，搜索恢复到流程开始前的配置。取消单个搜索帧不会关闭连续搜索。SDK 调用失败仍按原有方式报告错误。

如果离页后不再送帧，请在持有者线程直接调用 `client.cancelFlow()`。将结果转交 UI 时，显示前再核对一次页面代次。

#### 通用图片采集

- `hiface_session_capture_rgba_v1` 采集最大人脸，按需返回对齐图、特征或两者。无人脸或人脸过小分别返回 `HIFACE_STATUS_IMAGE_NO_FACE` 或 `HIFACE_STATUS_IMAGE_FACE_TOO_SMALL`。
- `hiface_session_capture_faces_rgba_v1` 采集多张脸。调用方提供容量 1–10，逐张读取状态，无人脸时成功返回 `count=0`。
- 引导采集时，等用户确认录入后再保存特征。

C 接口通过采集模式和输出缓冲控制是否提取特征。静态图片采集不执行活体检测。

- 需要人脸特征编码时，静态图片传入 `out_feature`（多脸为 `out_features`），引导采集选择 `HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE`。采集成功后调用 `hiface_feature_encode_text_v1`，将返回的浮点特征转为人脸特征编码。
- 只取对齐图时，静态图片提供预览缓冲，单脸传 `out_feature=NULL`、`out_feature_count=0`，多脸传 `out_features=NULL`。引导采集选择 `HIFACE_FLOW_GUIDED_CAPTURE`。

C++ 通用图片采集的 `include_feature` 控制是否从照片中提取人脸特征编码。

- `true` 提取编码。`client.capture(image, true)` 返回的 `CaptureResult` 包含对齐图 `preview`、人脸特征编码 `text` 和浮点特征 `feature`。`captureFaces` 为每张成功采集的人脸返回相同的特征字段。
- `false`（默认）不提取编码。`client.capture(image)` 仍返回对齐图，`text` 为空字符串，`feature` 为 `std::nullopt`。

特征输出容量按 `HIFACE_FACE_FEATURE_DIMENSION` 个 `float` 计算，对齐图容量按 `HIFACE_ALIGNED_PREVIEW_RGBA_BYTES` 字节计算；两者单位不同。不要预览时传 `NULL/0`。

### 活体与 1:1 验证

静态比对和相机 1:1 均需要“特征与比对”授权。开启静默检测或配置任一动作都需要 RGB 活体授权。独立活体会在所选动作完成后执行静默检测。1:1 验证由静默活体开关决定是否执行此步骤。

开启 `FlowOptions::recordVideo` 或 `record_video` 后，请在使用完录像时及时删除文件。Demo 每次成功保存新视频后，自动删除专用目录中最后修改时间超过 31 天的录像。接入方另存的副本由接入方自行清理。

用 `hiface_session_face_flow_start_v1` 选择流程并持续送帧。独立静默或动作活体用 `HIFACE_FLOW_ACTION_LIVENESS`；1:1 用 `HIFACE_FLOW_FACE_VERIFICATION`，需要叠加静默活体时用 `HIFACE_FLOW_FACE_AUTHENTICATION`。已有两份特征可用 `hiface_feature_compare_v1` 取得 0–1 相似度。

| `HiFaceFlowConfigV1` 参数 | 范围与建议值 | 用途 |
|---|---|---|
| `action_count` | 0–4，录入必须为 0 | 动作数量，独立活体设 0 时仅执行静默活体。 |
| `verification_threshold` | 建议 0.75–0.85，推荐 0.80（须显式填写） | 完成比对且低于门槛时返回身份不匹配。验证还须传入 `verification_reference` 与特征长度。 |
| `rgb_liveness_threshold` | 0.80–0.99，默认 0.88，C 接口传 0 取默认值 | 独立活体和开启静默活体的 1:1 使用。分数等于阈值时通过。设置此值不会开启活体。 |
| `action_timeout_ms` | 推荐 3,000 ms | 单个动作时限；小于等于 0 时停用该计时。 |
| `face_acquisition_timeout_ms` | 推荐 10,000 ms | 首次取脸时限；小于等于 0 时停用该计时。 |
| `face_lost_timeout_ms` | 推荐 300 ms，小于等于 0 时停用 | 已锁定的人脸离开画面的最长等待时间。 |
| `multiple_faces_allowed` | 0 或 1，推荐 0 | 是否允许其他人脸同时出现；不提供跨帧身份跟踪。 |
| `multiple_faces_timeout_ms` | 推荐 500 ms，小于等于 0 时停用 | 不允许多人时，持续多人画面的最长等待时间。 |
| `final_capture_timeout_ms` | 除引导录入外须大于 0 | 独立活体和所有 1:1 模式均建议使用 4,000 ms。 |
| `min_face_size_pixels` | 必须为有限值且大于 0，建议 100 px | 采集所需的最小人脸宽、高；最终动态验证仍可采样较小的人脸。必须显式填写。 |
| `frontal_hold_ms` | 大于等于 0，建议 1,000 ms | 静默活体先保持正脸 400 ms，再按此时长均匀采集 7 帧。1:1 加静默活体且无动作时，计划采样跨度至少为 1,150 ms，最快在正脸合格后 1,550 ms 完成。 |

1:1 验证的最终阶段默认限时 4 秒。俯仰、左右转头和歪头的角度均以 ±25° 为正脸范围，包含边界。开启静默活体时，7 帧采样都须满足角度要求。仅比对身份时，角度只影响提示。

示例使用已就绪的 `session`。`now_ms` 与后续送帧使用同一单调时钟，单位为毫秒。示例将 RGB 静默活体阈值设为 0.92。若保留 `rgb_liveness_threshold` 的初始值 0，则使用默认值 0.88。

```c
HiFaceFlowConfigV1 config = {0};
config.struct_size = sizeof(config);
config.api_version = HIFACE_C_API_VERSION_V1;
config.mode = HIFACE_FLOW_ACTION_LIVENESS;
config.action_count = 0;
config.action_timeout_ms = 3000;
config.face_acquisition_timeout_ms = 10000;
config.face_lost_timeout_ms = HIFACE_FLOW_DEFAULT_FACE_LOST_TIMEOUT_MS;
config.multiple_faces_timeout_ms = HIFACE_FLOW_DEFAULT_MULTIPLE_FACES_TIMEOUT_MS;
config.final_capture_timeout_ms = HIFACE_LIVENESS_FINAL_CAPTURE_TIMEOUT_MS;
config.frontal_hold_ms = 1000;
config.min_face_size_pixels = 100.0f;
config.verification_threshold = 0.80f;
config.rgb_liveness_threshold = 0.92f;
HiFaceStatus status = hiface_session_face_flow_start_v1(session, &config, now_ms);
```

每帧除检查返回状态外，还要检查 `out_event.kind`：`HIFACE_FLOW_EVENT_ERROR` 时读取 `flow_status`；`HIFACE_FLOW_EVENT_RESULT_AVAILABLE` 时才复制终态。帧调用返回 `OK` 不代表流程也通过。`flags` 中的 `HIFACE_FLOW_RESULT_HAS_FEATURE`、`HIFACE_FLOW_RESULT_HAS_PREVIEW`、`HIFACE_FLOW_RESULT_HAS_LIVENESS`、`HIFACE_FLOW_RESULT_HAS_SIMILARITY` 分别决定对应数据是否可用。

用 `hiface_session_face_flow_copy_frame_v1(session, NULL, 0, &width, &height)` 探测尺寸：有图时返回 `RESOURCE_EXHAUSTED`，按返回的 `width * height * 4` 字节分配后，对同一结果再复制；无图时为 `OK` 且宽高为 0。这种容量探测不是内存分配失败。完成后调用 `hiface_session_face_flow_stop_v1`；取消也使用 stop，不会产生一个“通过”结果。

身份相似度阈值建议设为 0.75–0.85。1:1 验证和按特征查库的 API 允许 0–1，相机连续搜索仅允许 0.75–0.85。使用 C 接口时，若要与上层接口的默认值一致，请显式设置 `verification_threshold` 为 0.80。

独立活体和 1:1 验证分别设置 RGB 静默活体阈值。7 帧去掉最高分和最低分后，其余 5 帧的平均分达到阈值即通过活体检测。1:1 的身份相似度阈值、相机搜索阈值及红外阈值独立设置。C++ 使用 `FlowOptions.rgb_liveness_threshold`，默认 0.88，取值范围 0.80–0.99。

流程结束时用 `hiface_session_face_flow_copy_result_v1` 读取 `outcome`，按 `flags` 检查分数或附带结果是否有效。独立红外活体先通过 `hiface_windows_session_load_model_v1` 加载红外模型，再调用 `hiface_session_evaluate_infrared_liveness_v1`。传入真实 GRAY8 红外帧、图中人脸框及按设备标定的阈值（建议 0.80–0.99，初始值 0.90，API 实际允许大于 0 且不超过 1）。阈值必填。

### 人脸库与搜索

入库或搜索需要“特征与比对”和“人脸搜索与特征入库”两项授权。图片搜索与相机搜索的要求相同。若无需活体，请设置 `need_liveness=0`，C++ 接口设置 `SearchOptions.liveness=false`。开启 RGB 静默检测还需 RGB 活体授权。

用 `hiface_search_open_v1` 打开人脸库，调用 `hiface_search_upsert_v1` 每批保存 1–1,000 条。相同 Face ID 会更新特征、时间、分组和标签。保存时分组或标签为 `NULL`，对应字段写入空串。同批出现重复 ID 时，这四项取最后一条记录的值，与时间戳大小无关。所有输入都须有效，校验或写入失败时整批回滚，此前已提交的批次保留。

每个不同的 Face ID 占一条记录。批量导入前，请查看 SDK 返回的 `maximum_gallery_entries`，确认当前单库上限。已有库超过默认上限时，仍可搜索和更新已有 ID。显式指定的配额同时限制搜索和特征写入。

新增后超出默认上限或 SDK 绝对上限时返回 `HIFACE_STATUS_GALLERY_FULL`。在 SDK 绝对上限以内超出显式配额时返回 `HIFACE_STATUS_RESOURCE_EXHAUSTED`。两种情况均整批回滚。

分页 `offset` 从 0 开始，`limit` 为 1–1,000。普通列表和特征列表按 ID 排序，recent 列表只返回元数据，按更新时间倒序排列。C++ 接入示例中的 `Database::list` 在 `features` 和 `recent` 同时为 `true` 时抛出 `std::invalid_argument`。

`update_time_ms` 以 Unix 毫秒计，0 使用当前时间，负数无效。

`hiface_search_delete_features_v1` 每批删除 1–1,000 个非空 ID，重复或不存在的 ID 不多计。`hiface_search_delete_by_group_v1` 按非空组名精确匹配，`hiface_search_clear_all_v1` 清空当前人脸库并保留连接。三种操作分别原子提交，成功时通过 `out_deleted` 输出实际删除条数。

请求特征时，C 采集接口输出浮点特征，存库前用 `hiface_feature_encode_text_v1` 转成 SDK 文本；文本缓冲容量用 `HIFACE_FEATURE_TEXT_BUFFER_SIZE`，存储时保留原文本。查库使用浮点数组；已有文本时先用 `hiface_feature_decode_text_v1`，数组长度用 `HIFACE_FACE_FEATURE_DIMENSION`。写入记录的 `feature_space_id` 使用 `HIFACE_FEATURE_SPACE_ID`，不自行拼写其内容。

**人脸记录与筛选**

| 字段 | UTF-8 长度与默认值 | 用途 |
|---|---|---|
| Face ID（`face_id`） | 必填，1–1024 个 UTF-8 字节 | 应用分配的记录 ID，全库唯一，区分大小写。不同分组使用同一 ID 也会更新同一条记录。 |
| `group` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 分组，例如 `building-A`。查询时精确匹配，`NULL` 或空串表示不限分组。 |
| `tag` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 业务标签，例如 `staff`。查询时精确匹配，`NULL` 或空串表示不限标签。 |
| `extra` | 可选，最多 1024 个 UTF-8 字节，新记录默认空串 | 业务文本，可存放工号 `staff-001`、昵称 `小林` 或 JSON 字符串。不参与筛选、相似度计算或排序。 |

四个字段各自最多 **1024 个 UTF-8 字节**，内容不得含 NUL。例如，`中` 占 3 字节，连续 341 个占 1023 字节，342 个占 1026 字节。超限会导致保存失败，SDK 不会自动截短。C 字符串末尾的 NUL 不计入长度。传入前请检查内容中的 NUL，避免提前结束字符串。

同时指定分组和标签时，两项都必须匹配。均不指定时搜索全库。

**保存、修改和读取 `extra`**

要同时保存工号和昵称，可将它们序列化为一个 JSON 字符串，例如 `{"staffId":"staff-001","nickname":"小林"}`（43 个 UTF-8 字节）。1024 字节的上限适用于整个字符串，包括键名、引号、标点和空格。对于不含内嵌 NUL 的 UTF-8 字符串，C 语言可用 `strlen(extra)` 计算字节数，C++ 的 `std::string` 可用 `size()`。

SDK 按普通文本读写 `extra`。只修改昵称时，应用需先解析原值，再写回修改后的完整 JSON 字符串。

`hiface_search_upsert_v1` 省略 `extra`。要写入该字段，调用 `hiface_search_upsert_with_extra_v1`，按记录顺序传入含 `count` 个元素的 `extras` 数组。

`extras` 数组为 `NULL` 或对应元素为 `NULL` 时，新记录写入空串，已有记录保留原值。传 `""` 清空。同批重复 ID 的 `extra` 以最后一次显式传入的字符串为准，包括空串。

调用 `hiface_search_update_metadata_with_extra_v1` 时，`group`、`tag`、`extra` 至少一项非 `NULL`。`NULL` 保留对应字段，`""` 清空。下面只修改已有记录的 `extra`，并使用当前时间。特征、分组和标签保持不变。

```c
HiFaceStatus status = hiface_search_update_metadata_with_extra_v1(
    database, "face-001", NULL, NULL, "staff-001", 0);
```

检查 `status` 是否为 `HIFACE_STATUS_OK`。

按 ID 获取、分页列表和按特征搜索的结果均可用 `hiface_search_results_get_with_extra_v1` 读取。成功时 `*out_extra` 指向结果持有的文本，无值时为空串。需要留存时，在 `hiface_search_results_destroy_v1` 前复制。相机实时结果不含 `extra`，可按命中的 Face ID 调用 `hiface_search_get_v1` 查询当前记录。

Windows C++ 的 `Database::save` 使用 `Person::extra`。`std::nullopt` 表示省略，`""` 表示清空。仅修改该字段可调用 `database.updateExtra("face-001", "staff-001")`。从 `get` 和 `list` 读取 `person.extra`，从搜索命中读取 `match.entry.extra`。

**按已有特征查库（`hiface_search_query_v1`）**

| 参数 | 范围与建议值 | 用途 |
|---|---|---|
| `top_k` | 必填，1–100，建议从 1 开始 | 最多返回的匹配数。 |
| `threshold` | 必填；建议 0.75–0.85，推荐 0.80 | 按已有特征查库的相似度下限。返回达到门槛的记录，无匹配为成功空结果；相机连续搜索使用下表的范围。 |

以 `hiface_session_search_start_v1` 启动连续搜索。使用同一单调时钟，逐帧执行 prepare → resolve → complete → read → destroy。

| `HiFaceSearchCameraConfigV1` 参数 | 范围与建议值 | 用途 |
|---|---|---|
| `multi_face` | 0 或 1，推荐 0 | 0 为单人搜索，只处理最大人脸；1 为多人搜索，按 `max_faces` 限制处理人数。 |
| `need_liveness` | 0 或 1，单人推荐 1 | 1 开启 RGB 静默活体，0 关闭；多人搜索必须为 0。 |
| `rgb_liveness_threshold` | 0.80–0.99，0 表示默认 0.88 | 只影响单人 RGB 活体搜索，分数等于阈值时通过。设置此值不会开启活体。 |
| `return_frame_jpeg` | 默认 `0` | 设为 `1` 时才请求本轮结果帧 JPEG。关闭时跳过结果图缩放和编码，检测框仍按原图坐标返回。 |
| `quality` | 默认 `0` | 仅 1:N 可选。M:N 设置质量项会报参数错误。 |
| `threshold` | 必填，0.75–0.85（含端点），推荐 0.80 | 相机连续搜索的身份匹配门槛；相似度大于等于该值才算身份匹配，活体仍须单独通过。 |
| `max_faces` | 1–5，多人可从 3 开始 | 多人模式每帧处理上限。单人仅处理最大脸。 |
| `interval_ms` | 100–6,000 ms，默认 100 ms | 仅匹配成功后等待，期间继续检测人脸。低于 100（含 0）按 100 处理，高于 6,000 按 6,000 处理。 |
| `timeout_ms` | 1,000–15,000 ms，默认 3,000 ms | 从首次选中人脸开始计算的单轮时限。低于 1,000（含 0）按 1,000 处理，高于 15,000 按 15,000 处理。 |

**单人搜索质量**

仅 1:N 支持质量测量。M:N 的 `quality` 必须为 0。`HIFACE_SEARCH_QUALITY_*` 与录入表中的五项一一对应，读取时使用相同的 `has_*` 标志。仅对已评分帧和有脸的本轮结果按需测量。纯检测预览和成功间隔内不测量。返回质量无需开启 JPEG，也不影响匹配和活体阈值。

睁眼分数根据眼部几何比例估算。左右眼和头姿在同一帧共用一次模型推理，两项都关闭时跳过该模型。

```cpp
hiface::SearchOptions options;
options.quality = HIFACE_SEARCH_QUALITY_DETECTION_CONFIDENCE |
                  HIFACE_SEARCH_QUALITY_EYE_OPEN_SCORE |
                  HIFACE_SEARCH_QUALITY_HEAD_POSE |
                  HIFACE_SEARCH_QUALITY_SHARPNESS |
                  HIFACE_SEARCH_QUALITY_BRIGHTNESS;
client.configureSearch(options);
```

C 接口在 `HiFaceSearchCameraConfigV1.quality` 组合相同的标志位。检查 `face_count` 和各项 `has_*`，左右眼独立判断。使用 C 接口请求眼睛或头姿前，加载 `HIFACE_MODEL_LANDMARKS`。

在 `client.process(frame)` 返回的 `hiface::FrameUpdate update` 上读取本轮结果。

```cpp
if (update.end_reason != HIFACE_SEARCH_END_NONE && !update.faces.empty()) {
    const auto& q = update.faces.front().quality;
    std::optional<float> left, right;
    if (q.has_left_eye) left = q.left_eye_open_score;
    if (q.has_right_eye) right = q.right_eye_open_score;
}
```

**超时返回哪一帧**

人脸库中有候选记录且不在成功间隔内时，从首次选中人脸开始计时。等待人脸出现不占用时限，未匹配重试不重新计时。轮内检测到整帧无人脸时，本轮直接结束。

超时优先保留截止前完成的匹配。没有达标项时，`HIFACE_SEARCH_END_TIMEOUT` 返回本轮最高有效相似度所在的整帧，同分取较新帧。没有有效分数时返回超时当帧。请按 `frame_id` 关联人脸框、分数和可选 JPEG。M:N 保留所选帧内的全部选中人脸。C 接口可在 resolve 前读取批次获取当前预览。

有效相似度要求在截止前完成查库，启用活体时还须通过同帧活体检查。实测 0 分也参与比较。

例如阈值为 0.80，本轮只有 0.76 和 0.71 两个有效分数，超时返回 0.76 所在帧，身份 ID 为空。若请求了质量，测量值也来自该帧。

**如何判断一次新的匹配**

先检查本轮结束原因。只有 `HIFACE_SEARCH_END_MATCH_FOUND` 和 `HIFACE_SEARCH_END_TIMEOUT` 可能包含有效匹配。再逐脸检查 `threshold_passed`，仅使用达标人脸的身份。只有 `HIFACE_SEARCH_END_MATCH_FOUND` 会启动成功间隔。

C++ 的 `FrameUpdate::matched` 只对应搜索的 `HIFACE_SEARCH_END_MATCH_FOUND`。为保留超时前完成的匹配，请同时检查 `update.end_reason` 和各脸的 `threshold_passed`。

例如将 `interval_ms` 设为 `5000`。命中后继续送帧，间隔内仍检测人脸。收到 `HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL` 时，本帧没有新的查库结果，请勿重复签到或放行。间隔结束后，SDK 在下一张符合条件的帧上重新搜索。

prepare 成功且返回非空 batch 后，才继续 resolve、complete、read；任一步失败仍销毁已创建的 batch。`end_reason == HIFACE_SEARCH_END_NONE` 表示本轮未结束，不能凭当前分数放行。`image_width` / `image_height` 是检测图尺寸，JPEG 回调中的宽高是输出图片尺寸，绘框时须换算。

`detected_count` 是选取目标前检测到的人脸总数，`face_count` 是返回的框数。C++ 示例分别通过 `FrameUpdate::detected_count` 和 `faces.size()` 读取这两个值。Demo 在同一张人脸移动时最多保留 1 秒已确认的评分。检测人数超过返回框数，或前后帧的框无法唯一对应时，停止沿用旧评分。业务确认身份时只使用新的 SDK 结果。

开启活体后，人脸框宽或高超过旋转后画面对应边长的 70% 时提示后退，等待新帧。关闭活体的 1:N 和 M:N 搜索沿用原尺寸规则。 Windows C++ 使用 `SearchOptions.rgb_liveness_threshold` 和 `SearchOptions.return_frame_jpeg`。

先读 `end_reason`，再按 `has_similarity` 和 `has_liveness_score` 读取分数。活体拒绝直接结束本轮，保留活体分数，不提取特征、不查库、不返回身份或相似度。若已请求，仍可能返回同帧质量和整帧图。设置 `return_frame_jpeg=1` 后，在释放批次或送入下一帧前调用 `hiface_session_search_copy_jpeg_v1`，在回调内复制图像数据。

人脸特征应原样保存。更换不兼容的模型时，从原照片重新提取特征并导入。应用负责取得用户同意，以及保护和删除照片与特征。

从索引 0 开始顺序调用 `hiface_search_results_get_v1`，每次先填 `out_entry.struct_size`。读到末尾时返回 `NOT_FOUND`，空结果在索引 0 就返回该状态。遇到其他错误时丢弃本批已读条目，并保留原始错误码。`hiface_search_results_count_v1` 在读取被拒绝时也返回 0，单凭数量无法区分无匹配和授权失败。

结果中的字符串和特征指针只借用到结果销毁，需保留时先复制；只有 query 的 `score` 有相似度含义。`get` 缺失返回 `NOT_FOUND`，无匹配 query 返回 `OK` 加空结果；`contains` 和 `delete` 用输出值表示是否存在/实际删除。

**打卡后切换流程**

匹配成功只结束一轮搜索。使用 C 接口时，先停止送帧并调用 `hiface_session_search_stop_v1(session)`，再用同一会话启动相机录入、独立活体或 1:1 验证，否则会返回 `HIFACE_STATUS_BUSY`。复制结果后或取消时调用 `hiface_session_face_flow_stop_v1(session)`，再按需重启搜索。

C++ 的 `Client::beginFlow()` 和 `Client::startCameraCapture()` 自动停止搜索。流程完成或调用 `cancelFlow()` 后，若搜索已启用且未暂停，会自动恢复。

## 错误处理与资源释放

C++ 接口抛出 `hiface::Error` 时，可从 `error.status` 读取原始 `HiFaceStatus`。

| 状态 | 处理方式 |
|---|---|
| `HIFACE_STATUS_OK` | 调用成功。业务是否通过由 `outcome` 或 `end_reason` 决定。 |
| `HIFACE_STATUS_FRAME_SKIPPED` | 丢弃本帧，继续送入最新帧。 |
| `HIFACE_STATUS_BUSY` | 先结束冲突的会话流程再重试。初始化遇到该状态时释放未完成的会话，稍后重试。 |
| `HIFACE_STATUS_INVALID_ARGUMENT` | 检查结构体大小、版本、参数和缓冲区。 |
| `HIFACE_STATUS_RESOURCE_EXHAUSTED` | 减少并发任务并检查内存、磁盘和容量，处理后再重试。 |
| `HIFACE_STATUS_DATABASE_ERROR` | 检查人脸库路径、权限及存储状态；保留原数据，避免自动删库。 |
| `HIFACE_STATUS_INTERNAL_ERROR` | 停止本次请求，记录 SDK 版本及错误码并联系支持。 |
| `HIFACE_STATUS_MODEL_LOAD_FAILED` | 检查模型加载报告及所需能力的初始化结果。 |
| `HIFACE_ERROR_DEVICE_CLOCK_INVALID` (1608) | 核对并校准设备时间。 |

在工作线程串行调用同一个会话。关闭前等待在途调用结束，并在结果销毁前复制需要保留的数据。用对应的 SDK 函数销毁搜索结果、批次和会话，关闭数据库。缺少 DLL 或遇到 `0xc000007b` 时，检查程序架构和 x64 DLL 是否齐全。

| 资源 | 对应释放入口 |
|---|---|
| `HiFaceSearchResultsHandle` | `hiface_search_results_destroy_v1` |
| `HiFaceSearchBatchHandle` | `hiface_search_batch_destroy_v1` |
| `HiFaceSearchDatabaseHandle` | `hiface_search_close_v1` |
| `HiFaceSessionHandle` | `hiface_session_destroy_v1` |

SDK 创建的句柄不可用 `free/delete` 释放。JPEG 回调的字节只在回调期间有效，返回前复制；回调不得抛出 C++ 异常或销毁正在借用的 session/batch。

当前模型不支持 12 周岁以下儿童人脸识别，不能用于金融场景。分发时保留许可及附带声明。
