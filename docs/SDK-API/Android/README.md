**English** | [简体中文](README.zh-CN.md)

# HiFace Android SDK API Guide

## Quick start

Requires Android 6.0 / API 23 or later and an ARM64 or ARMv7 device.

Version `0.8.80` is used below. Add the SDK's bundled `maven-repository` to your project's Gradle repositories and keep `google()` and `mavenCentral()` for dependencies. If you use Maven Central for HiFace, confirm that the same version is published there. In the app module:

```kotlin
dependencies {
    implementation("io.github.facesdkpro:hiface-android:0.8.80")
}
android {
    androidResources { noCompress += "bphfm" }
}
```

Keep the [SDK license](LICENSE) and the AAR's R8 consumer rules. In a Java app, replace the launcher Activity with this class and match its package name to your manifest. Run on a supported device. The screen should show `IMAGE_NO_FACE` for the generated blank image, without a camera permission.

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

Creation starts initialization in the background. Static-image requests wait for readiness; if camera input returns `NOT_READY`, release that frame and submit a fresh one. The SDK neither opens a camera nor requests the host app's camera permission.

## API reference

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

### Face detection

Call `sdk.processFrame(frame, config)`. A successful result contains face boxes, confidence, and landmarks. No faces returns an empty list. Coordinates refer to the rotated, unmirrored image.

| `FaceDetectionConfig` parameter | Range and default | Purpose |
|---|---|---|
| `maxFaces` | 1–10, default 1 | Limits the number of returned faces. |
| `detailedLandmarks` | Boolean, off by default | Includes detailed contours and head angles when enabled. |

Use even camera frame dimensions, at most 1920 on the long side and 1080 on the short side. Rotation is 0°, 90°, 180°, or 270°.
Provide `Yuv420Frame` with actual plane strides, color range/matrix, and rotation. The synchronous call borrows the frame until return. During search, read identity and scores from the search listener.

`Yuv420Frame` requires direct `ByteBuffer` objects for all three planes, with actual camera strides. Choose `VIDEO` or `FULL` for `range` and `BT601` or `BT709` for `matrix` from capture metadata. Serialize frame submission; the app handles preview mirroring. Even with detailed landmarks enabled, check `getMesh()` and `getHeadPose()` separately for null; head angles are in degrees.

#### Take a photo on demand

`getImageWidth()` and `getImageHeight()` describe the full frame in pixels after rotation, without preview mirroring. A 90° or 270° rotation swaps the dimensions. The result contains no image. Enable `detailedLandmarks` for head pose. Call `frame.toBitmap()` or `frame.toJpeg(95)` in the camera callback to get an independent full-resolution image. JPEG quality ranges from 1 to 100. Keep plane contents and buffer positions unchanged until conversion returns.

In Live Detection, the shutter is enabled only when the primary face has a valid pose and the absolute values of pitch, yaw, and roll are all below 20°. A tap calls `frame.toBitmap()` on the next frame without checking the angles again. The preview stays live and shows the latest thumbnail at the bottom left. The Demo keeps the photo in memory only.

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

### Face enrollment and photo capture

For still photos, resize the image proportionally before passing it to the SDK if either side exceeds 2048 pixels. The 100-pixel minimum face width and height for feature extraction apply after resizing.

| API | Result |
|---|---|
| `capture().extractFeature(bitmap, callback)` | Extracts a feature for the largest face. Returns `IMAGE_NO_FACE` if no face is found, or `IMAGE_FACE_TOO_SMALL` if either face dimension is under 100 pixels. |
| `capture().fromBitmap(bitmap, includeFeature, callback)` | Returns the aligned image of the largest face in `getAlignedFace()`. For image-only capture, `getFeature()` is `null`. |
| `capture().facesFromBitmap(bitmap, includeFeature, callback)` | Returns positions and individual capture results for up to 10 faces. No faces returns an empty list; a small face only affects its own entry. |
| `sdk.capture().captureImage(bitmap, config, callback)` | Enrolls the largest valid face in a photo and returns a `FaceCaptureResult`. |
| `sdk.capture().startCameraCapture(config, listener)` | Starts guided enrollment. Continue submitting frames until the callback delivers a result. |

