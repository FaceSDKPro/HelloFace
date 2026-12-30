**English** | [简体中文](README.zh-CN.md)

# HiFace HarmonyOS SDK API Guide

## Quick start

Requires HarmonyOS API 20 or later and an ARM64 device. In a DevEco Studio ArkTS Empty Ability project, put the HAR in the project-root `libs/` folder and add this dependency in the entry module's `oh-package.json5`:

```json5
{
  "dependencies": {
    "hiface": "file:../libs/hiface-0.8.80.har"
  }
}
```

Run `ohpm install` from the project root; if this version is available in your registry, use `ohpm install hiface@0.8.80` instead of the file dependency, or set `"hiface": "0.8.80"` in the dependency list. Replace the entry page `pages/Index.ets` with the following and run the signed app on a device. Tap **Run HiFace**. The blank image should show `1201` (`IMAGE_NO_FACE`).

```typescript
import { common } from '@kit.AbilityKit';
import { HiFaceSdk, RgbaImage } from 'hiface';

@Entry
@Component
struct Index {
  @State status: string = 'Ready';
  private sdk?: HiFaceSdk;

  private async extractFeature(): Promise<void> {
    if (this.sdk !== undefined) {
      return;
    }
    const context = this.getUIContext().getHostContext() as common.UIAbilityContext;
    const sdk = HiFaceSdk.create(context);
    this.sdk = sdk;
    try {
      const ready = await sdk.whenReady();
      if (this.sdk !== sdk) {
        return;
      }
      if (ready.isFailure()) {
        this.status = String(ready.requireError().code);
        return;
      }
      const image = new RgbaImage(new ArrayBuffer(256 * 256 * 4), 256, 256);
      const result = await sdk.capture().extractFeature(image);
      if (this.sdk === sdk) {
        this.status = result.isSuccess() ? 'Feature extracted' : String(result.requireError().code);
      }
    } finally {
      if (this.sdk === sdk) {
        this.closeSdk();
      }
    }
  }

  private closeSdk(): void {
    this.sdk?.close();
    this.sdk = undefined;
  }

  aboutToDisappear(): void {
    this.closeSdk();
  }

  build() {
    Column() {
      Button('Run HiFace').onClick(() => { this.extractFeature(); })
      Text(this.status)
    }
  }
}
```

`create(context)` requires the current `UIAbilityContext`; the SDK does not create cameras or request permissions. Retain one instance in a regular field, outside `@State`. Await `whenReady()` and check the result's `isSuccess()`. Repeating it waits for the same initialization result; after initialization fails, fix the cause, close the old instance and create another.

## API reference

### Face detection

Call `sdk.processFrame(frame, config)` / `sdk.processRgba(image, config)`. A successful result contains face boxes, confidence, and landmarks. No faces returns an empty list. Coordinates refer to the rotated, unmirrored image.

| `FaceDetectionConfig` parameter | Range and default | Purpose |
|---|---|---|
| `maxFaces` | 1–10, default 1 | Limits the number of returned faces. |
| `detailedLandmarks` | Boolean, off by default | Includes detailed contours and head angles when enabled. |

Use even camera frame dimensions, at most 1920 on the long side and 1080 on the short side. Rotation is 0°, 90°, 180°, or 270°.
For camera input, give the actual Y/U/V strides, color range/matrix and rotation. Keep input buffers valid until the Promise completes. Use one `createRealtimeProcessor()` per stream and drop a frame when `tryProcessFrame()` returns `undefined`.

`YuvPlane.rowStride` and `pixelStride` are positive integer byte counts. Y pixel stride must be 1; U and V pixel strides must match. Set `range` to `VIDEO` / `FULL` and `matrix` to `BT601` / `BT709` from capture metadata. `mirrored` does not mirror the preview. Check `headPose` and `mesh` separately for undefined even when detailed landmarks are enabled.

The detection result contains face data and dimensions only. `imageWidth` and `imageHeight` describe the full frame in pixels after rotation, without preview mirroring. A 90° or 270° rotation swaps them. Enable detailed landmarks to read `headPose`. Call `await frame.toRgba()` or `await frame.toJpeg(95)` in the camera callback as needed. Both return independent full-resolution images. JPEG quality accepts integers from 1 to 100. Keep the planes valid and unchanged until the conversion Promise settles.

An undefined `tryProcessFrame()` return means the frame was not accepted and may be released immediately. A returned Promise must finish before release, even if its result is `NOT_READY`. Closing the processor only stops new admission; it does not interrupt an in-flight Promise or close the SDK or camera.

