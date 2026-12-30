[English](SDK.md) | **简体中文**

# HiFace Android SDK API 指南

## 快速开始

使用 Android 6.0 / API 23 或更高版本的 ARM64 或 ARMv7 设备。

当前接入示例版本为 `0.8.80`。将随包提供的 `maven-repository` 加入项目的 Gradle 仓库配置，保留 `google()` 和 `mavenCentral()` 下载依赖。通过 Maven Central 获取 HiFace 前请确认同版本已上架。在应用模块添加：

```kotlin
dependencies {
    implementation("io.github.facesdkpro:hiface-android:0.8.80")
}
android {
    androidResources { noCompress += "bphfm" }
}
```

保留 [SDK 许可](../LICENSE) 和 AAR 自带的 R8 规则。在 Java 应用中用下面的类替换启动 Activity，包名与 Manifest 一致。在支持的设备运行，空白图应显示 `IMAGE_NO_FACE`，无需相机权限。

```java
package com.example.hiface;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.os.Bundle;
import android.widget.TextView;
import com.hiface.sdk.HiFaceSdk;

public final class MainActivity extends Activity {
    private HiFaceSdk sdk;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        TextView output = new TextView(this);
        setContentView(output);

        sdk = HiFaceSdk.builder(this).build();
        Bitmap image = Bitmap.createBitmap(256, 256, Bitmap.Config.ARGB_8888);
        image.eraseColor(Color.BLACK);
        sdk.capture().extractFeature(image, result -> output.setText(result.isSuccess()
                ? "Feature extracted"
                : result.requireError().getCode().name()));
        image.recycle();
    }

    @Override
    protected void onDestroy() {
        sdk.close();
        super.onDestroy();
    }
}
```

创建 SDK 后会在后台初始化；静态图片请求会等待就绪，相机初始化期间返回 `NOT_READY` 时释放当前帧并继续送入新帧。SDK 不打开相机，也不申请宿主的相机权限。

## API 参考

```text
HiFaceSdk
├── builder(Context)
├── processFrame(Yuv420Frame)
├── processFrame(Yuv420Frame, FaceDetectionConfig)
├── processFrame(RgbIrFrame)
├── capture()
├── liveness()
├── verification()
├── search()
├── openSearchDatabase(Context)
└── close()
```

### 人脸检测

调用 `sdk.processFrame(frame, config)`。成功返回人脸框、置信度和关键点，无人脸时返回空列表。坐标以旋转后、未镜像的画面为准。

| `FaceDetectionConfig` 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `maxFaces` | 1–10，默认 1 | 限制返回的人脸数。 |
| `detailedLandmarks` | 布尔值，默认关闭 | 开启后附带详细轮廓和头部角度。 |

相机分析帧要求偶数宽高，长边不超过 1920、短边不超过 1080，旋转为 0°、90°、180° 或 270°。
提供 `Yuv420Frame` 的实际平面步长、色彩范围和矩阵及旋转角度。同步调用返回前保持缓冲区有效。连续搜索时从搜索监听器读取身份与分数。

`Yuv420Frame` 的三平面均须为直接 `ByteBuffer`，步长按相机平面填写。`range` 选择 `VIDEO` 或 `FULL`，`matrix` 选择 `BT601` 或 `BT709`，均以采集元数据为准。串行送帧，预览镜像由应用处理。开启详细关键点后，`getMesh()` 与 `getHeadPose()` 仍须分别判空，头部角度单位为度。

#### 按需取图

检测结果中的 `getImageWidth()` 和 `getImageHeight()` 是旋转后、未镜像的整帧像素宽高，旋转 90° 或 270° 时宽高互换。结果不保存图片。需要头姿时开启 `detailedLandmarks`。在相机回调内使用 `frame.toBitmap()` 或 `frame.toJpeg(95)` 获取独立的原分辨率整帧图片，JPEG 质量范围为 1–100。转换完成前请保持平面内容和缓冲区位置不变。

实时检测页只在主脸的俯仰角、偏航角和翻滚角的绝对值都小于 20° 时点亮快门。其余情况下快门置灰。按下快门后，Demo 对下一帧调用 `frame.toBitmap()`，不再复核角度。实时预览继续，左下角只显示最新缩略图，照片不写入相册。