Use `FaceCaptureConfig.builder().build()` for gallery entries and 1:1 references. The default `BOTH` returns a 333×333 aligned image and a face feature code. `ALIGNED_ONLY` needs no feature model. `FEATURE_ONLY` omits the aligned image and camera JPEG. For feature-only imports use `FaceCaptureConfig.builder().output(FaceCaptureOutput.FEATURE_ONLY).build()`.

`minSharpness` sets the minimum face sharpness score for enrollment. **The SDK filters out photos with a face sharpness score below this threshold.** A score at or above the threshold passes the sharpness check.

The default is `2`. The threshold accepts finite values in `[0, 6]`, including decimals. Higher values require sharper photos. Setting the threshold to `0` disables sharpness filtering. All other enrollment requirements still apply.

To change the threshold, use `FaceCaptureConfig.builder().minSharpness(2.5f).build()`.

`maxPoseAngle` applies only to guided camera enrollment. The default is `18`, so pitch, yaw and roll must each stay within ±18°, including both endpoints. Pass a finite number in degrees. The SDK clamps values below 15 to 15 and values above 30 to 30, preserving decimals in between. Passing `0` sets a ±15° limit. Single-photo and batch imports ignore this parameter.

This request allows up to 20.5° in either direction on each axis.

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

**Quality fields for enrollment and 1:N search**

Read the face box using `getX()`, `getY()`, `getWidth()` and `getHeight()` on `FaceCaptureResult`. `FaceCaptureResult.getQuality()` returns `FaceCaptureQuality`. `FaceSearchFace.getQuality()` returns `FaceSearchQuality`.

| Option | Read from the quality object | Meaning and range |
|---|---|---|
| `detectionConfidence` | `getDetectionConfidence()` | Face detection confidence, 0–1. Similarity and liveness are separate scores. |
| `eyeOpenScore` | `getEyeOpenScore()` → `getLeft()` / `getRight()` | Openness of each eye from the subject’s perspective, 0–1. Higher means more open. |
| `headPose` | `getHeadPose()` → `getPitch()` / `getYaw()` / `getRoll()` | Pitch, yaw and roll of the sampled frame in degrees. |
| `sharpness` | `getSharpness()` | Higher means sharper. The score can exceed 6. |
| `brightness` | `getBrightness()` | Mean brightness in the central face region, an integer from 0 to 255. |

All five options default to off, so the quality object is `null`. An unrequested or unavailable measurement is `null`. Check each eye independently. Zero is a valid score.

With `minSharpness = 2`, a score below 2 still fails enrollment when `sharpness` is off. Set the threshold to 0 and enable `sharpness` to measure without filtering. Camera guidance applies `maxPoseAngle` to smoothed angles even when `headPose` is off. When requested, pose comes from the captured frame. Photos and feature-only enrollment support all five options.

Scoring accounts for noise and motion blur. It leaves the portrait and the image used for feature extraction unchanged. Start with the default of 2 and test sharp, out-of-focus, motion-blurred and low-light images on your target devices before adjusting it.

- A blurry photo returns `IMAGE_FACE_TOO_BLURRY` (1204). The SDK checks only the largest face. For local and downloaded batches, count and skip blurry photos, keep any existing record and portrait for that ID, and continue.
- General photo capture, feature extraction, search, comparison and liveness keep their existing behavior. Importing an existing feature code skips scoring.

For batch enrollment, call `sdk.capture().captureImageBlocking(bitmap, config)` sequentially on a worker. Keep the input alive until return. When an aligned image is requested, each `getAlignedFace()` call creates a separate `Bitmap`. Release it after use.

Each SDK instance processes asynchronous photo requests one at a time. Up to five requests can be outstanding, including results waiting for a main-thread callback. At capacity, the SDK reports `BUSY` through the callback without copying the image. You can submit the next photo from the previous request's callback.

Apply photo orientation first. Photo APIs require no camera permission and perform no liveness check.

**Camera progress and cancellation**

Read `progress.getStage()` in `onProgress`. Guided enrollment requires one qualifying face by default. Once size and pose qualify, the SDK checks stability using at least three face boxes from the last 500 ms. The window does not add a fixed 500 ms delay.