### Face enrollment and photo capture

For still photos, resize the image proportionally before passing it to the SDK if either side exceeds 2048 pixels. The 100-pixel minimum face width and height for feature extraction apply after resizing.

| API | Result |
|---|---|
| `await sdk.capture().extractFeature(image)` | Extracts a feature for the largest face. Returns `IMAGE_NO_FACE` if no face is found, or `IMAGE_FACE_TOO_SMALL` if either face dimension is under 100 pixels. |
| `await sdk.capture().fromRgba(image, includeFeature)` | Returns the aligned image of the largest face in `alignedRgba`. For image-only capture, `feature` is `undefined`. |
| `await sdk.capture().facesFromRgba(image, includeFeature)` | Returns positions and individual capture results for up to 10 faces. No faces returns an empty list; a small face only affects its own entry. |
| `await sdk.capture().captureImage(image, config)` | Enrolls the largest valid face in a photo and returns a `FaceCaptureResult`. |
| `await sdk.capture().startCameraCapture(config, listener)` | Starts guided enrollment. Continue submitting frames until the callback delivers a result. |

Use `FaceCaptureConfig.enrollment()` for gallery entries and 1:1 references. The default `BOTH` returns a 333×333 aligned image and a face feature code. `ALIGNED_ONLY` needs no feature model. `FEATURE_ONLY` omits the aligned image and camera JPEG. For feature-only imports use `FaceCaptureConfig.enrollment(FaceCaptureOutput.FEATURE_ONLY)`.

`minSharpness` sets the minimum face sharpness score for enrollment. **The SDK filters out photos with a face sharpness score below this threshold.** A score at or above the threshold passes the sharpness check.

The default is `2`. The threshold accepts finite values in `[0, 6]`, including decimals. Higher values require sharper photos. Setting the threshold to `0` disables sharpness filtering. All other enrollment requirements still apply.

To change the threshold, use `new FaceCaptureConfig(FaceCaptureOutput.BOTH, 2.5)`.

`maxPoseAngle` applies only to guided camera enrollment. The default is `18`, so pitch, yaw and roll must each stay within ±18°, including both endpoints. Pass a finite number in degrees. The SDK clamps values below 15 to 15 and values above 30 to 30, preserving decimals in between. Passing `0` sets a ±15° limit. Single-photo and batch imports ignore this parameter.

This request allows up to 20.5° in either direction on each axis.

```ts
const quality = new FaceCaptureQualityConfig(true, true, true, true, true);
const config = new FaceCaptureConfig(FaceCaptureOutput.BOTH, 2, 20.5, quality);
await sdk.capture().startCameraCapture(config, listener);
```

**Quality fields for enrollment and 1:N search**

Read the face box from `x`, `y`, `width` and `height` on the enrollment result. `FaceCaptureResult.quality` and the camera enrollment field `FaceFlowResult.quality` both return `FaceCaptureQuality`. `FaceSearchFace.quality` returns `FaceSearchQuality`.

| Option | Read from the quality object | Meaning and range |
|---|---|---|
| `detectionConfidence` | `detectionConfidence` | Face detection confidence, 0–1. Similarity and liveness are separate scores. |
| `eyeOpenScore` | `eyeOpenScore?.left` / `eyeOpenScore?.right` | Openness of each eye from the subject’s perspective, 0–1. Higher means more open. |
| `headPose` | `headPose?.pitch` / `headPose?.yaw` / `headPose?.roll` | Pitch, yaw and roll of the sampled frame in degrees. |
| `sharpness` | `sharpness` | Higher means sharper. The score can exceed 6. |
| `brightness` | `brightness` | Mean brightness in the central face region, an integer from 0 to 255. |

All five options default to off, so the quality object is `undefined`. An unrequested or unavailable measurement is `undefined`. Check each eye independently. Zero is a valid score.

With `minSharpness = 2`, a score below 2 still fails enrollment when `sharpness` is off. Set the threshold to 0 and enable `sharpness` to measure without filtering. Camera guidance applies `maxPoseAngle` to smoothed angles even when `headPose` is off. When requested, pose comes from the captured frame. Photos and feature-only enrollment support all five options.

Scoring accounts for noise and motion blur. It leaves the portrait and the image used for feature extraction unchanged. Start with the default of 2 and test sharp, out-of-focus, motion-blurred and low-light images on your target devices before adjusting it.

