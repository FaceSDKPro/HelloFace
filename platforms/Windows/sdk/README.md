**English** | [简体中文](README.zh-CN.md)

# HiFace Windows SDK · 0.8.80


## Quick start

Use Windows 10/11 x64, the Visual Studio 2022 Desktop C++ tools and CMake 3.22.1+. Run from the SDK directory in PowerShell:

```powershell
cmake -S ../examples -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="$PWD"
cmake --build build --config Release --target hiface_model_consumer
./build/bin/Release/hiface_model_consumer.exe
```

[model_consumer.cpp](../examples/model_consumer.cpp) loads the built-in CPU models and runs detection on a blank image. It prints `Built-in CPU models and blank RGBA detection passed without external model files` on success. The example build copies the DLLs next to the executable.

For your own project, set `CMAKE_PREFIX_PATH` to the SDK folder, call `find_package(HiFace 0.8.80 CONFIG REQUIRED COMPONENTS C)`, and link `HiFace::HiFace`. Configure the runtime once with `hiface_runtime_configure_v1`, create a session with `hiface_session_create_v1`, load the requested models with `hiface_windows_session_load_model_v1`, then call `hiface_session_prepare_loaded_models_v1`. Deploy the x64 DLLs in `bin/` alongside your executable and include your application's CRT.

## API reference

See `include/hiface/hiface_c_api.h` and the platform header for signatures and structures. Initialize each `struct_size` field with `sizeof(...)` and set `api_version` to `HIFACE_C_API_VERSION_V1` where present. With the C API, supply configuration values explicitly. The suggested values below are starting points.

Zero-initialize configurations, then explicitly fill required fields. Initialization and model loading are synchronous: run them on a worker and initialize each model report's `struct_size`. Process-wide settings cannot change after the first session is created.

| Configuration field | Range and suggested value | Purpose |
|---|---|---|
| `HiFaceRuntimeConfigV1.cpu_threads` | 0, 2, 4; suggested 0 | 0 selects automatically; keep the same setting throughout the process. |
| `HiFaceConfigV1.compute_mode` | `HIFACE_COMPUTE_CPU` | The delivered SDK uses the CPU. |
| `HiFaceConfigV1.enable_feature` | 0 or 1 | Enable and load feature capability for extraction, camera verification and search. |
| `HiFaceConfigV1.enable_landmark` | 0 or 1 | Enables detailed landmarks and action capability; also fill both thresholds below. |
| `HiFaceConfigV1.eye_closed_ear_threshold` | 0.05–0.45; suggested 0.18 | Blink threshold; ignored when landmark capability is off. |
| `HiFaceConfigV1.mouth_open_mar_threshold` | 0.05–0.80; suggested 0.22 | Mouth-open threshold; ignored when landmark capability is off. |

Load the detector first, then the feature model for feature extraction, camera verification and search, landmarks for detailed output and actions, and both passive-liveness models for RGB liveness. Enabling a capability does not load its model; check preparation after loading.

### Face detection

Use `hiface_session_process_rgba_v1` for photos and `hiface_session_process_camera_yuv420_v1` for camera frames. Provide the actual frame strides and rotation. On success, read the first `count` entries in `faces`. No faces sets `count=0`. Face boxes use top-left coordinates, width and height in pixels. Camera results refer to the rotated, unmirrored image.

| `HiFaceDetectionRequestV1` parameter | Range and suggested value | Purpose |
|---|---|---|
| `max_faces` | 1–10; start with 1 | Limits returned faces. Set `capacity` to at least this value. |
| `detailed_landmarks` | 0 or 1; start with 0 | Includes detailed landmarks and head angles when enabled with the corresponding model. |

`HiFaceFrameResultV1.faces` points to the caller's face array; set `capacity` to its length and initialize the result's `struct_size`. `pose_valid`, `mesh_valid` and `metrics_valid` independently indicate valid fields; zero values do not indicate validity. Head angles are in degrees. Input pixels and strides are borrowed only during the synchronous call.

The detection result contains face data and dimensions only. `image_width` and `image_height` give the full frame size in pixels after rotation, without preview mirroring. A 90° or 270° rotation swaps them. When `pose_valid` is set and the angles meet your criteria, call `hiface_yuv420_to_rgba_v1` or `hiface_yuv420_to_jpeg_v1` on the same `HiFaceYuv420FrameV1` before reusing its planes. Both convert the full frame synchronously at input resolution. Provide at least `width * height * 4` bytes for RGBA. JPEG quality ranges from 1 to 100. Copy any JPEG bytes you need to keep before the callback returns. The Windows C++ SDK also provides `CameraFrame::toRgba()` and `CameraFrame::toJpeg(95)` for owned copies.