| Stage | How to respond |
|---|---|
| `FACE_UNSTABLE` | The face moved or the SDK needs more samples. Clear the countdown and ask the person to hold still. |
| `HOLD_STILL` | Show a 700 ms countdown and keep submitting frames. Movement can reset the countdown. |
| `FACE_TOO_BLURRY` | The capture fell below the threshold. Ask the person to hold still, clear the countdown and keep feeding the same request. Starting with the next frame, the SDK checks the face, pose and stability again before a new full countdown. |

After a blurry capture, the SDK holds back the unstable-face and hold-still prompts for 800 ms. Sampling and the countdown continue. Show other guidance, results and timeouts as soon as they arrive.

When scoring is enabled, the SDK checks only the captured frame, once per countdown. Preview and countdown frames are never scored. A blurry capture produces only a progress callback. The SDK skips feature extraction and delivers no result for that capture. There is no need to call `startCameraCapture` again or schedule retries. Ask for confirmation after `onResult` and save that result without rescoring.

Guided enrollment has no default timeout or attempt limit. If blur persists, suggest checking focus or lighting. Call `request.cancel()` when the user leaves and release the camera in your app.

The camera enrollment callback's `FaceCaptureResult` also exposes `getFrameJpeg()`, `getFrameWidth()`, and `getFrameHeight()`.
The JPEG contains the full scene from the same terminal frame as the 333×333 aligned crop, at quality 95, scaled proportionally to at most 720 pixels on either side. Each read returns an independent copy.
Feature-only output, static-image APIs, missing frames, or encoding failures produce a `null` JPEG and zero dimensions; valid features and aligned crops remain usable. The SDK creates no files or frame history.

```java
FaceRequest request = sdk.capture().startCameraCapture(FaceCaptureConfig.builder().build(), new FaceCaptureListener() {
    @Override
    public void onProgress(@NonNull FaceFlowProgress progress) {
        if (progress.getStage() == FaceFlowStage.FACE_TOO_BLURRY) {
            // Show the blur prompt, clear the countdown and keep sending frames.
            return;
        }
        // Show the countdown only during HOLD_STILL.
    }
    @Override
    public void onResult(@NonNull FaceCaptureResult capture) {
        // Save capture.getFeature() after confirmation.
    }
    @Override
    public void onError(@NonNull HiFaceError error) {
        // Handle the SDK error.
    }
});
```

### Liveness and 1:1 verification

Static comparison and camera verification both require the feature and comparison grant. Enabling passive liveness or requesting any action requires RGB liveness. Standalone liveness runs a passive check after any selected actions. For 1:1 verification, the passive liveness setting controls this step.

Start `liveness().startCameraLiveness(config, listener)` or `verification().startCameraVerification(config, listener)`, then keep sending camera frames. If you already have both face features, `verification().compare(left, right)` returns a similarity score from 0 to 1. It measures how close the features are.

| Parameter | Range and default | Purpose |
|---|---|---|
| `referenceFeature` | Required for 1:1 verification | The enrolled face feature. |
| `threshold` | Recommended 0.75–0.85; default 0.80 | Minimum 1:1 similarity. A completed comparison below this threshold returns a mismatch. |
| `rgbLivenessThreshold` | 0.80–0.99, default 0.88 | Applies to standalone liveness and 1:1 with passive liveness enabled. Equality passes. Setting it does not enable liveness. |
| `actions` | 0–4 actions, empty by default | An empty action list still runs passive liveness in the liveness flow. |
| `enableSilentLiveness` | Boolean, off by default for 1:1 verification | Also requires passive liveness when enabled. |
| `allowMultipleFaces` | Boolean, off by default | Controls whether the flow accepts more than one face in view. |
| `actionTimeoutMillis` | 2,000–30,000 ms, default 3,000 ms | Time budget per action. |
| `faceAcquisitionTimeoutMillis` | 1,000–60,000 ms, default 10,000 ms | Time to find the first usable face. |

`actions` run in list order and may repeat: `SHAKE_HEAD`, `NOD_HEAD`, `BLINK` and `MOUTH_OPEN`. With no actions and `enableSilentLiveness=false`, 1:1 verification checks identity without liveness.

The recommended similarity range is 0.75–0.85, with 0.80 as the default configuration value. The 1:1 and feature-query APIs accept 0–1; camera search accepts only 0.75–0.85.