- A blurry photo returns `IMAGE_FACE_TOO_BLURRY` (1204). The SDK checks only the largest face. For local and downloaded batches, count and skip blurry photos, keep any existing record and portrait for that ID, and continue.
- General photo capture, feature extraction, search, comparison and liveness keep their existing behavior. Importing an existing feature code skips scoring.

Apply photo orientation first. Each SDK has one active static-image job and room for four waiting jobs. Submit batch photos one at a time. Photo APIs require no camera permission and perform no liveness check.

`RgbaImage` describes tightly packed RGBA8888, with at least `width * height * 4` bytes in `data`. Constructing it does not copy pixels; the static-image SDK calls snapshot the input before returning a Promise. `alignedRgba` contains RGBA bytes, not a `PixelMap`; use `alignedSide` for both display dimensions.

**Camera progress and cancellation**

Read `progress.stage` in `onProgress`. Guided enrollment requires one qualifying face by default. Once size and pose qualify, the SDK checks stability using at least three face boxes from the last 500 ms. The window does not add a fixed 500 ms delay.

| Stage | How to respond |
|---|---|
| `FACE_UNSTABLE` | The face moved or the SDK needs more samples. Clear the countdown and ask the person to hold still. |
| `HOLD_STILL` | Show a 700 ms countdown and keep submitting frames. Movement can reset the countdown. |
| `FACE_TOO_BLURRY` | The capture fell below the threshold. Ask the person to hold still, clear the countdown and keep feeding the same request. Starting with the next frame, the SDK checks the face, pose and stability again before a new full countdown. |

After a blurry capture, the SDK holds back the unstable-face and hold-still prompts for 800 ms. Sampling and the countdown continue. Show other guidance, results and timeouts as soon as they arrive.

When scoring is enabled, the SDK checks only the captured frame, once per countdown. Preview and countdown frames are never scored. A blurry capture produces only a progress callback. The SDK skips feature extraction and delivers no result for that capture. There is no need to call `startCameraCapture` again or schedule retries. Ask for confirmation after `onResult` and save that result without rescoring.

Guided enrollment has no default timeout or attempt limit. If blur persists, suggest checking focus or lighting. Call `request.cancel()` when the user leaves and release the camera in your app.

Camera enrollment delivers a `FaceFlowResult`. When you request an aligned image, the SDK also provides the full scene from the same sample as the 333×333 aligned crop through `frameJpeg`, `frameWidth`, and `frameHeight`. All five platforms use the shared Core encoder at quality 95, preserving aspect ratio without upscaling and limiting both dimensions to 720. Feature-only output, missing images or encoding failures return undefined/0 without changing features or the business result. The public JPEG owns an independent copy; no files or image history are created. Static `FaceCaptureResult` objects leave these three fields undefined/0.

After startup succeeds, use `request = result.requireValue()` to keep the `FaceRequest`. Read the final result in `listener.onResult`.

### Liveness and 1:1 verification

Static comparison and camera verification both require the feature and comparison grant. Enabling passive liveness or requesting any action requires RGB liveness. Standalone liveness runs a passive check after any selected actions. For 1:1 verification, the passive liveness setting controls this step.

Start `liveness().startCameraLiveness(config, listener)` or `verification().startCameraVerification(config, listener)`, then keep sending camera frames. If you already have both face features, `verification().compare(left, right)` returns a similarity score from 0 to 1. It measures how close the features are.

| Parameter | Range and default | Purpose |
|---|---|---|
| `referenceFeature` | Required for 1:1 verification | The enrolled face feature. |
| `threshold` | Recommended 0.75–0.85; default 0.80 | Minimum 1:1 similarity. A completed comparison below this threshold returns a mismatch. |
| `rgbLivenessThreshold` | 0.80–0.99, default 0.88 | Applies to standalone liveness and 1:1 with passive liveness enabled. Equality passes. Setting it does not enable liveness. |
| `actions` | 0–4 actions, empty by default | An empty action list still runs passive liveness in the liveness flow. |
| `silentLivenessEnabled` | Boolean, off by default for 1:1 verification | Also requires passive liveness when enabled. |
| `allowMultipleFaces` | Boolean, off by default | Controls whether the flow accepts more than one face in view. |
| `actionTimeoutMillis` | 2,000–30,000 ms, default 3,000 ms | Time budget per action. |
| `faceAcquisitionTimeoutMillis` | 1,000–60,000 ms, default 10,000 ms | Time to find the first usable face. |