### Face enrollment and photo capture

For still photos, resize the image proportionally before passing it to the SDK if either side exceeds 2048 pixels. The 100-pixel minimum face width and height for feature extraction apply after resizing.

Include `<hiface/hiface_result_envelope.h>`. Camera enrollment with an aligned image, liveness, and verification can return the full scene from the same terminal sample through `hiface_session_face_flow_copy_result_with_media_v1`. Read `HiFaceFlowMediaV1.jpeg`, `jpeg_size`, `width`, and `height`. The shared Core encodes JPEG at quality 95, preserving aspect ratio without upscaling and limiting both dimensions to 720. Missing images or encoding failures return NULL/0; features and the 333×333 aligned crop retain their existing result semantics. Bytes remain valid after stop or the next start; call `hiface_flow_media_release_v1` when finished. No files or image history are created. Static photos can return aligned images, features or both, without a camera frame JPEG.

#### Gallery enrollment and 1:1 reference photos

Initialize `HiFaceCaptureConfigV1` with `HIFACE_CAPTURE_ENROLLMENT_INIT`. The default `HIFACE_CAPTURE_BOTH` returns an aligned image and a feature. `HIFACE_CAPTURE_ALIGNED_ONLY` needs no feature model. `HIFACE_CAPTURE_FEATURE_ONLY` omits the aligned image and scene JPEG. Pass `NULL, 0` for omitted buffers. For example, a batch importer can request only the feature.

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

`min_sharpness` sets the minimum face sharpness score for enrollment. **The SDK filters out photos with a face sharpness score below this threshold.** A score at or above the threshold passes the sharpness check.

The default is `2`. The threshold accepts finite values in `[0, 6]`, including decimals. Higher values require sharper photos. Setting the threshold to `0` disables sharpness filtering. All other enrollment requirements still apply. Feature-only enrollment uses the same threshold.

Read the face box from `target.x/y/width/height` and measurements from `target.quality`. For the camera, set `flow.capture.quality` and read the same structure in `HiFaceFlowResultV1.capture`. All options default to off and `quality.requested` is 0. Use `HIFACE_CAPTURE_QUALITY_ALL` for all five. `quality.requested` records the requested options. Each `has_*` flag indicates whether a value is available. A missing eye score affects only that eye. Zero is a valid score.

| Option (combine with bitwise OR) | Fields in `quality` | Check before reading |
|---|---|---|
| `HIFACE_CAPTURE_QUALITY_DETECTION_CONFIDENCE` | `detection_confidence`, face detection confidence, 0–1 | `has_detection_confidence` |
| `HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE` | `left_eye_open_score` and `right_eye_open_score`, 0–1 per eye from the subject’s perspective | `has_left_eye` / `has_right_eye` |
| `HIFACE_CAPTURE_QUALITY_HEAD_POSE` | `pitch`, `yaw`, `roll` of the captured frame in degrees | `has_head_pose` |
| `HIFACE_CAPTURE_QUALITY_SHARPNESS` | `sharpness`, can exceed 6 | `has_sharpness` |
| `HIFACE_CAPTURE_QUALITY_BRIGHTNESS` | `brightness`, mean brightness in the central face region, 0–255 | `has_brightness` |

With `min_sharpness = 2`, a score below 2 still fails enrollment when sharpness output is off. Camera guidance still checks `max_pose_angle` when pose output is off. Set `min_sharpness` to 0 and request sharpness to score without filtering. Load `HIFACE_MODEL_LANDMARKS` for eye scores or pose on photos.

Scoring accounts for noise and motion blur. It leaves the portrait and the image used for feature extraction unchanged. Start with the default of 2 and test sharp, out-of-focus, motion-blurred and low-light images on your target devices before adjusting it.

- Only the largest valid face is checked. Save the feature only on `HIFACE_STATUS_OK`. On `HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY` you can inspect quality. Count and skip the image in local and downloaded batches and keep the existing record and portrait.
- General image capture, extraction, search, comparison, liveness and feature-code imports skip this enrollment check.

**Guided camera enrollment**

This example requests both an aligned image and a feature from a prepared `session`. Read `now_ms` and all subsequent frame timestamps in milliseconds from the same monotonic clock.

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