```java
AtomicBoolean takePhoto = new AtomicBoolean();
shutter.setOnClickListener(v -> takePhoto.set(true));
cameraPreview.setFrameListener(frame -> {
    if (takePhoto.getAndSet(false)) {
        Bitmap image = frame.toBitmap();
        photo.post(() -> photo.setImageBitmap(image));
    }
    HiFaceResult<FaceDetectionResult> result = sdk.processFrame(frame, config);
    DetectedFace.HeadPose pose = result.isSuccess() && !result.requireValue().getFaces().isEmpty()
            ? result.requireValue().getFaces().get(0).getHeadPose() : null;
    boolean enabled = pose != null && Math.abs(pose.getPitch()) < 20
            && Math.abs(pose.getYaw()) < 20 && Math.abs(pose.getRoll()) < 20;
    shutter.post(() -> shutter.setEnabled(enabled));
});
```

### 人脸录入与照片采集

静态照片的宽高上限均为 2048 像素。任一边超出时，请先等比缩小再传入 SDK。提取特征要求缩放后的人脸宽高均至少为 100 像素。

| 接口 | 返回结果 |
|---|---|
| `capture().extractFeature(bitmap, callback)` | 提取最大人脸的特征，无人脸返回 `IMAGE_NO_FACE`，人脸宽或高不足 100 像素返回 `IMAGE_FACE_TOO_SMALL`。 |
| `capture().fromBitmap(bitmap, includeFeature, callback)` | 返回最大人脸的对齐图 `getAlignedFace()`。只取图时 `getFeature()` 为 `null`。 |
| `capture().facesFromBitmap(bitmap, includeFeature, callback)` | 返回最多 10 张脸的位置及各自的采集结果。没有人脸时成功返回空列表，小脸只影响对应条目。 |
| `sdk.capture().captureImage(bitmap, config, callback)` | 图片录入，选取面积最大的有效人脸，返回 `FaceCaptureResult`。 |
| `sdk.capture().startCameraCapture(config, listener)` | 相机引导录入，持续提交帧，成功后通过回调取得结果。 |

人脸库和 1:1 基准录入共用 `FaceCaptureConfig.builder().build()`。默认 `BOTH` 同时返回 333×333 对齐图和人脸特征编码。`ALIGNED_ONLY` 只取图，无需特征模型。`FEATURE_ONLY` 只取特征，不返回对齐图或相机整帧 JPEG。批量只取特征可用 `FaceCaptureConfig.builder().output(FaceCaptureOutput.FEATURE_ONLY).build()`。

`minSharpness` 指定录入人脸所需的最低清晰度分数。**当人脸清晰度分数低于设定值时，SDK 会过滤该照片，不予录入。** 分数等于或高于设定值时，通过清晰度检查。

默认值为 `2`，取值范围为 `[0, 6]`，支持小数。阈值越高，对照片清晰度的要求越严格。设为 `0` 时关闭清晰度过滤，其他录入条件不变。

自定义阈值示例为 `FaceCaptureConfig.builder().minSharpness(2.5f).build()`。

`maxPoseAngle` 仅用于相机引导录入。默认值为 `18`，俯仰、左右转头、歪头三个角度都须在 ±18° 内，包含边界。传入有限数，单位为度。小于 15 按 15 处理，大于 30 按 30 处理，区间内保留小数。传 `0` 会采用 ±15°。单张图片和批量导入忽略该参数。

以下配置允许三轴分别偏转至 ±20.5°。

```java
FaceCaptureConfig config = FaceCaptureConfig.builder()
    .output(FaceCaptureOutput.BOTH)
    .minSharpness(2.0f)
    .maxPoseAngle(20.5f)
    .quality(FaceCaptureQualityConfig.builder()
        .detectionConfidence(true).eyeOpenScore(true).headPose(true)
        .sharpness(true).brightness(true).build())
    .build();
sdk.capture().startCameraCapture(config, listener);
```

**录入和 1:N 搜索的质量字段**

在 `FaceCaptureResult` 上调用 `getX()`、`getY()`、`getWidth()` 和 `getHeight()` 读取目标框。`FaceCaptureResult.getQuality()` 返回 `FaceCaptureQuality`，`FaceSearchFace.getQuality()` 返回 `FaceSearchQuality`。