`actions` run in order and may repeat: `SHAKE_HEAD`, `NOD_HEAD`, `BLINK`, `MOUTH_OPEN`. With no actions and `silentLivenessEnabled=false`, 1:1 checks identity without liveness. `FaceFlowResult.isPassed()` indicates acceptance; undefined `similarity` or `livenessScore` means unavailable, not zero. Aligned pixels and `frameJpeg` are optional; `frameWidth` and `frameHeight` are JPEG pixel dimensions, or zero without an image.

The recommended similarity range is 0.75–0.85, with 0.80 as the default configuration value. The 1:1 and feature-query APIs accept 0–1; camera search accepts only 0.75–0.85.

Set the RGB liveness threshold separately for standalone liveness and for 1:1 verification. After discarding the highest and lowest of seven scores, the average of the other five must meet the threshold. Identity matching, camera search and infrared checks have separate thresholds.

These examples set the liveness threshold to 0.92 for each flow and keep the 1:1 identity threshold at 0.80. Omit `rgbLivenessThreshold` to use the default of 0.88.

```ts
const live = new FaceLivenessConfig([], 3000, 10000, false, false, 0.92);
const combined = new FaceVerificationConfig(
  referenceFeature, 0.80, true, [], 3000, 10000, false, false, 0.92);
```

The liveness and verification `onResult` callback carries both acceptance and rejection. Check `outcome` first. Read similarity or liveness scores only when present. For standalone infrared liveness, call `await sdk.liveness().evaluateInfrared(frame, threshold)` with a real GRAY8 infrared frame, its face box, and a required threshold calibrated on the target camera (recommended 0.80–0.99, starting at 0.90; the API accepts values greater than 0 and at most 1).

Wait for a successful `HiFaceResult<FaceRequest>` from the start call before feeding frames.

### Face library and search

Saving face features and searching require both the feature and search grants. The same grants cover both photo and camera search. To search without liveness, set `needsLiveness` to `false`. Passive RGB checks require RGB liveness.

Open an independent library with `await HiFaceSdk.openSearchDatabase(context)`. Use `saveFeature` or `saveFeatures` to add or update by Face ID. Save 1–1,000 records per batch. Use `search` to query by a face feature. `list` and `listRecent` return metadata, and `listFeatures` pages through records with features. Close an explicitly opened library when finished. Await writes before closing the database.

Each distinct Face ID counts as one record. Before importing a batch, check `maximumGalleryEntries` for the current gallery limit. If the gallery already exceeds the default, you can still search it and update existing IDs. An explicit quota applies to both searches and feature writes.

Saving an existing Face ID replaces its feature, timestamp, group and tag. An omitted group or tag is saved as an empty string. For repeated IDs in a batch, the last entry supplies these four fields regardless of timestamp. Every entry must be valid. A validation or write failure rolls back that batch and preserves earlier commits. `contains` reports existence, `get` returns `NOT_FOUND` if absent, and `delete` reports whether a record was removed.

`deleteFeatures` accepts 1–1,000 nonempty IDs per batch. Duplicate and missing IDs do not increase the count. `deleteByGroup` requires an exact, nonempty group name. `clearAll()` removes all records in the current library and keeps the connection open. Each call is atomic and returns the number of records removed.

Pagination uses `offset` from 0–2,147,483,647 (default 0) and `limit` from 1–1,000 (default 100). `list` and `listFeatures` sort by Face ID; `listRecent` sorts newest first. `updateTimeMillis` is a nonnegative safe integer in Unix milliseconds; the default 0 uses the current time. Explicitly close independent connections; closing the SDK does not replace that step.

**Face records and filters**

| Field | UTF-8 length and default | Purpose |
|---|---|---|
| Face ID (`faceId`) | Required, 1–1024 UTF-8 bytes | A case-sensitive ID assigned by your app and unique across the library. Reusing it in another group updates the same record. |
| `group` | Optional, at most 1024 bytes (UTF-8), empty by default | A group such as `building-A`. Queries match it exactly. Use an empty string for any group. |
| `tag` | Optional, at most 1024 bytes (UTF-8), empty by default | A label such as `staff`. Queries match it exactly. Use an empty string for any tag. |
| `extra` | Optional, at most 1024 UTF-8 bytes, empty on new records by default | Application text, such as an employee ID (`staff-001`), a nickname (`Lin`) or a JSON string. It has no effect on filtering, similarity scores or ranking. |