- For an image only, set `flow.mode` to `HIFACE_FLOW_GUIDED_CAPTURE` and `flow.capture.output` to `HIFACE_CAPTURE_ALIGNED_ONLY`. For a feature only, keep the mode shown above and set the output to `HIFACE_CAPTURE_FEATURE_ONLY`.
- If `flow.capture.output` and `flow.capture.min_sharpness` are both zero, the SDK chooses the output from the mode and still uses a threshold of 2. To disable filtering, keep a valid `output` and set `flow.capture.min_sharpness = 0`.
- Leave `flow.has_max_pose_angle` at zero for the 18° default. Set it to `1` to specify `flow.max_pose_angle` in degrees for guided camera enrollment only. The limit applies to the absolute value of pitch, yaw and roll separately, including the endpoints. Supply a finite number. The SDK clamps values below 15 (including an explicit zero) to 15 and values above 30 to 30, preserving decimals in between.
- The example sets `HIFACE_CAPTURE_FRONTAL_HOLD_MS` (700 ms) explicitly. In C, `frontal_hold_ms = 0` skips the hold duration. The face still has to be stable.

After startup succeeds, keep calling `hiface_session_process_camera_yuv420_v1`. By default the SDK requires one qualifying face and at least three face boxes from the last 500 ms to assess stability. Read `out_event.kind` and `out_event.stage` to update the UI.

| Progress or result | How to respond |
|---|---|
| `HIFACE_STAGE_FACE_UNSTABLE` | The face moved or more samples are needed. Clear the countdown. |
| `HIFACE_STAGE_HOLD_STILL` | Show the countdown for `frontal_hold_ms`. When enabled, scoring runs once on the frame captured at the end of the hold. |
| `HIFACE_STAGE_FACE_TOO_BLURRY` | This is a `HIFACE_FLOW_EVENT_PROGRESS` event. Show a blur prompt, clear the countdown and keep feeding the same request. Starting with the next frame, the SDK checks the face, pose and stability again before a new full countdown. No feature is extracted and there is no result to copy. |
| `HIFACE_FLOW_EVENT_RESULT_AVAILABLE` | Copy the result and check `outcome`. Read `HiFaceFlowResultV1.capture` and the requested outputs only on `HIFACE_FLOW_OUTCOME_PASSED`. Save after confirmation without rescoring. |

After a blurry capture, the SDK holds back the unstable-face and hold-still prompts for 800 ms. Sampling and the countdown continue. Show other guidance, results and timeouts as soon as they arrive.

The example sets all timeouts to zero, so enrollment can continue indefinitely if the image stays blurry. There is no need to restart the flow or schedule retries. Call `hiface_session_face_flow_stop_v1` when leaving. If you set `final_capture_timeout_ms`, blur does not extend that deadline.

**Windows C++**

Use `auto config = hiface::FaceCaptureConfig::enrollment();` and set `config.output` and `config.minSharpness` as needed. The SDK filters out photos with a face sharpness score below `config.minSharpness`.

`maxPoseAngle` applies only to guided camera enrollment. The default is `18`, so pitch, yaw and roll must each stay within ±18°, including both endpoints. Pass a finite number in degrees. The SDK clamps values below 15 to 15 and values above 30 to 30, preserving decimals in between. Passing `0` sets a ±15° limit. Single-photo and batch imports ignore this parameter.

```cpp
auto config = hiface::FaceCaptureConfig::enrollment();
config.maxPoseAngle = 20.5f;
config.quality = HIFACE_CAPTURE_QUALITY_ALL;
client.startCameraCapture(config);
```

- With all options off, photo `quality` is `std::nullopt` and camera `quality()` returns `nullptr`. Read the box from the photo result or camera `metadata.capture`.
- For photos, call `client.captureImage(image, config)` and read `CaptureResult::quality` on success. Check `hiface::Error::status` on failure.
- For the camera, call `client.startCameraCapture(config)`. Inspect `FrameUpdate::event` after `client.process(frame)` and read `FlowResult::quality()` from `FrameUpdate::result` on success. Call `client.cancelFlow()` when leaving.
- The C++ default hold is 700 ms. To customize it, set `FlowOptions::capture` and `frontal_hold_ms` before calling `beginFlow`. The Windows Demo uses 1000 ms.

**Cancelling a camera frame**

For detection, search and one-shot flows, call `client.process(frame, is_current)`. Record the page generation when queuing the frame and have `is_current()` compare it with the current generation. The worker may call it several times. Keep the check fast and avoid calling the same `Client` from it.

If the check returns `false`, the client discards the entire frame update and returns a `FrameUpdate` with only `cancelled = true`. It ends any active capture, liveness or verification flow and restores the previous search settings. Cancelling a single search frame leaves continuous search enabled. SDK errors are still reported as usual.

If no more frames will arrive, call `client.cancelFlow()` on the owning thread. When posting results to the UI, check the page generation again before displaying them.

