**English** | [简体中文](README.zh-CN.md)

# HiFace HarmonyOS Demo Guide


See the [SDK API](../SDK.md) for integration requirements and API details.

Open **SDK Settings** on the home screen to choose the default front or rear camera, analysis resolution, overlay mirroring and zoom. Changes are saved automatically and take effect when you reopen a camera page. Mirroring corrects overlay coordinates only. To check the available zoom range, tap the range control and grant camera access. Both cameras default to 1.0×. Reset zoom to return to 1.0× or the nearest value supported by the current lens.

`CameraSettingsDemo` displays the options, `CameraDemoSettingsStore` stores them and `CameraPreviewController` applies them when the camera opens. Set the match threshold, liveness and post-match interval separately on the Face Search page.

During the interval, the Demo shows “Search successful” without a countdown. The box turns gray when the previous score expires. When the face leaves the frame, the Demo clears the identity and score and asks the user to face the camera. Liveness rejection, multiple faces in single-face mode and camera errors take priority.

In **Face Recognition**, **Action liveness** defaults to **Blink** and **Nod** for both 1:1 verification and **Liveness Only**. You can turn it off or select other actions.

Camera verification and standalone liveness use system text-to-speech for face-position and action prompts. The Demo supplies English (`en-US`) and Chinese (`zh-CN`) prompts, and playback depends on a matching voice on the device. Repeated prompt text leaves playback uninterrupted. A new prompt replaces it. The camera guidance stays visible throughout.

The Demo returns as soon as a camera flow completes and lets an already-playing prompt continue for up to two seconds. Canceling the camera flow stops speech immediately. Speech is limited to camera guidance. Results are shown on screen.

## Passive liveness in Face Recognition

In [FaceLivenessFlow](src/main/ets/liveness/FaceLivenessFlow.ets) and [FaceVerificationFlow](src/main/ets/verification/FaceVerificationFlow.ets), `rgbLivenessThreshold` is the final constructor argument after `recordVideo`. Both examples pass 0.88. The 1:1 switch is `silentLivenessEnabled`.

The Demo uses the SDK default of 0.88. You can set any value from 0.80 to 0.99 inclusive in code. Standalone liveness always runs the passive check. For 1:1, it runs only when enabled. The SDK drops the highest and lowest of seven scores. The average of the other five must meet the threshold. The 1:1 identity score must also meet its own threshold (default 0.80). Face Search has a separate 1:N setting.

The final stage of 1:1 verification lasts up to four seconds by default. Pitch, yaw and roll must each be within ±25° (inclusive) for all seven passive liveness samples. During identity-only comparison, these limits guide prompts only.

The timer starts when the last action is complete. If you disable both action and passive liveness, it starts when the camera locks onto a face. If you disable actions and keep passive liveness on, the timer starts when the face first meets the size, landmark and pose requirements. In this mode, a steady frontal face allows the first sample at 400 ms and the seventh at 1.55 seconds. Changing the score threshold leaves this window unchanged.

## 1:1 reference enrollment

In Face Recognition, select actions and set **Passive liveness** for 1:1 verification. Swipe through the enrolled portraits and select a Face ID to start verification directly. A thin indicator shows the scroll position while browsing the list. **Liveness Only** always runs a passive check. Actions are optional. Both camera flows return their outcomes to this page without a result dialog. Confirmed captures save a private portrait; older references without photos show a placeholder. Add from Album opens the system photo picker directly from Face Recognition. Cancel to return to the same page, or select a photo and confirm the largest face and Face ID to save it. **Use Camera** starts guided capture. Both sources reuse the same confirmation before saving a reference.

[Index](src/main/ets/pages/Index.ets) opens the picker and discards results after navigation. [RealtimeCameraDemo](src/main/ets/pages/RealtimeCameraDemo.ets) handles confirmation for both input sources.

## Sample code

| Area | Source |
|---|---|
| Navigation | [Index](src/main/ets/pages/Index.ets) |
| Camera | [CameraPreviewController](src/main/ets/camera/CameraPreviewController.ets) |
| Camera flows | [RealtimeCameraDemo](src/main/ets/pages/RealtimeCameraDemo.ets) |
| Face library | [FaceSearchLibraryDemo](src/main/ets/search/FaceSearchLibraryDemo.ets) |
| Import and metadata | [FaceSearchDemoImporter](src/main/ets/search/FaceSearchDemoImporter.ets) |

## Demo data

`features_10000.json` provides 10,000 offline features; `images_200.json` provides 200 online image URLs. They are excluded from the `hiface` HAR.

The bundled samples omit `extra`. In a custom manifest, each object in `entries` can include an employee ID (`"extra": "staff-001"`) or a nickname (`"extra": "Lin"`).

To import an employee ID and a nickname together, escape the quotes inside the JSON string, as in `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"Lin\"}"`. The decoded `extra` string must fit in 1024 UTF-8 bytes and contain no NUL. This example uses 40 bytes.

In `FaceSearchDemoImporter`, `importFeatures` and `importImages` pass this field through when importing features and images, respectively. Omitting `extra` or passing `null` preserves an existing value and defaults to an empty string for new records. Use `""` to clear it.

Confirming a search enrollment saves the feature and group directly. The form takes only a Face ID and group. Updating an existing ID clears its previous tag and preserves `extra`.

The face library menu offers three actions. All three update records with matching Face IDs.

1. **Import Local Face Photos** lets you select 1–100 photos. The Demo processes them on the device, saves the largest face and its thumbnail, and skips unreadable photos and photos without a face.
2. **Import Face Feature Encodings** imports 10,000 bundled features offline.
3. **Import Online Face Photos** downloads 200 images after confirmation. The Demo enrolls one photo at a time on the device and can decode the next photo in parallel. By default, it skips photos with a face sharpness score below `2` and continues with the next photo. It saves every 100 successful entries and any remaining entries at the end.

Local Face IDs combine the folder name and the filename without its final extension. For example, `Team/Alex.front.jpg` becomes `Team_Alex.front`. The picker does not provide the original folder. You can enter one folder name for the batch. With no folder name, the ID is the filename without its final extension. To keep identically named photos separate, import them in batches with different folder names.

Back during import offers continue or stop. Stop saves completed data and reports saved/failed counts. Failed images are skipped; database errors keep previously saved data.

1:1 references use a HUKS-encrypted file. HF1 is a face feature encoding. Replace sample data and implement data protection/deletion in your App.

## Flow result images

`FaceFlowResult` retains the 333×333 aligned face and adds a JPEG of the complete terminal frame. The frame keeps its aspect ratio, is never enlarged, and has both dimensions at most 720 pixels. JPEG quality is fixed at 95 (high-quality lossy compression). Images are rotated and unmirrored. Both images come from the same terminal frame; there is no image candidate pool. Similarity and seven-frame liveness scoring retain their existing rules, so the highest similarity may come from an earlier frame.

Business outcomes, including no face, multiple faces, face loss, action timeout, and mismatch, also return a frame when possible. The aligned image is absent when no face can be cropped; images are absent when no valid frame is available or image generation fails. Technical errors still use `onError`; cancellation and close suppress results. Image presence does not imply acceptance.

Images are generated once at completion, kept in memory, and never written to a disk cache or retained as a history. Delivered results own their data after SDK cleanup. Release results and display images when finished.

Use `frameJpeg`, `frameWidth`, and `frameHeight`; keep using `alignedRgba` and `alignedSide` for the crop. Decode the JPEG with ImageKit and release system image resources after use.