| 配置开关 | 在质量对象上读取 | 含义和范围 |
|---|---|---|
| `detectionConfidence` | `getDetectionConfidence()` | 人脸检测置信度，0–1。与身份相似度、活体分数相互独立。 |
| `eyeOpenScore` | `getEyeOpenScore()` → `getLeft()` / `getRight()` | 按本人左右眼分别计分，各 0–1，越高表示睁得越充分。 |
| `headPose` | `getHeadPose()` → `getPitch()` / `getYaw()` / `getRoll()` | 采样帧的俯仰、偏航和翻滚角，单位为度。 |
| `sharpness` | `getSharpness()` | 越高越清晰，分数可超过 6。 |
| `brightness` | `getBrightness()` | 人脸中心区域平均亮度，整数 0–255。 |

五项默认全关，此时质量对象为 `null`。单项未请求或无法测量时，该项为 `null`。左右眼独立判断，实际 0 分仍为 0。

`minSharpness = 2` 时，即使关闭 `sharpness`，分数低于 2 仍会被过滤。设为 0 并开启 `sharpness` 可只取分数。关闭 `headPose` 后相机仍按 `maxPoseAngle` 检查平滑角度，开启时返回抓拍帧实测角度。照片和仅取特征的录入也支持这五项。

评分会降低噪声和运动拖影对清晰度判断的干扰。评分过程不会改变头像或用于提取特征的图像。建议先用默认值 2，在目标设备上用清晰、失焦、运动模糊和暗光样本验证后再调整。

- 图片只检查最大脸，模糊时返回 `IMAGE_FACE_TOO_BLURRY`（1204），不切换到其他人。本地和网络批量导入都应跳过该图、累计模糊数并继续，保留同 ID 的旧记录和头像。
- 普通图片采集、特征提取、搜索、比对和活体沿用原规则。导入已有的人脸特征编码不检查清晰度。

批量录入在工作线程逐张调用 `sdk.capture().captureImageBlocking(bitmap, config)`，返回前保留原图。请求对齐图时，每次调用 `getAlignedFace()` 都会创建独立的 `Bitmap`，使用完后及时释放。

每个 SDK 实例串行处理异步照片请求，最多同时接受 5 个，等待主线程回调的结果也占名额。满额时，新请求通过回调返回 `BUSY`，SDK 不会复制图片。可在上一个请求的回调中提交下一张。

调用照片接口前先处理图像方向。照片接口无需相机权限，无活体判定。

**相机录入的进度与取消**

在 `onProgress` 中读取 `progress.getStage()`。默认要求画面中只有一张合格人脸。尺寸和姿态合格后，SDK 用最近 500 ms 内至少 3 帧的人脸框判断稳定性。样本足够即可判断，无需固定等待 500 ms。

| 阶段 | 界面与送帧处理 |
|---|---|
| `FACE_UNSTABLE` | 样本不足或人脸晃动。提示保持稳定，清除界面倒计时。 |
| `HOLD_STILL` | 人脸稳定，开始显示 700 ms 倒计时并继续送帧。期间失去稳定性会重新计时。 |
| `FACE_TOO_BLURRY` | 本轮抓拍未达阈值。提示“人脸模糊，请保持稳定”，清除倒计时并继续向原请求送帧。SDK 从下一帧重新检查人脸、姿态和稳定性，达标后重新开始完整倒计时。 |

抓拍模糊后，SDK 会在 800 ms 内暂缓“人脸不稳定”和“请保持不动”两类提示。采样和倒计时照常进行。收到其他引导、结果或超时通知时，请立即更新界面。

启用清晰度检查时，每轮仅在倒计时结束后对抓拍帧评分一次。预览和倒计时期间不评分。模糊只触发进度回调，本轮不提取特征、不交付结果。无需再次调用 `startCameraCapture` 或定时重试。收到 `onResult` 后再展示确认界面，确认时直接保存本次结果。

引导录入默认没有超时或次数上限。持续模糊时可提示用户改善光线或检查对焦。用户退出时调用 `request.cancel()`，相机资源由应用释放。

相机录入回调的 `FaceCaptureResult` 同时提供 `getFrameJpeg()`、`getFrameWidth()` 和 `getFrameHeight()`。
JPEG 是与 333×333 对齐图同一结束帧的完整画面，质量 95、等比缩小且宽高均不超过 720；每次读取返回独立副本。
仅取特征、静态图片入口、无有效帧或编码失败时 JPEG 为 `null`，宽高为 0；有效特征与对齐图仍可使用。SDK 不落盘或缓存历史画面。