Set the RGB liveness threshold separately for standalone liveness and for 1:1 verification. After discarding the highest and lowest of seven scores, the average of the other five must meet the threshold. Identity matching, camera search and infrared checks have separate thresholds.

These examples set the liveness threshold to 0.92 for each flow and keep the 1:1 identity threshold at 0.80. Omit `rgbLivenessThreshold` to use the default of 0.88.

```java
FaceLivenessConfig live = FaceLivenessConfig.builder()
        .rgbLivenessThreshold(0.92f).build();
FaceVerificationConfig combined = FaceVerificationConfig.builder()
        .referenceFeature(referenceFeature).threshold(0.80f)
        .enableSilentLiveness(true).rgbLivenessThreshold(0.92f).build();
```

The liveness and verification `onResult` callback carries both acceptance and rejection. Check `getOutcome()` first. Read similarity or liveness scores only when present. For standalone infrared liveness, call `liveness().evaluateInfrared(frame, threshold)` with a real GRAY8 infrared frame, its face box, and a required threshold calibrated on the target camera (recommended 0.80–0.99, starting at 0.90; the API accepts values greater than 0 and at most 1).

Only `FaceFlowResult.isPassed()` indicates acceptance. `getSimilarity()` and `getLivenessScore()` are null when unavailable, not zero. Both `getAlignedFace()` and `getFrameJpeg()` are optional; an image does not indicate acceptance. `getFrameWidth()` and `getFrameHeight()` are JPEG pixel dimensions, or zero without a JPEG. Map face boxes from the original detection dimensions.

```java
FaceFlowListener listener = new FaceFlowListener() {
    @Override
    public void onProgress(@NonNull FaceFlowProgress progress) {
        // Update the instructions.
    }
    @Override
    public void onResult(@NonNull FaceFlowResult result) {
        // Check result.getOutcome() before reading scores.
    }
    @Override
    public void onError(@NonNull HiFaceError error) {
        // Handle the SDK error.
    }
};
sdk.liveness().startCameraLiveness(FaceLivenessConfig.builder().build(), listener);
```

### Face library and search

Saving face features and searching require both the feature and search grants. The same grants cover both photo and camera search. To search without liveness, set `needLiveness(false)` and omit `infraredLiveness`. Passive RGB checks require RGB liveness. Paired IR search requires the IR liveness grant and works without the RGB liveness grant.

Open an independent library with `HiFaceSdk.openSearchDatabase(context)`. Use `saveFeature` or `saveFeatures` to add or update by Face ID. Save 1–1,000 records per batch. Use `search(feature, config)` to query by a face feature. `list` and `listRecent` return metadata, and `listFeatures` pages through records with features. Close an explicitly opened library when finished. Use a worker for database calls.

Each distinct Face ID counts as one record. Before importing a batch, check `getMaximumGalleryEntries()` for the current gallery limit. If the gallery already exceeds the default, you can still search it and update existing IDs. An explicit quota applies to both searches and feature writes.

Saving an existing Face ID replaces its feature, timestamp, group and tag. An omitted group or tag is saved as an empty string. For repeated IDs in a batch, the last entry supplies these four fields regardless of timestamp. Every entry must be valid. A validation or write failure rolls back that batch and preserves earlier commits. `contains` reports existence, `get` returns `NOT_FOUND` if absent, and the successful `delete` value reports whether a record was removed.

`deleteFeatures` accepts 1–1,000 nonempty IDs per batch. Duplicate and missing IDs do not increase the count. `deleteByGroup` requires an exact, nonempty group name. `clearAll()` removes all records in the current library and keeps the connection open. Each call is atomic and returns the number of records removed.

Pagination uses `offset` starting at 0 and `limit` from 1–1,000. `list` and `listFeatures` sort by Face ID; `listRecent` sorts newest first. `updateTimeMillis` uses Unix milliseconds: 0 selects the current time and negative values are invalid.

**Face records and filters**

| Field | UTF-8 length and default | Purpose |
|---|---|---|
| Face ID (`faceId`) | Required, 1–1024 UTF-8 bytes | A case-sensitive ID assigned by your app and unique across the library. Reusing it in another group updates the same record. |
| `group` | Optional, at most 1024 bytes (UTF-8), empty by default | A group such as `building-A`. Queries match it exactly. Use `null` or an empty string for any group. |
| `tag` | Optional, at most 1024 bytes (UTF-8), empty by default | A label such as `staff`. Queries match it exactly. Use `null` or an empty string for any tag. |
| `extra` | Optional, at most 1024 UTF-8 bytes, empty on new records by default | Application text, such as an employee ID (`staff-001`), a nickname (`Lin`) or a JSON string. It has no effect on filtering, similarity scores or ranking. |