Each field has its own **1024-byte UTF-8 limit**. Use valid UTF-8 without embedded NULs. For example, a three-byte character repeated 341 times uses 1023 bytes. A 342nd copy exceeds the limit. The SDK rejects oversized input without truncating it.

When both filters are supplied, both must match. With neither filter, search the whole library.

**Saving, updating and reading `extra`**

To store both an employee ID and a nickname, serialize them as a JSON string such as `{"staffId":"staff-001","nickname":"Lin"}` (40 UTF-8 bytes). The 1024-byte limit applies to the entire string, including keys, quotes, punctuation and spaces. In ArkTS, import `util` from `@kit.ArkTS` and count bytes with `util.TextEncoder.create('utf-8').encodeInto(extra).length`.

The SDK treats `extra` as plain text. To change just the nickname, parse the current value in your app and write back the complete updated JSON string.

Pass `extra` as the sixth argument to `saveFeature`. For `saveFeatures`, the sixth argument to `FaceSearchFeatureEntry` is `featureSpaceId` and the seventh is `extra`.

Omit `extra` or pass `undefined` to keep the existing value. A new record defaults to an empty string. Pass `""` to clear it. For repeated IDs in a batch, the last explicitly supplied `extra` string wins, including `""`.

For `updateMetadata`, supply at least one of `group`, `tag` or `extra`. Use `undefined` to keep a field and `""` to clear it. This example updates `extra` on an existing record and sets its timestamp to the current time. The feature, group and tag stay unchanged.

```typescript
const updated = await database.updateMetadata('face-001', undefined, undefined, 0, 'staff-001');
```

Check `updated.isSuccess()` before using the result.

Read `.extra` on records from `get`, `list`, `listRecent` and `listFeatures`. For a feature search hit, use `match.entry.extra`. Live camera results omit `extra`. Look up the matched Face ID to get the current record.

**Query by an existing feature (`FaceSearchConfig`)**

| Parameter | Range and default | Purpose |
|---|---|---|
| `topK` | 1–100, default 1 | Maximum number of matches returned. |
| `threshold` | Recommended 0.75–0.85; default 0.80 | Applies to feature queries. Returns records at or above the threshold, or an empty list. Camera search uses the separate range below. |

Use `search().startCameraSearch(config, listener)` for continuous search. It manages its own library connection.

| Continuous search parameter | Range and default | Purpose |
|---|---|---|
| `mode` | `SINGLE_FACE` / `MULTI_FACE`; default `SINGLE_FACE` | Single-face mode selects the largest face. Multi-face mode processes up to `maxFacesPerFrame` faces. |
| `needsLiveness` | `true` / `false`; default `true` in single-face mode and `false` in multi-face mode | Enables RGB passive liveness. Multi-face mode rejects `true`. |
| `rgbLivenessThreshold` | 0.80–0.99, default 0.88 | Single-face RGB liveness only. Equality passes. This value does not enable liveness. |
| `returnFrameJpeg` | Defaults to `false` | Set to `true` to request a terminal JPEG. With images off, search skips scene resizing and encoding and still returns the original frame coordinates. |
| `quality` | Defaults to `undefined` | Optional for 1:N only. M:N rejects quality options. |
| `threshold` | 0.75–0.85 inclusive, default 0.80 | Camera-search identity threshold. Similarity must be at least this value; required liveness must also pass. |
| `searchIntervalMillis` | 100–6,000 ms, default 100 ms | Only a successful match delays the next search. Detection continues. Values below 100, including 0, become 100. Values above 6,000 become 6,000. |
| `searchTimeoutMillis` | 1,000–15,000 ms, default 3,000 ms | Time budget per round from the first selected face. Values below 1,000, including 0, become 1,000. Values above 15,000 become 15,000. |
| `maxFacesPerFrame` | 1–5, default 3 | Face limit in multi-face mode. Single-face mode selects the largest face. |

**Single-face search quality**

Only 1:N accepts `quality`. Omit the configuration for M:N even if all five options are off. See the enrollment table for fields and units. The SDK measures requested values on scored frames and on final frames with a face. It skips detection-only previews and the interval after a match. Quality works without JPEG output and leaves match and liveness thresholds unchanged.

The SDK estimates eye openness from eye geometry. Both eyes and pose share one model run per measured frame. Leave both options off to skip that model.

```typescript
const quality = new FaceSearchQualityConfig(true, true, true, true, true);
const config = new FaceSearchSessionConfig(FaceSearchMode.SINGLE_FACE, '', '', true,
  0.80, 100, 3000, 3, 0.88, false, quality);
```