```java
FaceRequest request = sdk.capture().startCameraCapture(FaceCaptureConfig.builder().build(), new FaceCaptureListener() {
    @Override
    public void onProgress(@NonNull FaceFlowProgress progress) {
        if (progress.getStage() == FaceFlowStage.FACE_TOO_BLURRY) {
            // 提示人脸模糊，清除界面倒计时。保持当前请求和送帧。
            return;
        }
        // 仅在 HOLD_STILL 阶段显示倒计时。
    }
    @Override
    public void onResult(@NonNull FaceCaptureResult capture) {
        // 用户确认后保存 capture.getFeature()。
    }
    @Override
    public void onError(@NonNull HiFaceError error) {
        // 处理技术错误。
    }
});
```

### 活体与 1:1 验证

静态比对和相机 1:1 均需要“特征与比对”授权。开启静默检测或配置任一动作都需要 RGB 活体授权。独立活体会在所选动作完成后执行静默检测。1:1 验证由静默活体开关决定是否执行此步骤。

分别使用 `liveness().startCameraLiveness(config, listener)` 和 `verification().startCameraVerification(config, listener)` 启动流程，再持续送入相机帧。已有两份特征时，`verification().compare(left, right)` 返回 0–1 的相似度。相似度仅反映特征接近程度。

| 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `referenceFeature` | 1:1 验证必填 | 传入已录入的人脸特征。 |
| `threshold` | 建议 0.75–0.85，默认 0.80 | 1:1 相似度门槛。低于门槛时，完成比对的流程返回身份不匹配。 |
| `rgbLivenessThreshold` | 0.80–0.99，默认 0.88 | 独立活体和开启静默活体的 1:1 使用。分数等于阈值时通过。设置此值不会开启活体。 |
| `actions` | 0–4 步，默认空 | 活体接口空动作时执行静默活体。 |
| `enableSilentLiveness` | 布尔值，1:1 验证默认关闭 | 开启后还要求静默活体通过。 |
| `allowMultipleFaces` | 布尔值，默认关闭 | 控制流程是否允许画面中出现多人。 |
| `actionTimeoutMillis` | 2,000–30,000 ms，默认 3,000 ms | 每步动作时限。 |
| `faceAcquisitionTimeoutMillis` | 1,000–60,000 ms，默认 10,000 ms | 首次取脸时限。 |

`actions` 按列表顺序执行，允许重复，支持 `SHAKE_HEAD`（摇头）、`NOD_HEAD`（点头）、`BLINK`（眨眼）、`MOUTH_OPEN`（张嘴）。1:1 验证在动作为空且 `enableSilentLiveness=false` 时只验证身份，不包含活体。

相似度建议范围为 0.75–0.85，默认配置值为 0.80；1:1 验证和按特征查库的 API 实际允许 0–1，相机连续搜索仅允许 0.75–0.85。

独立活体和 1:1 验证分别设置 RGB 静默活体阈值。7 帧去掉最高分和最低分后，其余 5 帧的平均分达到阈值即通过活体检测。1:1 的身份相似度阈值、相机搜索阈值及红外阈值独立设置。

以下示例将两种流程的活体阈值都设为 0.92，保持 1:1 相似度阈值为 0.80。省略 `rgbLivenessThreshold` 时使用默认值 0.88。

```java
FaceLivenessConfig live = FaceLivenessConfig.builder()
        .rgbLivenessThreshold(0.92f).build();
FaceVerificationConfig combined = FaceVerificationConfig.builder()
        .referenceFeature(referenceFeature).threshold(0.80f)
        .enableSilentLiveness(true).rgbLivenessThreshold(0.92f).build();
```

活体和验证的 `onResult` 会交付通过或拒绝的结果，先读 `getOutcome()`。只有本轮执行了对应步骤才会返回相似度或活体分数。独立近红外活体使用 `liveness().evaluateInfrared(frame, threshold)`，传入真实 GRAY8 红外帧、图中人脸框和按设备标定的阈值（建议 0.80–0.99，初始值 0.90，API 实际允许大于 0 且不超过 1）。阈值必填。

`FaceFlowResult.isPassed()` 才表示通过；`getSimilarity()`、`getLivenessScore()` 未产生时为 `null`，不能当作 0。`getAlignedFace()` 与 `getFrameJpeg()` 都可能为空，图片存在不代表通过。`getFrameWidth()` / `getFrameHeight()` 是 JPEG 的像素尺寸，无图时为 0；画框仍需按原检测图尺寸换算。