#### General photo capture

- `hiface_session_capture_rgba_v1` returns an aligned image, a feature, or both for the largest face. No face and a face that is too small return `HIFACE_STATUS_IMAGE_NO_FACE` and `HIFACE_STATUS_IMAGE_FACE_TOO_SMALL`, respectively.
- `hiface_session_capture_faces_rgba_v1` handles multiple faces. Supply a capacity of 1–10 and check each face's status. No faces is a successful `count=0`.
- For guided capture, save features only after the user confirms enrollment.

In C, the capture mode and output buffers control feature extraction. Photo capture does not check liveness.

- To get a face feature code, supply `out_feature` (`out_features` for multiple faces) for photos or use `HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE` for guided capture. On success, pass each face's floating-point values to `hiface_feature_encode_text_v1`.
- For aligned images only, supply preview buffers. Pass `out_feature=NULL` and `out_feature_count=0` for one face or `out_features=NULL` for multiple faces. For guided capture, use `HIFACE_FLOW_GUIDED_CAPTURE`.

For general C++ photo capture, `include_feature` controls whether the SDK extracts a face feature code from the photo.

- `true` extracts the code. `client.capture(image, true)` returns a `CaptureResult` with the aligned image in `preview`, the face feature code in `text` and floating-point values in `feature`. `captureFaces` provides the same feature fields for each successful capture.
- `false` (default) skips extraction. `client.capture(image)` still returns the aligned image, `text` is empty and `feature` is `std::nullopt`.

Feature capacity is measured in `HIFACE_FACE_FEATURE_DIMENSION` float elements; preview capacity is `HIFACE_ALIGNED_PREVIEW_RGBA_BYTES` bytes. To omit previews, pass `NULL/0`.

### Liveness and 1:1 verification

Static comparison and camera verification both require the feature and comparison grant. Enabling passive liveness or requesting any action requires RGB liveness. Standalone liveness runs a passive check after any selected actions. For 1:1 verification, the passive liveness setting controls this step.

When you enable `FlowOptions::recordVideo` or `record_video`, delete recordings promptly after use. After each successful save, the Demo deletes recordings in its dedicated folder that were last modified more than 31 days ago. Your app is responsible for deleting any copies it saves elsewhere.

Choose a mode with `hiface_session_face_flow_start_v1` and keep feeding frames. Use `HIFACE_FLOW_ACTION_LIVENESS` for standalone passive or action liveness, `HIFACE_FLOW_FACE_VERIFICATION` for 1:1, and `HIFACE_FLOW_FACE_AUTHENTICATION` for 1:1 with passive liveness. Compare two existing features with `hiface_feature_compare_v1` to get a similarity score from 0 to 1.

| `HiFaceFlowConfigV1` parameter | Range and suggested value | Purpose |
|---|---|---|
| `action_count` | 0–4; enrollment requires 0 | Action count. Standalone liveness with 0 actions still runs passive liveness. |
| `verification_threshold` | Recommended 0.75–0.85; use 0.80 explicitly | A completed comparison below this score returns a mismatch. Also supply `verification_reference` and the reference feature length for verification. |
| `rgb_liveness_threshold` | 0.80–0.99, default 0.88. In C, 0 selects the default | Applies to standalone liveness and 1:1 with passive liveness enabled. Equality passes. Setting it does not enable liveness. |
| `action_timeout_ms` | Suggested 3,000 ms | Per-action timer; zero or less disables it. |
| `face_acquisition_timeout_ms` | Suggested 10,000 ms | Initial face acquisition timer; zero or less disables it. |
| `face_lost_timeout_ms` | Suggested 300 ms; zero or less disables it | Wait after the selected face leaves the frame. |
| `multiple_faces_allowed` | 0 or 1; suggested 0 | Allows additional faces; it does not provide cross-frame identity tracking. |
| `multiple_faces_timeout_ms` | Suggested 500 ms; zero or less disables it | Wait while multiple faces remain when they are disallowed. |
| `final_capture_timeout_ms` | Greater than 0 except for guided enrollment | Allow 4,000 ms for standalone liveness and all 1:1 verification modes. |
| `min_face_size_pixels` | Finite and greater than 0; suggested 100 px | Minimum capture face width and height; final verification may still sample smaller faces. Explicitly required. |
| `frontal_hold_ms` | At least 0, suggested 1,000 ms | Passive liveness schedules seven samples over this duration after a 400 ms frontal hold. For 1:1 verification with passive liveness and no actions, the schedule spans at least 1,150 ms. The earliest possible completion is 1,550 ms after the first eligible frontal frame. |