Each field has its own **1024-byte UTF-8 limit**. Use valid UTF-8 without embedded NULs. For example, a three-byte character repeated 341 times uses 1023 bytes. A 342nd copy exceeds the limit. The SDK rejects oversized input without truncating it.

When both filters are supplied, both must match. With neither filter, search the whole library.

**Saving, updating and reading `extra`**

To store both an employee ID and a nickname, serialize them as a JSON string such as `{"staffId":"staff-001","nickname":"Lin"}` (40 UTF-8 bytes). The 1024-byte limit applies to the entire string, including keys, quotes, punctuation and spaces. In Java, use `extra.getBytes(StandardCharsets.UTF_8).length` to count bytes.

The SDK treats `extra` as plain text. To change just the nickname, parse the current value in your app and write back the complete updated JSON string.

Pass `extra` as the sixth argument to `saveFeature`. For `saveFeatures`, the sixth argument to `FaceSearchFeatureEntry` is `featureSpaceId` and the seventh is `extra`.

Omit `extra` or pass `null` to keep the existing value. A new record defaults to an empty string. Pass `""` to clear it. For repeated IDs in a batch, the last explicitly supplied `extra` string wins, including `""`.

For `updateMetadata`, supply at least one of `group`, `tag` or `extra`. Use `null` to keep a field and `""` to clear it. This example updates `extra` on an existing record and sets its timestamp to the current time. The feature, group and tag stay unchanged.

```java
HiFaceResult<Boolean> updated =
        database.updateMetadata("face-001", null, null, 0L, "staff-001");
```

Check `updated.isSuccess()` before using the result.

Use `getExtra()` on records from `get`, `list`, `listRecent` and `listFeatures`. For a feature search hit, use `match.getEntry().getExtra()`. Live camera results omit `extra`. Look up the matched Face ID to get the current record.

**Query by an existing feature (`FaceSearchConfig`)**

| Parameter | Range and default | Purpose |
|---|---|---|
| `topK` | 1–100, default 1 | Maximum number of matches returned. |
| `threshold` | Recommended 0.75–0.85; default 0.80 | Applies to feature queries. Returns records at or above the threshold, or an empty list. Camera search uses the separate range below. |

Use `search().startCameraSearch(config, listener)` for continuous search. It manages its own library connection.

| Continuous search parameter | Range and default | Purpose |
|---|---|---|
| `mode` | `SINGLE_FACE` / `MULTI_FACE`; default `SINGLE_FACE` | Single-face mode selects the largest face. Multi-face mode processes up to `maxFacesPerFrame` faces. |
| `needLiveness` | `true` / `false`; default `true` in single-face mode and `false` in multi-face mode | Enables RGB passive liveness. Multi-face mode rejects `true`. Paired IR search disables RGB liveness. |
| `rgbLivenessThreshold` | 0.80–0.99, default 0.88 | Single-face RGB liveness only. Equality passes. This value does not enable liveness. |
| `returnFrameJpeg` | Defaults to `false` | Set to `true` to request a terminal JPEG. With images off, search skips scene resizing and encoding and still returns the original frame coordinates. |
| `quality` | Defaults to `null` | Optional for 1:N only. M:N rejects quality options. |
| `threshold` | 0.75–0.85 inclusive, default 0.80 | Camera-search identity threshold. Similarity must be at least this value; required liveness must also pass. |
| `searchIntervalMillis` | 100–6,000 ms, default 100 ms | Only a successful match delays the next search. Detection continues. Values below 100, including 0, become 100. Values above 6,000 become 6,000. |
| `searchTimeoutMillis` | 1,000–15,000 ms, default 3,000 ms | Time budget per round from the first selected face. Values below 1,000, including 0, become 1,000. Values above 15,000 become 15,000. |
| `maxFacesPerFrame` | 1–5, default 3 | Face limit in multi-face mode. Single-face mode selects the largest face. |

