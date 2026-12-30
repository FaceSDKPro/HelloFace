**English** | [简体中文](DEMO.zh-CN.md)

# HiFace Android Demo Guide


See the [SDK API](SDK.md) for integration requirements and API details.

Open **SDK Settings** on the home screen to choose the default front or rear camera, analysis resolution, overlay mirroring and zoom. Changes are saved automatically and take effect when you reopen a camera page. Mirroring corrects overlay coordinates only. Both built-in cameras default to 1.0× zoom. Available values depend on the selected lens. Configure USB cameras separately on the dual-camera page.

`CameraSettingsActivity` displays the options, `CameraSettings` stores them and `CameraPreviewFragment` applies them when the camera opens. Set the match threshold, liveness and post-match interval separately on the Face Search page.

During the interval, the Demo shows “Search successful” without a countdown. The box turns gray when the previous score expires. When the face leaves the frame, the Demo clears the identity and score and asks the user to face the camera. Liveness rejection, multiple faces in single-face mode and camera errors take priority.

In **Face Recognition**, **Action liveness** defaults to **Blink** and **Nod** for both 1:1 verification and **Liveness Only**. You can turn it off or select other actions.

Camera verification and standalone liveness use system text-to-speech for face-position and action prompts. The Demo supplies English (`en-US`) and Chinese (`zh-CN`) prompts, and playback depends on a matching voice on the device. Repeated prompt text leaves playback uninterrupted. A new prompt replaces it. The camera guidance stays visible throughout.

## Passive liveness in Face Recognition

In [FaceLivenessActivity](../demo/src/main/java/com/hiface/sdk/demo/liveness/FaceLivenessActivity.java) and [FaceVerificationActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceVerificationActivity.java), each builder sets `.rgbLivenessThreshold(0.88f)` for its own request. The 1:1 switch is `enableSilentLiveness`.

The Demo uses the SDK default of 0.88. You can set any value from 0.80 to 0.99 inclusive in code. Standalone liveness always runs the passive check. For 1:1, it runs only when enabled. The SDK drops the highest and lowest of seven scores. The average of the other five must meet the threshold. The 1:1 identity score must also meet its own threshold (default 0.80). Face Search has a separate 1:N setting.

The final stage of 1:1 verification lasts up to four seconds by default. Pitch, yaw and roll must each be within ±25° (inclusive) for all seven passive liveness samples. During identity-only comparison, these limits guide prompts only.

The timer starts when the last action is complete. If you disable both action and passive liveness, it starts when the camera locks onto a face. If you disable actions and keep passive liveness on, the timer starts when the face first meets the size, landmark and pose requirements. In this mode, a steady frontal face allows the first sample at 400 ms and the seventh at 1.55 seconds. Changing the score threshold leaves this window unchanged.

## 1:1 reference enrollment

In Face Recognition, select actions and set **Passive liveness** for 1:1 verification. Swipe the enrolled reference portraits and tap a Face ID to verify. **Liveness Only** always runs a passive check. Actions are optional. Verification and liveness return their result to this page without a result dialog. New Face IDs appear first. Updating the portrait for an existing ID keeps its position. Confirmed captures save a private portrait. A placeholder appears when the portrait is unavailable. Choose **Add from Album** to open the system picker directly or **Use Camera** to start guided capture. For a group photo, review the largest face before confirming. Both paths show the same confirmation before saving the reference under the entered Face ID.

[FaceRecognitionActivity](../demo/src/main/java/com/hiface/sdk/demo/recognition/FaceRecognitionActivity.java) opens the picker and invokes SDK photo capture. [CameraFlowActivity](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraFlowActivity.java) checks camera readiness and cancels active requests on stop. Both reference capture paths use [ReferenceConfirmation](../demo/src/main/java/com/hiface/sdk/demo/verification/ReferenceConfirmation.java) to save the feature and attempt to store its aligned portrait.

## Sample code

| Area | Source |
|---|---|
| Home screen | [DemoHomeActivity](../demo/src/main/java/com/hiface/sdk/demo/DemoHomeActivity.java) |
| Camera preview and settings | [CameraPreviewFragment](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraPreviewFragment.java) · [CameraSettingsActivity](../demo/src/main/java/com/hiface/sdk/demo/camera/CameraSettingsActivity.java) |
| Live face detection | [FaceDetectionActivity](../demo/src/main/java/com/hiface/sdk/demo/detection/FaceDetectionActivity.java) |
| Reference enrollment for 1:1 verification | [FaceRecognitionActivity](../demo/src/main/java/com/hiface/sdk/demo/recognition/FaceRecognitionActivity.java) · [FaceEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceEnrollmentActivity.java) |
| 1:1 verification and standalone liveness | [FaceVerificationActivity](../demo/src/main/java/com/hiface/sdk/demo/verification/FaceVerificationActivity.java) · [FaceLivenessActivity](../demo/src/main/java/com/hiface/sdk/demo/liveness/FaceLivenessActivity.java) |
| Photo comparison | [FaceComparisonActivity](../demo/src/main/java/com/hiface/sdk/demo/comparison/FaceComparisonActivity.java) |
| Camera search and enrollment | [FaceSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchActivity.java) · [FaceSearchEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchEnrollmentActivity.java) |
| RGB/IR search and enrollment | [UVCCameraFaceSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/uvc/UVCCameraFaceSearchActivity.java) · [UVCCameraFaceEnrollmentActivity](../demo/src/main/java/com/hiface/sdk/demo/search/uvc/UVCCameraFaceEnrollmentActivity.java) |
| Photo search | [FaceImageSearchActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceImageSearchActivity.java) |
| Face library management | [FaceSearchLibraryActivity](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchLibraryActivity.java) |
| Import and metadata | [FaceSearchStore](../demo/src/main/java/com/hiface/sdk/demo/search/FaceSearchStore.java) |