```java
FaceFlowListener listener = new FaceFlowListener() {
    @Override
    public void onProgress(@NonNull FaceFlowProgress progress) {
        // 更新动作或静默活体引导。
    }
    @Override
    public void onResult(@NonNull FaceFlowResult result) {
        // 先判断 result.isPassed() / result.getOutcome()，再读取附带数据。
    }
    @Override
    public void onError(@NonNull HiFaceError error) {
        // 处理技术错误。
    }
};
sdk.liveness().startCameraLiveness(FaceLivenessConfig.builder().build(), listener);
```

### 人脸库与搜索

入库或搜索需要“特征与比对”和“人脸搜索与特征入库”两项授权。图片搜索与相机搜索的要求相同。若无需活体，请用 `needLiveness(false)` 并省略 `infraredLiveness`。开启 RGB 静默检测还需 RGB 活体授权。双路红外搜索另需红外活体授权，无需 RGB 活体授权。

用 `HiFaceSdk.openSearchDatabase(context)` 打开独立人脸库。通过 `saveFeature` 或 `saveFeatures` 按 Face ID 新增或更新，单批可保存 1–1,000 条。用 `search(feature, config)` 按特征查库。`list` / `listRecent` 返回元数据，`listFeatures` 分页读取含特征的记录。由调用方关闭显式打开的人脸库。在工作线程执行人脸库操作。

每个不同的 Face ID 占一条记录。批量导入前，请查看 SDK 返回的 `getMaximumGalleryEntries()`，确认当前单库上限。已有库超过默认上限时，仍可搜索和更新已有 ID。显式指定的配额同时限制搜索和特征写入。

保存相同 Face ID 会更新特征、时间、分组和标签。保存时未提供分组或标签，对应字段写入空串。同批出现重复 ID 时，这四项取最后一条记录的值，与时间戳大小无关。所有输入都须有效，校验或写入失败时整批回滚，此前已提交的批次保留。`contains` 成功值为是否存在，`get` 不存在时返回 `NOT_FOUND`，`delete` 成功值为是否实际删除。

`deleteFeatures` 每批删除 1–1,000 个非空 ID，重复或不存在的 ID 不多计。`deleteByGroup` 按非空组名精确匹配，`clearAll()` 清空当前人脸库并保留连接。三种操作分别原子提交，成功时返回实际删除条数。

分页的 `offset` 从 0 开始，`limit` 为 1–1,000；`list` / `listFeatures` 按 Face ID 排序，`listRecent` 按更新时间倒序。`updateTimeMillis` 为 Unix 毫秒时间，0 使用当前时间，负数无效。

**人脸记录与筛选**

| 字段 | UTF-8 长度与默认值 | 用途 |
|---|---|---|
| Face ID（`faceId`） | 必填，1–1024 个 UTF-8 字节 | 应用分配的记录 ID，全库唯一，区分大小写。不同分组使用同一 ID 也会更新同一条记录。 |
| `group` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 分组，例如 `building-A`。查询时精确匹配，`null` 或空串表示不限分组。 |
| `tag` | 可选，最多 1024 个 UTF-8 字节，默认空串 | 业务标签，例如 `staff`。查询时精确匹配，`null` 或空串表示不限标签。 |
| `extra` | 可选，最多 1024 个 UTF-8 字节，新记录默认空串 | 业务文本，可存放工号 `staff-001`、昵称 `小林` 或 JSON 字符串。不参与筛选、相似度计算或排序。 |

四个字段各自最多 **1024 个 UTF-8 字节**，内容不得含 NUL。例如，`中` 占 3 字节，连续 341 个占 1023 字节，342 个占 1026 字节。超限会导致保存失败，SDK 不会自动截短。

同时指定分组和标签时，两项都必须匹配。均不指定时搜索全库。

**保存、修改和读取 `extra`**

要同时保存工号和昵称，可将它们序列化为一个 JSON 字符串，例如 `{"staffId":"staff-001","nickname":"小林"}`（43 个 UTF-8 字节）。1024 字节的上限适用于整个字符串，包括键名、引号、标点和空格。Java 用 `extra.getBytes(StandardCharsets.UTF_8).length` 计算字节数。

SDK 按普通文本读写 `extra`。只修改昵称时，应用需先解析原值，再写回修改后的完整 JSON 字符串。

`saveFeature` 的第 6 个参数是 `extra`。批量 `saveFeatures` 使用 `FaceSearchFeatureEntry`，构造时第 6 个参数是 `featureSpaceId`，第 7 个才是 `extra`。

省略 `extra` 或传 `null` 时，新记录写入空串，已有记录保留原值。传 `""` 清空。同批重复 ID 的 `extra` 以最后一次显式传入的字符串为准，包括空串。