**Single-face search quality**

Only 1:N accepts `quality`. Omit the configuration for M:N even if all five options are off. See the enrollment table for fields and units. The SDK measures requested values on scored frames and on final frames with a face. It skips detection-only previews and the interval after a match. Quality works without JPEG output and leaves match and liveness thresholds unchanged.

The SDK estimates eye openness from eye geometry. Both eyes and pose share one model run per measured frame. Leave both options off to skip that model.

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

When quality is off, `face.getQuality()` is `null`. An unrequested or unavailable value is `null`. Each eye can be missing independently.

In `onResult`, read both eyes from `FaceSearchResult`. Keep these values with the result frame, which can precede the latest `onFrame` preview.

```java
for (FaceSearchFace face : result.getFrame().getFaces()) {
    FaceSearchQuality q = face.getQuality();
    if (q == null) continue;
    FaceSearchQuality.EyeOpenScore eyes = q.getEyeOpenScore();
    Float left = eyes == null ? null : eyes.getLeft();
    Float right = eyes == null ? null : eyes.getRight();
}
```

**Which frame is returned on timeout?**

When the gallery has candidates and the session is outside the interval after a match, the timer starts with the first selected face. Waiting for a face does not count. Retrying a match does not restart the timer. A frame with no faces ends the active round.

`TIMEOUT` preserves matches completed before the deadline. Otherwise it returns the whole frame with the highest valid similarity in the round. Ties favor the newer frame. If no score is available, it returns the timeout frame. Multi-face results keep all selected faces from one frame. The result may precede the live preview. Use `getFrame().getFrameId()` to associate boxes, scores and the optional JPEG.

A valid similarity requires a lookup completed before the deadline and, if enabled, a passing liveness check on that frame. A measured zero counts.

For example, suppose the threshold is 0.80 and the only valid scores are 0.76 and 0.71. On timeout, the SDK returns the 0.76 frame without a face ID. Any requested measurements come from that frame.

**How to recognize a new match**

Check the end reason first. Only `FaceSearchResult.EndReason.MATCH_FOUND` and `FaceSearchResult.EndReason.TIMEOUT` can contain valid matches. Check `isThresholdPassed()` for each face before using its identity. Only `FaceSearchResult.EndReason.MATCH_FOUND` starts the interval after a match.

For example, set `searchIntervalMillis` to `5000`. Keep submitting frames after a match so detection continues. A frame marked `FaceSearchProgress.Stage.SUCCESS_INTERVAL` has no new lookup result. Do not use it to record another check-in or grant access again. Search resumes on the next eligible frame after the interval. The same rule applies to RGB and dual-camera RGB/IR search.

`startCameraSearch` returns a `FaceSearchSession` immediately. Keep sending fresh frames during preparation. `setConfig()` replaces the configuration and invalidates old results. Use `onFrame` for display and `onResult` for decisions. After an open or preparation error, fix the cause and call `resume()`. Recreate sessions rejected because the SDK was closed or another flow was active.

With liveness enabled, search asks the user to move back if the face box exceeds 70% of the oriented frame width or height. Searches without liveness retain their existing size rules.

Check `getEndReason()` first. `SPOOF_DETECTED` ends the round before feature extraction and lookup. The result retains the liveness score without an identity or similarity. `getFrameId()` identifies one camera sample. `getFrameJpeg()` is an optional full scene from the terminal sample. Use the original frame size to map its face boxes.

**Switching after check-in**

`onResult` marks the end of one round. `pause()` still reserves the camera flow. To avoid `BUSY` (1401), stop sending frames and call `faceSearchSession.close()` before starting camera enrollment, standalone liveness or 1:1 verification on the same SDK instance. After completion or cancellation, call `startCameraSearch` for a new session.

### RGB/IR camera search

The dual-camera page uses the same boxes as regular search on the RGB preview, adding 10% to each side for display. Gray means pending. Red indicates a mismatch or rejected liveness. A green box and identity require a confirmed match and passing IR liveness from the same pair. The label shows up to eight characters of the Face ID, similarity and the IR score from `getInfrared().getRealScore()`. Tap the result below for the full ID.

The dual-camera match interval defaults to 100 ms. Reset restores 100 ms. Values below 100 ms are raised to 100 ms and values above 6000 ms are capped at 6000 ms.