## Demo data

`features_10000.json` provides 10,000 offline features; `images_200.json` provides 200 online image URLs. They are not included in SDK AARs.

For enrollment, the Demo corrects the orientation of both local and downloaded photos and scales them down only if the longer side exceeds 1080 pixels. It crops the rightmost column or bottom row for odd dimensions to preserve detail. The default `minSharpness = 2` filters out photos with a lower score. Failed downloads are never scored and do not count as blurry photos.

The library menu in `FaceSearchLibraryActivity` calls `importFeatureDemo` for features and `importImageDemo` for online images. The bundled samples omit `extra`. In a custom manifest, each object in `entries` can include an employee ID (`"extra": "staff-001"`) or a nickname (`"extra": "Lin"`).

To import an employee ID and a nickname together, escape the quotes inside the JSON string, as in `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"Lin\"}"`. The decoded `extra` string must fit in 1024 UTF-8 bytes and contain no NUL. This example uses 40 bytes.

In `FaceSearchStore`, `readFeatureEntry` and `readImageEntry` pass this field through when importing features and images, respectively. Omitting `extra` or passing `null` preserves an existing value and defaults to an empty string for new records. Use `""` to clear it. `readExtra` distinguishes `null` from an empty string. `saveBatch` writes the batch with `db.saveFeatures(batch)`. The library page shows only the ID, group and tag. Editing a group or tag preserves `extra`.

For a photo search hit, `FaceImageSearchActivity` builds a label from `match.getEntry().getFaceId()` and `match.getScore()`. To read the business text, call `match.getEntry().getExtra()` at the same point.

Confirming a search enrollment saves the feature and group directly. The form takes only a Face ID and group. Updating an existing ID clears its previous tag and preserves `extra`.

The face library menu offers three actions. All three update records with matching Face IDs.

1. **Import Local Face Photos** lets you select 1–100 photos. The Demo processes them on the device, saves the largest face and its thumbnail, and skips unreadable photos and photos without a face.
2. **Import Face Feature Encodings** imports 10,000 bundled features offline.
3. **Import Online Face Photos** downloads 200 images after confirmation. The Demo prefetches up to 6 photos, or 5 when the app heap limit is below 256 MiB. Each download is limited to 15 MiB. The Demo enrolls one photo at a time and decodes at most one photo ahead. By default, it skips photos with a face sharpness score below `2` and continues with the next photo. It saves every 100 successful entries and any remaining entries at the end.

Local Face IDs combine the folder name and the filename without its final extension. For example, `Team/Alex.front.jpg` becomes `Team_Alex.front`. Android uses the folder supplied by the photo provider when available. An entered folder name overrides it. With no folder name, the ID is the filename without its final extension. To keep identically named photos separate, import them in batches with different folder names.

Back during import offers continue or stop. Stop saves completed data and reports saved/failed counts. Failed images are skipped; database errors keep previously saved data.

1:1 references use MMKV. Replace the fixed Demo encryption key in your App. HF1 is a face feature encoding. Replace sample data and implement data protection/deletion in your App.

## Flow result images

`FaceFlowResult` retains the 333×333 aligned face and adds a JPEG of the complete terminal frame. The frame keeps its aspect ratio, is never enlarged, and has both dimensions at most 720 pixels. JPEG quality is fixed at 95 (high-quality lossy compression). Images are rotated and unmirrored. Both images come from the same terminal frame; there is no image candidate pool. Similarity and seven-frame liveness scoring retain their existing rules, so the highest similarity may come from an earlier frame.

Business outcomes, including no face, multiple faces, face loss, action timeout, and mismatch, also return a frame when possible. The aligned image is absent when no face can be cropped; images are absent when no valid frame is available or image generation fails. Technical errors still use `onError`; cancellation and close suppress results. Image presence does not imply acceptance.

Images are generated once at completion, kept in memory, and never written to a disk cache or retained as a history. Delivered results own their data after SDK cleanup. Release results and display images when finished.

Use `getFrameJpeg()`, `getFrameWidth()`, and `getFrameHeight()`; keep using `getAlignedFace()` for the crop. Each JPEG getter call returns an independent byte copy.