`updateMetadata` 至少指定 `group`、`tag`、`extra` 之一。`null` 保留对应字段，`""` 清空。下面只修改已有记录的 `extra`，并使用当前时间。特征、分组和标签保持不变。

```java
HiFaceResult<Boolean> updated =
        database.updateMetadata("face-001", null, null, 0L, "staff-001");
```

检查 `updated.isSuccess()` 确认写入成功。

`get`、`list`、`listRecent` 和 `listFeatures` 返回的记录可调用 `getExtra()`。按特征搜索命中后用 `match.getEntry().getExtra()`。相机实时结果不含 `extra`，可按命中的 Face ID 查询当前记录。

**按已有特征查库（`FaceSearchConfig`）**

| 参数 | 范围与默认值 | 用途 |
|---|---|---|
| `topK` | 1–100，默认 1 | 最多返回的匹配数。 |
| `threshold` | 建议 0.75–0.85，默认 0.80 | 仅用于按已有特征查库。返回相似度达到门槛的记录，无匹配时返回空列表；相机连续搜索使用下表的范围。 |

连续搜索使用 `search().startCameraSearch(config, listener)`，它自行管理人脸库连接。

| 连续搜索参数 | 范围与默认值 | 用途 |
|---|---|---|
| `mode` | `SINGLE_FACE` / `MULTI_FACE`，默认 `SINGLE_FACE` | 单人模式只处理最大人脸；多人模式按 `maxFacesPerFrame` 限制处理人数。 |
| `needLiveness` | `true` / `false`；单人默认 `true`，多人默认 `false` | 是否开启 RGB 静默活体；多人模式不能设为 `true`。双目 IR 搜索自动关闭 RGB 活体。 |
| `rgbLivenessThreshold` | 0.80–0.99，默认 0.88 | 只影响单人 RGB 活体搜索，分数等于阈值时通过。设置此值不会开启活体。 |
| `returnFrameJpeg` | 默认 `false` | 设为 `true` 时才请求本轮结果帧 JPEG。关闭时跳过结果图缩放和编码，检测框仍按原图坐标返回。 |
| `quality` | 默认 `null` | 仅 1:N 可选。M:N 设置质量项会报参数错误。 |
| `threshold` | 0.75–0.85（含端点），默认 0.80 | 相机连续搜索的身份匹配门槛；相似度大于等于该值才算身份匹配，活体仍须单独通过。 |
| `searchIntervalMillis` | 100–6,000 ms，默认 100 ms | 仅匹配成功后等待，期间继续检测人脸。低于 100（含 0）按 100 处理，高于 6,000 按 6,000 处理。 |
| `searchTimeoutMillis` | 1,000–15,000 ms，默认 3,000 ms | 从首次选中人脸开始计算的单轮时限。低于 1,000（含 0）按 1,000 处理，高于 15,000 按 15,000 处理。 |
| `maxFacesPerFrame` | 1–5，默认 3 | 多人模式处理上限。单人模式仅处理最大脸。 |

**单人搜索质量**

仅 1:N 可传入 `quality`。M:N 必须省略该配置，即使五项都关闭。字段和单位见录入部分的质量表。仅对已评分帧和有脸的本轮结果按需测量。纯检测预览和成功间隔内不测量。返回质量无需开启 JPEG，也不影响匹配和活体阈值。

睁眼分数根据眼部几何比例估算。左右眼和头姿在同一帧共用一次模型推理，两项都关闭时跳过该模型。

```java
FaceSearchSessionConfig config = FaceSearchSessionConfig.builder()
    .mode(FaceSearchMode.SINGLE_FACE)
    .threshold(0.80f)
    .needLiveness(true)
    .returnFrameJpeg(true)
    .quality(FaceSearchQualityConfig.builder()
        .detectionConfidence(true)
        .eyeOpenScore(true)
        .headPose(true)
        .sharpness(true)
        .brightness(true)
        .build())
    .build();
```

未开启质量时 `face.getQuality()` 返回 `null`。单项未请求或无法测量时对应值为 `null`，左右眼可独立缺测。

在 `onResult` 中从 `FaceSearchResult` 读取左右眼。只使用结果帧的数据，避免混入最新 `onFrame` 的测量值。

```java
for (FaceSearchFace face : result.getFrame().getFaces()) {
    FaceSearchQuality q = face.getQuality();
    if (q == null) continue;
    FaceSearchQuality.EyeOpenScore eyes = q.getEyeOpenScore();
    Float left = eyes == null ? null : eyes.getLeft();
    Float right = eyes == null ? null : eyes.getRight();
}
```