During `SUCCESS_INTERVAL`, a single continuously detected face can keep the green box and label at its latest position for up to 500 ms from the match. A detection gap over 300 ms, a large jump, a missing or additional face, or an IR failure clears the previous match from the box. The result card refreshes repeated scores at most once every 500 ms and updates immediately on an ID or verdict change. It expires 1.5 seconds after the last completed result. Use the current SDK result for decisions. The retained display never authorizes a new match.

Use single-face mode. Setting `infraredLiveness` disables default RGB liveness; explicitly enabling `needLiveness(true)` conflicts and is rejected by `build()`. Supply `calibratedRgbToIr` from calibration of the actual camera pair; do not substitute an identity matrix for different cameras.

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

All following parameters are required and have no default.

| Parameter | Range | Purpose |
|---|---|---|
| `realThreshold` | Required; recommended 0.80–0.99, starting at 0.90; accepts (0,1] | IR liveness threshold calibrated on the device. |
| `normalizedRgbToIr` | 9 finite values | Nonsingular row-major 3×3 matrix mapping upright, unmirrored RGB to normalized IR coordinates. |
| `minimumFaceOverlap` | Greater than 0 and at most 1 | Minimum intersection area divided by union area of the mapped RGB and IR face boxes. |
| `minimumFacePixels` | 10–4096 px | Minimum IR face width and height. |
| `maxPairSkewMillis` | 1–200 ms | Maximum difference between the two frame timestamps. |
| `maxFrameAgeMillis` | `maxPairSkewMillis` through 1,000 ms | Maximum frame age when admitting the pair. |

Use the same `SystemClock.elapsedRealtime()` millisecond domain for both timestamps in `RgbIrFrame`. Use a new positive `sourceId` on each camera opening and strictly increasing pair and per-camera sequence IDs. IR requires a real upright, unmirrored GRAY8 direct buffer. Keep both pixel buffers alive until `processFrame(pair)` returns. Missing IR or liveness rejection must reject the match.

Store returned features as-is. When changing to an incompatible model, re-extract features from the original photos and reimport them. The host app handles consent, protection, and deletion of photos and features.

Use `FaceSearchConfig.builder().build()` for the default database query configuration.

## Errors and cleanup

Check `HiFaceResult.isSuccess()` before reading `requireValue()` or `requireError().getCode()`. Out-of-range builder values throw `IllegalArgumentException`; building 1:1 configuration without `referenceFeature` throws `IllegalStateException`. SDK callbacks arrive asynchronously on the main thread. Reuse one SDK per page and call `close()` on teardown, or call `builder(...).lifecycleOwner(owner)` on the main thread for automatic closing.

| Condition | What to do |
|---|---|
| `NOT_READY` | While models initialize, the runtime is busy, or a camera frame is skipped, drop the old frame and keep submitting the latest one. |
| `BUSY` (1401) | Wait for static jobs to finish. For a camera conflict, call `close()` on the search session or `cancel()` on the active request. |
| `INVALID_ARGUMENT` | Check the parameters, frame format, and buffers. |
| `DEVICE_CLOCK_INVALID` (1608) | Check and correct the device clock. |
| `CLOSED` | Stop sending work to this instance. |
| `RESOURCE_EXHAUSTED` | Reduce concurrency and check memory, disk space and capacity before retrying. |
| `DATABASE_ERROR` | Check the database path, permissions and storage; preserve the data rather than deleting it automatically. |
| `INTERNAL_ERROR` | Stop this request and contact support with the SDK version and error code. |

Each SDK instance runs one camera flow at a time. Keep the SDK open when switching. The app manages the camera and preview. `onError` reports technical failures. Use the outcome for business decisions.

Camera frame buffers are borrowed until `processFrame` returns; release them to the camera afterward. Asynchronous static capture snapshots the image before returning. Cancellation suppresses callbacks that have not started and does not synthesize a terminal result; a callback already running may finish, so also guard the current page or request ID. Build on the main thread when binding a `lifecycleOwner`, and call `close()` on the main thread; a view-scoped Fragment should bind its View Lifecycle.

The current model does not support face recognition for people under 12. Financial use is prohibited. Outdoor face search requires a camera with a wide dynamic range greater than 105 dB.