The final stage of 1:1 verification lasts up to four seconds by default. Pitch, yaw and roll must each be within ±25° (inclusive) for all seven passive liveness samples. During identity-only comparison, these limits guide prompts only.

Use a prepared `session`. Read `now_ms` in milliseconds from the same monotonic clock used for subsequent frames. This example sets the RGB liveness threshold to 0.92. Leave `rgb_liveness_threshold` at zero to use 0.88.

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

Check `out_event.kind` as well as the frame return status: read `flow_status` on `HIFACE_FLOW_EVENT_ERROR`, and copy a terminal result on `HIFACE_FLOW_EVENT_RESULT_AVAILABLE`. An `OK` frame call does not imply flow acceptance. The `HIFACE_FLOW_RESULT_HAS_FEATURE`, `HIFACE_FLOW_RESULT_HAS_PREVIEW`, `HIFACE_FLOW_RESULT_HAS_LIVENESS` and `HIFACE_FLOW_RESULT_HAS_SIMILARITY` flags independently indicate available data.

Pass a null output buffer and zero capacity to `hiface_session_face_flow_copy_frame_v1` to query dimensions. With an image it returns `RESOURCE_EXHAUSTED`; allocate `width * height * 4` bytes and copy the same result again. Without an image it returns `OK` with zero dimensions. This capacity query is not an allocation failure. Call `hiface_session_face_flow_stop_v1` after consuming the result or to cancel; cancellation does not produce an accepted result.

For identity matching, the recommended similarity range is 0.75–0.85. The 1:1 and feature-query APIs accept 0–1. Camera search accepts only 0.75–0.85. In C, set `verification_threshold` explicitly to 0.80 to match the default in the high-level APIs.

Set the RGB liveness threshold separately for standalone liveness and for 1:1 verification. After discarding the highest and lowest of seven scores, the average of the other five must meet the threshold. Identity matching, camera search and infrared checks have separate thresholds. In C++, set `FlowOptions.rgb_liveness_threshold` to a value from 0.80 to 0.99. It defaults to 0.88.

Read `outcome` with `hiface_session_face_flow_copy_result_v1`, and check `flags` before using optional scores or data. For standalone infrared liveness, load the IR model with `hiface_windows_session_load_model_v1`, then call `hiface_session_evaluate_infrared_liveness_v1` with a real GRAY8 IR frame, its face box, and a required threshold calibrated on the target camera (recommended 0.80–0.99, starting at 0.90; the API accepts values greater than 0 and at most 1).

### Face library and search

Saving face features and searching require both the feature and search grants. The same grants cover both photo and camera search. To search without liveness, set `need_liveness=0` or `SearchOptions.liveness=false` in C++. Passive RGB checks require RGB liveness.

Open the library with `hiface_search_open_v1` and save 1–1,000 records per batch with `hiface_search_upsert_v1`. Saving an existing Face ID replaces its feature, timestamp, group and tag. A `NULL` group or tag is saved as an empty string. For repeated IDs in a batch, the last entry supplies these four fields regardless of timestamp. Every entry must be valid. A validation or write failure rolls back that batch and preserves earlier commits.

Each distinct Face ID counts as one record. Before importing a batch, check `maximum_gallery_entries` for the current gallery limit. If the gallery already exceeds the default, you can still search it and update existing IDs. An explicit quota applies to both searches and feature writes.

An insert that exceeds the applicable default or the SDK maximum returns `HIFACE_STATUS_GALLERY_FULL`. Exceeding an explicit quota within the SDK maximum returns `HIFACE_STATUS_RESOURCE_EXHAUSTED`. Both errors roll back the entire batch.

Pagination uses an `offset` starting at 0 and a `limit` of 1–1,000. Ordinary and feature lists sort by ID. Recent lists return metadata only, newest first. The C++ adapter's `Database::list` throws `std::invalid_argument` if both `features` and `recent` are true.

`update_time_ms` uses Unix milliseconds. Zero selects the current time and negative values are invalid.

`hiface_search_delete_features_v1` accepts 1–1,000 nonempty IDs per batch. Duplicate and missing IDs do not increase the count. `hiface_search_delete_by_group_v1` requires an exact, nonempty group name. `hiface_search_clear_all_v1` removes all records in the current library and keeps the connection open. Each call is atomic and reports the number of records removed through `out_deleted`.

When requested, C capture returns floating-point features. Before saving, use `hiface_feature_encode_text_v1` with `HIFACE_FEATURE_TEXT_BUFFER_SIZE` capacity and preserve the returned text. Queries take float arrays; decode stored text with `hiface_feature_decode_text_v1` using `HIFACE_FACE_FEATURE_DIMENSION` elements. Set a write record's `feature_space_id` with `HIFACE_FEATURE_SPACE_ID`, rather than spelling its value yourself.