When quality is off, `face.quality` is `undefined`. An unrequested or unavailable value is `undefined`. Each eye can be missing independently.

In `onResult`, read both eyes from `FaceSearchResult`. Keep these values with the result frame, which can precede the latest `onFrame` preview.

```typescript
const faces = result.frame.faces;
if (faces.length > 0) {
  const eyes = faces[0].quality?.eyeOpenScore;
  const left = eyes?.left;
  const right = eyes?.right;
}
```

**Which frame is returned on timeout?**

When the gallery has candidates and the session is outside the interval after a match, the timer starts with the first selected face. Waiting for a face does not count. Retrying a match does not restart the timer. A frame with no faces ends the active round.

`TIMEOUT` preserves matches completed before the deadline. Otherwise it returns the whole frame with the highest valid similarity in the round. Ties favor the newer frame. If no score is available, it returns the timeout frame. Multi-face results keep all selected faces from one frame. The result may precede the live preview. Use `frame.frameId` to associate boxes, scores and the optional JPEG.

A valid similarity requires a lookup completed before the deadline and, if enabled, a passing liveness check on that frame. A measured zero counts.

For example, suppose the threshold is 0.80 and the only valid scores are 0.76 and 0.71. On timeout, the SDK returns the 0.76 frame without a face ID. Any requested measurements come from that frame.

**How to recognize a new match**

Check the end reason first. Only `FaceSearchEndReason.MATCH_FOUND` and `FaceSearchEndReason.TIMEOUT` can contain valid matches. Check `thresholdPassed` for each face before using its identity. Only `FaceSearchEndReason.MATCH_FOUND` starts the interval after a match.

For example, set `searchIntervalMillis` to `5000`. Keep submitting frames after a match so detection continues. A frame marked `FaceSearchStage.SUCCESS_INTERVAL` has no new lookup result. Do not use it to record another check-in or grant access again. Search resumes on the next eligible frame after the interval.

Await startup and check the result before retaining the `FaceRequest` or `FaceSearchSession`. If the page or SDK has changed, cancel or close the returned handle. `setConfig()` updates settings and invalidates old results. Use `onFrame` for display and `onResult` for decisions. A runtime error pauses search. Fix the cause before calling `resume()`.

With liveness enabled, search asks the user to move back if the face box exceeds 70% of the oriented frame width or height. Searches without liveness retain their existing size rules.

The Demo draws each box at the latest detected position. During the success interval, a green box and its score can persist for up to one second from the original score if consecutive detections are at most 300 ms apart and the boxes correspond unambiguously. Moving the box alone leaves the result card unchanged. A new decision replaces the old result. Losing the face or an ambiguous association clears the previous score. Boxes disappear after 1.2 seconds without a frame. Always use `onResult` for business decisions.

Check `endReason` first. `SPOOF_DETECTED` ends the round before feature extraction and lookup. The result retains the liveness score without an identity or similarity. `frameId` identifies one camera sample. `frameJpeg` is an optional full scene from the terminal sample. Use the original frame size to map its face boxes.

Store returned features as-is. When changing to an incompatible model, re-extract features from the original photos and reimport them. The host app handles consent, protection, and deletion of photos and features.

Await a successful `HiFaceResult<FaceSearchSession>` and use the session to pause, resume or close the search.

**Switching after check-in**

`onResult` marks the end of one round. `pause()` still reserves the camera flow. To avoid `BUSY` (1401), stop sending frames and call `faceSearchSession.close()` before starting camera enrollment, standalone liveness or 1:1 verification on the same SDK instance. After completion or cancellation, call `startCameraSearch` for a new session.

## Errors and cleanup

Wait for `whenReady()` after creation. Check `HiFaceResult.isSuccess()` before reading `requireValue()` or `requireError().code`. Invalid constructor arguments throw `Error`. Keep the SDK in a regular field outside ArkUI observed state, and close it on teardown.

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

Retain YUV input until its frame Promise completes; static RGBA snapshot timing is described above. Camera `FaceRequest.cancel()` only cancels the SDK flow, not CameraKit, preview or frame buffers. Static tasks return Promises without a cancellation handle; discard stale results at the page boundary. On exit, stop submission, cancel/close flows and processors, wait for accepted frames, then release camera resources. Close the SDK and independently opened databases separately.

The current model does not support face recognition for people under 12. Financial use is prohibited. Outdoor face search requires a camera with a wide dynamic range greater than 105 dB.