**超时返回哪一帧**

人脸库中有候选记录且不在成功间隔内时，从首次选中人脸开始计时。等待人脸出现不占用时限，未匹配重试不重新计时。轮内检测到整帧无人脸时，本轮直接结束。

`TIMEOUT` 优先保留截止前完成的有效匹配。没有达标项时，返回本轮最高有效相似度所在的整帧。同分取较新帧，没有有效分数时返回超时当帧。多人模式保留同一帧的所有选中人脸。结果可能早于当前预览，请按 `getFrame().getFrameId()` 关联人脸框、分数和可选 JPEG。

有效相似度要求在截止前完成查库，启用活体时还须通过同帧活体检查。实测 0 分也参与比较。

例如阈值为 0.80，本轮只有 0.76 和 0.71 两个有效分数，超时返回 0.76 所在帧，身份 ID 为空。若请求了质量，测量值也来自该帧。

**如何判断一次新的匹配**

先检查本轮结束原因。只有 `FaceSearchResult.EndReason.MATCH_FOUND` 和 `FaceSearchResult.EndReason.TIMEOUT` 可能包含有效匹配。再逐脸检查 `isThresholdPassed()`，仅使用达标人脸的身份。只有 `FaceSearchResult.EndReason.MATCH_FOUND` 会启动成功间隔。

例如将 `searchIntervalMillis` 设为 `5000`。命中后继续送帧，间隔内仍检测人脸。收到 `FaceSearchProgress.Stage.SUCCESS_INTERVAL` 时，本帧没有新的查库结果，请勿重复签到或放行。间隔结束后，SDK 在下一张符合条件的帧上重新搜索。RGB 与 RGB/IR 双目搜索使用同一规则。

`startCameraSearch` 立即返回 `FaceSearchSession`，准备期间继续送帧。`setConfig()` 替换配置并作废旧结果。`onFrame` 用于显示，业务读取 `onResult`。开库或准备失败时，修复后可用 `resume()` 重试。因 SDK 关闭或流程冲突被拒绝的会话须重新创建。

开启活体后，人脸框宽或高超过旋转后画面对应边长的 70% 时提示后退，等待新帧。关闭活体的 1:N 和 M:N 搜索沿用原尺寸规则。

先看 `getEndReason()`。`SPOOF_DETECTED` 表示活体未通过。本轮直接结束，保留活体分数，不提取特征、不查库，也不返回身份或相似度。`getFrameId()` 标识同一次采样。`getFrameJpeg()` 是可选的结束帧整图，绘制人脸框时按原始帧尺寸换算。

**打卡后切换流程**

`onResult` 只表示本轮搜索结束，`pause()` 仍占用相机流程。同一 SDK 实例切换到相机录入、独立活体或 1:1 验证前，先停止送帧并调用 `faceSearchSession.close()`，否则新请求会报 `BUSY`（1401）。新流程结束或取消后，用 `startCameraSearch` 新建会话。

### RGB/IR 双目搜索

双目页在 RGB 预览上沿用普通人脸搜索的框样式，显示框左右各加宽 10%。灰框表示待判定，红框表示未匹配或活体拒绝。只有同一帧对确认身份且 IR 活体通过时才显示绿框和身份。框上显示 Face ID 前 8 个字符、相似度和 `getInfrared().getRealScore()` 返回的 IR 活体分数。点底部结果可查看完整 ID。

双目搜索匹配成功后默认间隔 100 毫秒，重置后恢复为 100 毫秒。小于 100 毫秒按 100 毫秒处理，大于 6000 毫秒按 6000 毫秒处理。

在 `SUCCESS_INTERVAL` 期间，若画面中持续只有一张位置相近的人脸，绿框和标签随新坐标移动，从匹配时算起最多保留 500 ms。相邻检测间隔超过 300 ms、位置突变、人脸消失、出现多人或 IR 校验失败时，立即清除框上的旧匹配。底部结果每 500 ms 最多刷新一次同一人的重复评分，身份或判定变化立即更新，距上次完成识别满 1.5 秒后过期。保留内容仅供显示，业务判断须使用 SDK 当前结果。

仅支持单人搜索。设置 `infraredLiveness` 后自动关闭默认 RGB 活体；不要同时设置 `needLiveness(true)`，否则 `build()` 拒绝配置。下面的 `calibratedRgbToIr` 必须来自实际双相机标定，不能把示例单位矩阵直接用于不同相机。