**Face records and filters**

| Field | UTF-8 length and default | Purpose |
|---|---|---|
| Face ID (`face_id`) | Required, 1–1024 UTF-8 bytes | A case-sensitive ID assigned by your app and unique across the library. Reusing it in another group updates the same record. |
| `group` | Optional, at most 1024 bytes (UTF-8), empty by default | A group such as `building-A`. Queries match it exactly. Use `NULL` or an empty string for any group. |
| `tag` | Optional, at most 1024 bytes (UTF-8), empty by default | A label such as `staff`. Queries match it exactly. Use `NULL` or an empty string for any tag. |
| `extra` | Optional, at most 1024 UTF-8 bytes, empty on new records by default | Application text, such as an employee ID (`staff-001`), a nickname (`Lin`) or a JSON string. It has no effect on filtering, similarity scores or ranking. |

Each field has its own **1024-byte UTF-8 limit**. Use valid UTF-8 without embedded NULs. For example, a three-byte character repeated 341 times uses 1023 bytes. A 342nd copy exceeds the limit. The SDK rejects oversized input without truncating it. The trailing NUL of a C string is excluded from the limit. Check for embedded NULs before passing the string to C.

When both filters are supplied, both must match. With neither filter, search the whole library.

**Saving, updating and reading `extra`**

To store both an employee ID and a nickname, serialize them as a JSON string such as `{"staffId":"staff-001","nickname":"Lin"}` (40 UTF-8 bytes). The 1024-byte limit applies to the entire string, including keys, quotes, punctuation and spaces. For UTF-8 text with no embedded NULs, use `strlen(extra)` in C or `size()` on a C++ `std::string`.

The SDK treats `extra` as plain text. To change just the nickname, parse the current value in your app and write back the complete updated JSON string.

`hiface_search_upsert_v1` omits `extra`. To write it, call `hiface_search_upsert_with_extra_v1` with an `extras` array of `count` strings in record order.

Pass `NULL` for the array or an individual element to keep the existing value. A new record defaults to an empty string. Pass `""` to clear it. For repeated IDs in a batch, the last explicitly supplied `extra` string wins, including `""`.

Pass at least one of `group`, `tag` or `extra` to `hiface_search_update_metadata_with_extra_v1`. Use `NULL` to keep a field and `""` to clear it. This example updates `extra` on an existing record and sets its timestamp to the current time. The feature, group and tag stay unchanged.

```c
HiFaceStatus status = hiface_search_update_metadata_with_extra_v1(
    database, "face-001", NULL, NULL, "staff-001", 0);
```

Check that `status` is `HIFACE_STATUS_OK`.

Use `hiface_search_results_get_with_extra_v1` for ID lookups, paginated lists and feature search hits. On success, `*out_extra` points to text owned by the results, or an empty string if unset. Copy the text before calling `hiface_search_results_destroy_v1` if you need to keep it. Live camera results omit `extra`. Call `hiface_search_get_v1` with the matched Face ID to fetch the current record.

In Windows C++, `Database::save` uses `Person::extra`. Use `std::nullopt` to omit the value and `""` to clear it. To change only this field, call `database.updateExtra("face-001", "staff-001")`. Read `person.extra` after `get` or `list`, and `match.entry.extra` after a feature search.

**Query by an existing feature (`hiface_search_query_v1`)**

| Parameter | Range and suggested value | Purpose |
|---|---|---|
| `top_k` | Required; 1–100; start with 1 | Maximum number of matches returned. |
| `threshold` | Required; recommended 0.75–0.85; start at 0.80 | Feature-query similarity threshold. Returns records at or above it, or a successful empty result. Camera search uses the separate range below. |

Start continuous search with `hiface_session_search_start_v1`. Use one monotonic clock and run prepare → resolve → complete → read → destroy for each frame.

| `HiFaceSearchCameraConfigV1` parameter | Range and suggested value | Purpose |
|---|---|---|
| `multi_face` | 0 or 1; suggested 0 | 0 selects the largest face. 1 processes multiple faces, up to `max_faces`. |
| `need_liveness` | 0 or 1; suggested 1 for single-face mode | 1 enables RGB passive liveness; 0 disables it. Multi-face mode requires 0. |
| `rgb_liveness_threshold` | 0.80–0.99, 0 selects 0.88 | Single-face RGB liveness only. Equality passes. This value does not enable liveness. |
| `return_frame_jpeg` | Defaults to `0` | Set to `1` to request a terminal JPEG. With images off, search skips scene resizing and encoding and still returns the original frame coordinates. |
| `quality` | Defaults to `0` | Optional for 1:N only. M:N rejects quality options. |
| `threshold` | Required; 0.75–0.85 inclusive; suggested 0.80 | Camera-search identity threshold. Similarity must be at least this value; required liveness must also pass. |
| `max_faces` | 1–5; start with 3 for multi-face search | Limits faces per frame in multi-face mode. Single-face mode selects the largest face. |
| `interval_ms` | 100–6,000 ms, default 100 ms | Only a successful match delays the next search. Detection continues. Values below 100, including 0, become 100. Values above 6,000 become 6,000. |
| `timeout_ms` | 1,000–15,000 ms, default 3,000 ms | Time budget per round from the first selected face. Values below 1,000, including 0, become 1,000. Values above 15,000 become 15,000. |

**Single-face search quality**

Only 1:N supports quality measurements. Set `quality` to 0 for M:N. The `HIFACE_SEARCH_QUALITY_*` flags correspond to the five enrollment options above and use the same `has_*` checks. The SDK measures requested values on scored frames and on final frames with a face. It skips detection-only previews and the interval after a match. Quality works without JPEG output and leaves match and liveness thresholds unchanged.

The SDK estimates eye openness from eye geometry. Both eyes and pose share one model run per measured frame. Leave both options off to skip that model.

```cpp
hiface::SearchOptions options;
options.quality = HIFACE_SEARCH_QUALITY_DETECTION_CONFIDENCE |
                  HIFACE_SEARCH_QUALITY_EYE_OPEN_SCORE |
                  HIFACE_SEARCH_QUALITY_HEAD_POSE |
                  HIFACE_SEARCH_QUALITY_SHARPNESS |
                  HIFACE_SEARCH_QUALITY_BRIGHTNESS;
client.configureSearch(options);
```

For C, combine the same flags in `HiFaceSearchCameraConfigV1.quality`. Check `face_count` and the individual `has_*` fields, including each eye separately. Load `HIFACE_MODEL_LANDMARKS` before requesting eyes or pose in C.

Read the round result from the `hiface::FrameUpdate update` returned by `client.process(frame)`.

```cpp
if (update.end_reason != HIFACE_SEARCH_END_NONE && !update.faces.empty()) {
    const auto& q = update.faces.front().quality;
    std::optional<float> left, right;
    if (q.has_left_eye) left = q.left_eye_open_score;
    if (q.has_right_eye) right = q.right_eye_open_score;
}
```

**Which frame is returned on timeout?**

When the gallery has candidates and the session is outside the interval after a match, the timer starts with the first selected face. Waiting for a face does not count. Retrying a match does not restart the timer. A frame with no faces ends the active round.

On timeout, the SDK retains matches completed before the deadline. Otherwise, `HIFACE_SEARCH_END_TIMEOUT` returns the whole frame with the highest valid similarity in this round. Ties favor the newer frame. If no score is available, the timeout frame is returned. Use `frame_id` to associate boxes, scores and the optional JPEG. Multi-face results keep all selected faces from that frame. In C, read the batch before resolve for the live preview.

A valid similarity requires a lookup completed before the deadline and, if enabled, a passing liveness check on that frame. A measured zero counts.

For example, suppose the threshold is 0.80 and the only valid scores are 0.76 and 0.71. On timeout, the SDK returns the 0.76 frame without a face ID. Any requested measurements come from that frame.

**How to recognize a new match**

Check the end reason first. Only `HIFACE_SEARCH_END_MATCH_FOUND` and `HIFACE_SEARCH_END_TIMEOUT` can contain valid matches. Check `threshold_passed` for each face before using its identity. Only `HIFACE_SEARCH_END_MATCH_FOUND` starts the interval after a match.

In C++ search results, `FrameUpdate::matched` is true only for `HIFACE_SEARCH_END_MATCH_FOUND`. To include matches completed before a timeout, check `update.end_reason` and each face’s `threshold_passed`.

For example, set `interval_ms` to `5000`. Keep submitting frames after a match so detection continues. A frame marked `HIFACE_SEARCH_STAGE_SUCCESS_INTERVAL` has no new lookup result. Do not use it to record another check-in or grant access again. Search resumes on the next eligible frame after the interval.

Continue with resolve, complete and read only after prepare succeeds with a non-null batch. Destroy any created batch even if a later step fails. `end_reason == HIFACE_SEARCH_END_NONE` means the round is still running; do not accept from a provisional score. `image_width` and `image_height` are detection dimensions, while JPEG callback dimensions describe the output image; scale overlays accordingly.