```java
InfraredSearchConfig infrared = new InfraredSearchConfig(
        0.90f, calibratedRgbToIr, 0.50f, 20, 50, 200);
FaceSearchSessionConfig config = FaceSearchSessionConfig.builder()
        .mode(FaceSearchMode.SINGLE_FACE)
        .infraredLiveness(infrared)
        .threshold(0.80f)
        .build();
// Pass config to sdk.search().startCameraSearch(config, listener).
// Feed each paired RGB/IR sample with sdk.processFrame(pair).
```

以下参数均必填，无默认值。

| 参数 | 范围 | 用途 |
|---|---|---|
| `realThreshold` | 必填；建议 0.80–0.99，初始值 0.90；实际允许 (0,1] | IR 活体门槛，按设备标定。 |
| `normalizedRgbToIr` | 9 个有限数值 | 行优先、非奇异 3×3 矩阵，映射旋转后未镜像的 RGB 到 IR 归一化坐标。 |
| `minimumFaceOverlap` | 大于 0 且不超过 1 | 映射后 RGB 框与 IR 框的交集面积占并集面积的比例门槛。 |
| `minimumFacePixels` | 10–4096 px | IR 人脸最小宽、高。 |
| `maxPairSkewMillis` | 1–200 ms | 两路帧时间戳的最大差值。 |
| `maxFrameAgeMillis` | `maxPairSkewMillis` 至 1,000 ms | 接受帧对时允许的最大帧龄。 |

`RgbIrFrame` 两路时间戳使用 `SystemClock.elapsedRealtime()` 的同一毫秒时钟域；每次打开设备使用新的正数 `sourceId`，同源 `pairId` 和两路序号严格递增。IR 使用真实、正向未镜像的 GRAY8 直接缓冲区；两路像素均保留到 `processFrame(pair)` 返回。无有效 IR 或活体拒绝时不能放行。

人脸特征应原样保存。更换为不兼容的模型时，从原照片重新提取并导入。应用负责取得用户同意，以及保护和删除照片和特征。

查库参数由 `FaceSearchConfig.builder().build()` 提供默认值。

## 错误处理与资源释放

通过 `HiFaceResult.isSuccess()` 判断后，再读取 `requireValue()` 或 `requireError().getCode()`。构建器数值越界会抛出 `IllegalArgumentException`；1:1 配置未设置 `referenceFeature` 时，`build()` 抛出 `IllegalStateException`。SDK 回调异步投递到主线程。页面复用同一个 SDK，退出时调用 `close()`，也可在主线程通过 `builder(...).lifecycleOwner(owner)` 自动关闭。

| 情况 | 处理方式 |
|---|---|
| `NOT_READY` | 模型初始化、运行时正忙或相机跳帧时，丢弃当前帧，继续送入最新帧。 |
| `BUSY` (1401) | 静态任务繁忙时等任务完成。相机流程冲突时，对搜索会话调用 `close()`，对未完成的单次请求调用 `cancel()`。 |
| `INVALID_ARGUMENT` | 检查参数、帧格式与缓冲区。 |
| `DEVICE_CLOCK_INVALID` (1608) | 核对并校准设备时间。 |
| `CLOSED` | 停止向此实例继续提交任务。 |
| `RESOURCE_EXHAUSTED` | 减少并发任务并检查内存、磁盘和容量，处理后再重试。 |
| `DATABASE_ERROR` | 检查人脸库路径、权限及存储状态；保留原数据，避免自动删库。 |
| `INTERNAL_ERROR` | 停止本次请求，记录 SDK 版本及错误码并联系支持。 |

同一 SDK 实例一次只能运行一个相机流程。切换时无需关闭 SDK。相机和预览由应用管理。`onError` 用于技术失败，业务结果读取对应结论。

相机帧缓冲区借用到 `processFrame` 返回，返回后才可交还相机；静态图异步采集在方法返回前完成快照。取消会抑制尚未开始的回调，不补发终态；已开始的回调可能完成，应用仍应核对当前页面或请求标识。绑定 `lifecycleOwner` 后在主线程构建，`close()` 也在主线程调用；Fragment 仅服务当前视图时绑定其 View Lifecycle。

当前模型不支持 12 周岁以下儿童人脸识别，不能用于金融场景。室外人脸搜索使用宽动态范围大于 105 dB 的相机。