`detected_count` counts all detections before face selection. `face_count` counts the returned boxes. The C++ sample exposes these as `FrameUpdate::detected_count` and `faces.size()`. The Demo keeps a confirmed score visible for up to one second while the same face moves. It stops carrying scores across frames when some detections are hidden or the boxes cannot be paired uniquely. Only use a fresh SDK result to confirm an identity.

With liveness enabled, search asks the user to move back if the face box exceeds 70% of the oriented frame width or height. Searches without liveness retain their existing size rules. In C++, use `SearchOptions.rgb_liveness_threshold` and `SearchOptions.return_frame_jpeg`.

Check `end_reason` first. Read scores when `has_similarity` or `has_liveness_score` indicates a value. A liveness rejection ends the round before feature extraction and lookup. The liveness score remains available. There is no similarity or identity. Requested quality and a scene JPEG may still be available. With `return_frame_jpeg=1`, call `hiface_session_search_copy_jpeg_v1` before submitting another frame or destroying the batch. Copy the bytes in the callback.

Store features as returned. When changing to an incompatible model, re-extract and reimport features from the original photos. Your application handles consent, protection and deletion of photos and features.

Read entries in order with `hiface_search_results_get_v1`, starting at index 0. Set `out_entry.struct_size` before each call. `NOT_FOUND` marks the end of the results, including index 0 for an empty result. On any other error, discard the partial results and propagate the status. `hiface_search_results_count_v1` also returns 0 when access is denied, so a count alone cannot distinguish an empty result from an authorization failure.

Entry strings and feature pointers are borrowed until result destruction. Copy anything you need to retain. Only a query's `score` represents similarity. A missing get returns `NOT_FOUND`; a query without matches returns `OK` and an empty result. `contains` and `delete` report existence/removal through their output values.

**Switching after check-in**

A match ends only one search round. With the C API, stop sending frames and call `hiface_session_search_stop_v1(session)` before starting camera enrollment, standalone liveness or 1:1 verification on the same session. Otherwise the new flow returns `HIFACE_STATUS_BUSY`. Call `hiface_session_face_flow_stop_v1(session)` after copying the result or to cancel, then restart search as needed.

In C++, `Client::beginFlow()` and `Client::startCameraCapture()` stop search automatically. When the flow finishes or you call `cancelFlow()`, search resumes if enabled and unpaused.

## Errors and cleanup

C++ callers can read the original `HiFaceStatus` from `hiface::Error::status`.

| Status | What to do |
|---|---|
| `HIFACE_STATUS_OK` | The call succeeded. Check `outcome` or `end_reason` for the business result. |
| `HIFACE_STATUS_FRAME_SKIPPED` | Drop the old frame and continue with the latest one. |
| `HIFACE_STATUS_BUSY` | Stop the conflicting flow before retrying. For busy initialization, release the unfinished session and retry later. |
| `HIFACE_STATUS_INVALID_ARGUMENT` | Check structure size, version, arguments and buffers. |
| `HIFACE_STATUS_RESOURCE_EXHAUSTED` | Reduce concurrency and check memory, disk space and capacity before retrying. |
| `HIFACE_STATUS_DATABASE_ERROR` | Check the database path, permissions and storage; preserve the data rather than deleting it automatically. |
| `HIFACE_STATUS_INTERNAL_ERROR` | Stop this request and contact support with the SDK version and error code. |
| `HIFACE_STATUS_MODEL_LOAD_FAILED` | Check the model load report and initialization of the required capability. |
| `HIFACE_ERROR_DEVICE_CLOCK_INVALID` (1608) | Check and correct the device clock. |

Serialize calls to each session on a worker thread and wait for active calls before closing it. Copy data you need to retain before destroying the result. Use the matching SDK functions to destroy search results, batches and sessions, and to close the database. For a missing DLL or `0xc000007b`, check the architecture and deploy the complete x64 DLL set.

| Resource | Release function |
|---|---|
| `HiFaceSearchResultsHandle` | `hiface_search_results_destroy_v1` |
| `HiFaceSearchBatchHandle` | `hiface_search_batch_destroy_v1` |
| `HiFaceSearchDatabaseHandle` | `hiface_search_close_v1` |
| `HiFaceSessionHandle` | `hiface_session_destroy_v1` |

Do not use `free/delete` on SDK handles. JPEG callback bytes are valid only during that callback: copy before returning. Do not throw C++ exceptions or destroy the borrowed session/batch from the callback.

The current model does not support face recognition for people under 12. Financial use is prohibited. Keep the license and notices when redistributing.
