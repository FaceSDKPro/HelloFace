# HiFace Linux Integration Demo

English | [简体中文](README.zh-CN.md)

**SDK** · Linux x86_64 / ARM64 · CPU inference.
Ubuntu 22.04 / glibc 2.35 baseline; Ubuntu 24.04 compatibility target. X11 or Wayland with XWayland is needed for the desktop.
**Please keep the SDK version up to date. The current model does not support face recognition for people under 12 and must not be used in financial scenarios.**
Target-device desktop, fonts, USB camera and recognition acceptance remains pending; cross-builds are not device acceptance.

Face Recognition offers direct 1:1 verification from the enrolled portraits and a separate **Start liveness check** button. Set liveness options directly in each card. Verification lets you toggle passive liveness, and independent liveness always uses it. Use **Action liveness** to select actions for each mode. Each launch uses that card’s choices. Both flows require a single face in view. 1:1 verification uses a fixed similarity threshold of 0.80. Capture, enrollment, verification and liveness previews show guidance above the circle. The verification result shows the selected Face ID. Both flows show the latest result at the top of Face Recognition. Retry an available result to repeat the same check. Confirmed captures save a private portrait; older references without photos show a placeholder. On Face Recognition, select Add from Album on the left to open the file picker directly, or Use Camera on the right for guided capture. The largest face is selected from the photo. Review the portrait and confirm the Face ID to save. Capture new references from Face Recognition; Home has no separate capture card.

In **SDK Settings**, choose the default camera, resolution, mirroring, rotation and digital zoom from 1× to 2×. All cameras default to 1.0× with no digital crop. Higher values use the same centered crop for preview and recognition. Set the match threshold, liveness and post-match interval separately on the Face Search page. A fixed board camera takes precedence over the saved selection.

During the interval, the Demo shows “Search successful” without a countdown. The box turns gray when the previous score expires. When the face leaves the frame, the Demo clears the identity and score and asks the user to face the camera. Liveness rejection, multiple faces in single-face mode and camera errors take priority.

## Passive liveness in Face Recognition

In [FaceWorkflow::startFlow](src/desktop/workflow.cpp), `HiFaceFlowConfigV1.rgb_liveness_threshold` uses `HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD` (0.88). In C, zero also selects the default. Use `HIFACE_FLOW_ACTION_LIVENESS` for standalone liveness or `HIFACE_FLOW_FACE_AUTHENTICATION` for 1:1 with passive liveness.

The Demo uses the SDK default of 0.88. You can set any value from 0.80 to 0.99 inclusive in code. Standalone liveness always runs the passive check. For 1:1, it runs only when enabled. The SDK drops the highest and lowest of seven scores. The average of the other five must meet the threshold. The 1:1 identity score must also meet its own threshold (default 0.80). Face Search has a separate 1:N setting.

The final stage of 1:1 verification lasts up to four seconds by default. Pitch, yaw and roll must each be within ±25° (inclusive) for all seven passive liveness samples. During identity-only comparison, these limits guide prompts only.

The timer starts when the last action is complete. If you disable both action and passive liveness, it starts when the camera locks onto a face. If you disable actions and keep passive liveness on, the timer starts when the face first meets the size, landmark and pose requirements. In this mode, a steady frontal face allows the first sample at 400 ms and the seventh at 1.55 seconds. Changing the score threshold leaves this window unchanged.

## Landscape desktop behavior

Ordinary Linux desktops open a resizable landscape window (960×600 logical minimum where the screen permits); a 1280×720 monitor is not treated as a kiosk. Home has six feature entries, using three columns on wide windows, two on compact windows and a single scrollable column on narrow displays. RGB/IR search is exclusive to the embedded profile; ordinary desktop has no dual-camera card, settings or route. Camera pages keep the preview beside status/results and place actions below it. The face library uses compact ID/group/tag/updated-time columns; portrait board layouts remain available.

`HIFACE_DISPLAY_MODE=desktop|embedded|auto` explicitly selects the display behavior. Auto follows the build profile, rather than monitor size or rotation variables. Explicit embedded deployments select `HIFACE_DISPLAY_MODE=embedded`; the ordinary desktop always keeps its UI landscape. T92P builds use embedded mode by default. Ordinary desktops never change the global screen backlight. Startup scaling follows `Xft.dpi`; `HIFACE_UI_SCALE=1.5` can override it (1–3, capped to keep the window usable on the screen). Scaling needs `libXrender.so.1`.

Use arrow keys and Enter on Home, Ctrl+O to choose a photo, F5 to refresh the library/repeat photo search, Ctrl+C to copy a selected photo-search/comparison result, and Esc to return. Ctrl+F5 retains the image-search page shortcut. Returning from search settings preserves a previously paused search. Back supersedes queued read-only work; admitted saves are completed before navigation.

Ctrl+Home returns to Home from desktop feature pages. In Face Search, use Back to leave and P to pause or resume the search. Returning Home restores the original card focus, and left/right arrows stop at grid edges. Startup shows loading, details and retry states. An empty verification-reference picker can launch capture and return to reference selection. Search also stays paused when returning from library management or enrollment.

Use camera restores live input after photo detection; interrupted cameras can reconnect directly, and guided workflows can restart or stop. Invalid photos/paths retain the last usable photo. Click a face inside a search photo to select its result, or blank space to choose another photo. Copying results or a complete Face ID shows Copied. Ctrl+O in comparison prefers the empty second slot. Settings scroll on short windows; the file picker supports arrows, Home/End, paging and Enter. The library can launch enrollment/import directly and enrollment returns to it. Going Home during import confirms stopping first. Capture fields lock during saving; closing waits for all admitted writes.

## Run from HelloFace

```bash
cd platforms/Linux
runtime=runtimes/x86_64  # ARM64: runtimes/arm64
./self-test.sh
./run-demo.sh
# Optional camera:
./run-demo.sh /dev/video2

# Headless camera path check (no X11 required):
"$runtime/bin/hiface_desktop" --camera-test /dev/video2

# Rotate captured pixels 90 degrees counter-clockwise before preview and analysis:
HIFACE_CAMERA_ROTATE=left ./run-demo.sh /dev/video2

# Keep Xorg landscape and rotate the full-screen portrait UI inside HiFace:
HIFACE_DISPLAY_MODE=embedded HIFACE_DISPLAY_ROTATE=left ./run-demo.sh /dev/video2

# Kiosk/service mode: open Face Search and start continuous search after SDK initialization:
HIFACE_START_SEARCH=1 ./run-demo.sh /dev/video2
```

Launchers choose `runtimes/x86_64` or `runtimes/arm64` using `uname -m`. Keep the complete directory tree.
Use `./run-demo.sh` for the GUI so an SDK loading failure still opens an operable error page.
Home and error pages show Demo/actual SDK versions and support contacts. If the SDK version cannot be read,
the expected version is labeled explicitly. Copy diagnostics includes versions, error code and time, without application data.
`src/` is the integration Demo; `runtimes/{arch}/sdk/` holds only the closed-source SDK, public declarations,
protected model resources. Demo integration examples are outside the SDK. Read its [English SDK guide](runtimes/x86_64/sdk/README.md) or
[Chinese SDK guide](runtimes/x86_64/sdk/README.zh-CN.md) (same APIs for ARM64).

A package may use `runtimes/{arch}/` or direct `bin/` and `sdk/` directories. Extract the complete archive, enter its root directory, then choose the runtime:

```bash
runtime=runtimes/x86_64  # ARM64: runtimes/arm64
[ -d "$runtime" ] || runtime=.
sha256sum -c FILES.sha256
./self-test.sh
./run-demo.sh
```

On Ubuntu, desktop runtime tools can be installed with `sudo apt install libx11-6 xwayland v4l-utils`.
No Qt, OpenCV or compiler is required to run prebuilt programs. Launch in a graphical desktop terminal;
headless systems can use self-tests and the CLI. Camera support is V4L2 single-plane or multiplanar MMAP with
YUYV/MJPEG/NV12/NV21 (packed in one buffer plane),
requesting 640×480 at 25 FPS on ordinary desktops, or 1440×1080 at 20 FPS for live face search. Embedded displays default to 640×360. The driver negotiates the actual parameters.
Advanced FPS requests retain the selected value from 1 to 60; search idle never requests a higher rate than the
configured value. Preview and recognition retain their own processing caps, regardless of camera capture FPS.
Set `HIFACE_CAMERA_ROTATE=left` (aliases: `ccw`, `90ccw`) to turn a landscape sensor frame into
a portrait frame before both rendering and face analysis. Use `right` (aliases: `cw`, `90cw`) for the opposite direction.
On ordinary desktops, **SDK Settings** saves the selected resolution preset (Low 640×480, Medium 1280×960, or High 1440×1080), mirror and **Camera rotation** automatically. A saved resolution overrides the feature default. Camera rotation affects preview and analysis together while desktop controls remain upright. A saved angle overrides the startup `HIFACE_CAMERA_ROTATE` default; the two are not added.

In embedded mode, open **SDK Settings**, select a clockwise **UI rotation** (0°, 90°, 180° or 270°); the choice saves automatically. The complete interface, camera preview, face boxes and landmarks rotate together; mouse/touch coordinates follow the same transform. The angle is saved in `settings.conf` and restored on restart. Existing `HIFACE_DISPLAY_ROTATE` aliases remain startup defaults when no angle is saved; numeric `0`, `90`, `180` and `270` are also supported. Runtime rotation requires `libXrender.so.1`.

In embedded mode, set `HIFACE_DISPLAY_ROTATE=left` to rotate the entire portrait interface and input mapping inside the HiFace window.
Keep the Xorg output at `normal`; combining it with `xrandr --rotate` can trigger DRM `flip timeout` failures.

On Rockchip boards, a separate full-resolution ISP path can feed the display while recognition stays at 640x360:

```sh
HIFACE_PREVIEW_DEVICE=/dev/video32 \
HIFACE_PREVIEW_WIDTH=1280 HIFACE_PREVIEW_HEIGHT=720 \
HIFACE_PREVIEW_OUTPUT_WIDTH=576 HIFACE_PREVIEW_OUTPUT_HEIGHT=1024 \
./run-demo.sh /dev/video31
```

The optional preview path uses the board's `librga.so.2` for one-pass NV12/NV21 scaling, color conversion and camera rotation. RGA emits the X11-native BGRX order, and local X servers use MIT-SHM image upload when available, avoiding a full-frame CPU channel swap and socket copy. Both optimizations retain portable fallbacks. If the second ISP path or RGA is unavailable, the Demo falls back to the recognition stream without failing startup.

The prebuilt ARM64 Demo includes the T92P lighting backend; x86_64 uses external camera illumination. Both keep the normal desktop layout by default. On T92P, install the included `boards/S99zzhiface-demo` startup service and select the embedded display profile. On every boot the service runs `boards/t92p-lighting.sh prepare rgbir` to restore GPIO permissions and camera binding, even when the App starts on another page. Entering dual-camera search enables J19 infrared illumination before the first face; it stays on throughout normal search, including no-face idle, and turns off when search stops, the page closes, or a capture/lighting error terminates search. Configuration and GPIO failures are reported explicitly. The installed ARM64 executable must report `HIFACE-LIGHTING2:t92p`, `infraredOnSearchEntry: true`, and `infraredContinuous: true` with `--capabilities`. ARM64 source builds enable the board backend by default; release builds set `-DHIFACE_LINUX_T92P_LIGHTING=ON -DHIFACE_LINUX_EMBEDDED_DISPLAY=OFF` explicitly. Install and sign the final executable using the original application publisher. The SDK library does not need rebuilding.

On T92P, RGB and dual-camera search use the same J3 white light. It starts off, turns on when a face is detected, stays on through brief misses and turns off after 10 seconds without a face. In dual-camera mode, a face detected only by the IR camera can also turn on J3. If no synchronized pair arrives for about 500 ms or no valid detection arrives for 1.5 seconds, J3 turns off while J19 stays on during capture. J4 stays off. The screen shows match and liveness results.

Check device permissions instead of running the Demo as root. After joining the `video` group, log out fully and back in.

## Desktop workflows

When you enable **Record video** for verification or liveness, a successful recording offers **Delete**, **Preview**, and **Share**. Preview uses the default player. Share opens the desktop app chooser for that MP4 and requires `libsystemd.so.0`, a user D-Bus session, and an XDG desktop portal with an app chooser. Press Esc to keep the recording and close the dialog.

Live Detection shows confidence as a whole percentage above each face box. When head pose is available, pitch, yaw and roll appear in whole degrees. Rounding affects only the label. The shutter uses the original angles. The five landmarks and selected lip, eye, face-outline and nose contours use the same connections and 1.4x eye-contour scale as Android. Camera search and image search retain their own identity boxes and result labels.

Labels are centered over the visible part of each face box and stay inside the preview. If nearby labels would overlap, the Demo moves them to separate rows when space allows.

In Live Detection, the shutter is enabled only when the primary face has a valid pose and the absolute values of pitch, yaw, and roll are all below 20°. A tap calls `CameraFrame::toRgba()` on the next frame without checking the angles again. The preview stays live and shows the latest thumbnail at the bottom left. The Demo keeps the photo in memory only.

In **Live Detection → Settings**, choose a maximum of 1 to 10 faces per frame and preview the facial contours option. **Restore defaults** updates the draft. **Apply and return** saves it and reopens Live Detection.

The desktop home page lists Live Detection, Face Recognition, Face Search, 1:1 Photo Comparison, Photo Search and SDK Settings in the same order as Android. Face Recognition shows 1:1 verification and standalone liveness on one page. Back from either camera mode returns to Face Recognition, then Home. Embedded mode adds dual-camera RGB/IR search as its fourth entry and keeps its seven-entry scrolling home. Only embedded mode can open RGB/IR settings or start its backend; ordinary mode does not read or rewrite `rgbir.conf`. Enrollment and Face library open from Face Search; Photo Search also opens Face library. Every page has a Back button at the top. Child pages return to the feature that opened them, and top-level features return Home. Scrolling uses the wheel or Page Up/Down. Opening an implemented camera feature connects the selected device and automatically starts its workflow. Leaving closes the camera and cancels the current flow. No camera is opened on startup. Back closes an open camera menu before leaving the feature. Use Tab and Enter to activate the header controls.

| Page | Features |
|---|---|
| F1 Face Search | Continuous 1:N/M:N; use Home for the other independent camera features |
| F2 Photo comparison | Two-photo comparison with input previews; detection/reference/enrollment photos belong to their own feature pages |
| F3 Face Capture | Capture a reference feature; search enrollment and library management stay inside Face Search |
| F4 SDK Settings | Video format, FPS, mirror and camera/display rotation; feature parameters belong to their own Settings entry |
| Ctrl+F5 Photo Search | Up to ten faces, independent status, Top-1 ID/score, aligned thumbnails and selectable boxes |

Mouse operation: left-click feature cards, Back, buttons, switches and input fields; use the wheel to scroll Home and select photo-search results. Clicks do not require a preceding pointer-motion event, including after resizing or rotating the UI. Left-click also gives the window keyboard focus for text entry in embedded sessions without a window manager.

Embedded mode enables a built-in keyboard when a text field is clicked. It supports letters, digits, common symbols, case switching, Delete, Clear and Space using only a mouse or touch. Keyboard Done only hides the keyboard; use the page's save/confirm button to submit. Escape hides the keyboard before dismissing the form. Input follows UI rotation. Set `HIFACE_SOFT_KEYBOARD=1` to enable it on larger desktops, `0` to disable it, or `auto` for the default. Hardware keyboards remain supported; Chinese input requires system fonts and an XIM input method.

Ordinary desktops use the system cursor and hardware keyboard. `HIFACE_MOUSE_CURSOR=auto` (default) uses a built-in software cursor only in embedded mode; it does not infer the mode from screen resolution. The software cursor remains visible inside the Demo even when the X server uses `-nocursor` or a hardware cursor is unavailable. Its hotspot stays aligned with clicks at all four UI rotations. Move outside the window to return to the desktop cursor.

The arrow is mirrored horizontally and rotates with the UI, with its tip retained as the click hotspot. Embedded software and native X11 cursors share the same rotated pixels and hotspot; button assignments and pointer coordinates are unchanged.

The software cursor can move between camera frames. Moving across the preview updates only the cursor area. Buttons still highlight when the pointer enters or leaves them.

```sh
# Force the embedded-friendly software cursor, or use system for a native X11 cursor.
HIFACE_MOUSE_CURSOR=software ./run-demo.sh /dev/video0
```

Camera keys choose pages: D detection, C capture, L liveness, V verify, E enroll, S search, P pause/resume,
X cancel, M mirror, N reconnect, Q quit. Text inputs support UTF-8, Tab/Shift+Tab, copy/paste and Enter submit.
Back returns to the previous page, cancelling an active photo search or confirming that an import should stop first. Esc closes a dialog/input/menu before returning. F1..F4 and Ctrl+F5 switch primary features; dialogs retain focus. Settings preserve drafts and ask before discarding changes. RGB camera search starts when its page opens. Use Menu to reconnect or Back to leave the search.
Detection, liveness, verification and face search expose only their own feature settings. Face Recognition opens the file picker directly or starts guided capture. Both sources stage a draft. After the user confirms the preview and Face ID, the Demo saves the HF1 feature in the reference library, attempts to save the aligned portrait and returns to Face Recognition. Verification first selects a captured ID before opening its camera; an empty store asks the user to capture first. Choose Face ID changes that reference. Original HF1 text is retained without requantization. Returning from Face library to Photo Search restores the existing photo and results.
Search enrollment stages a preview and ID/group/tag. Confirming the preview replaces any record with that ID. Capture updates an existing reference ID like Android. Batch replacement and deletion require confirmation.
In **Face Recognition**, **Action liveness** defaults to **Blink** and **Nod** for both verification and standalone liveness. You can turn it off or select other actions. Actions run in the order shown. Verification also has an independent passive-liveness switch, enabled by default. Action instructions stay above the circle until the step changes. Camera flows started from Face Recognition return their result to that page.
Passive liveness is optional for 1:N search and off for M:N. Spoof rejection takes priority over a matching ID/score.

The full-screen search page requests up to 20 FPS for capture and preview, capped by the configured camera FPS. Recognition consumes only the newest
available frame on a separate worker and is capped at 20 FPS, so slow inference does not stall preview. The overlay
reports actual Preview FPS, Recognition FPS and last inference time separately.
The absence countdown uses capture timestamps, matching the Windows desktop policy. Stale results, SDK-skipped
frames and stream interruptions do not establish absence. Three seconds without a new completed detection,
pause, navigation, reconnect or errors reset idle. Ordinary desktops do not change system brightness.
After ten continuous seconds of completed detections without a face, search reduces preview conversion,
and rendering to 10 FPS while analysis scheduling remains capped at 5 FPS. The camera is asked to lower its capture rate without
reopening; unsupported drivers keep streaming while processing remains throttled. Any detected face restores
the active cadence, including an unknown or rejected face. In embedded mode only, a single writable sysfs backlight uses 90% brightness
during active search and 10% while idle; leaving search, pausing, errors and orderly shutdown restore its original
brightness. Missing permissions or multiple backlight devices leave brightness unchanged. Other camera workflows
retain their own cadence; actual board power savings depend on the camera, display and platform.
Search publishes each completed frame's boxes, identity and liveness status together, avoiding per-frame
Searching/final-result flicker. Pending, rejected/unknown and confirmed
matches use gray, red and green overlays; liveness rejection overrides identity similarity. Overlays expire after
1.2 seconds without a fresh analysis result, or 0.5 seconds without preview frames, and clear on camera reconnect.

**Match interval** defaults to 100 ms for RGB Face Search (1:N and M:N), including after a settings reset.
Entered and saved values below 100 ms, including 0, become 100 ms. Values above 6,000 ms become 6,000 ms.
After a match, detection keeps updating the boxes while the next recognition round waits.
On detection-only frames, a uniquely associated box can keep its last confirmed color, identity and scores for
up to one second from the original match. Moving the box never extends this deadline. A gap over 300 ms, a lost
face, ambiguous association or a failed round clears the previous match. Use the current SDK result for business
decisions. The held scores are for display only. RGB+IR search has separate settings.

Pause stops recognition scheduling while preview stays live; resume consumes the newest frame. SDK-skipped frames
do not count toward Recognition FPS. Preview snapshots share immutable overlays, and X11 batches adjacent frame
edges, contour segments and landmark dots without changing their drawing order.
Set `HIFACE_START_SEARCH=1` for an unattended kiosk/service deployment that should enter Face Search and start the
continuous search flow immediately after SDK initialization. The default remains the Home page with the camera closed.

## Photo search and demo data

Browse or enter a photo path and press Enter. Each face retains its own matched, unmatched, small-face or error status.
Click a face in the photo or its result card to select it. Click blank space in the preview to choose another image.
The arrow keys, Home/End, Page Up/Down and the result pane's wheel also select faces.
Changing images invalidates older requests; Esc cancels. Closing waits for the synchronous SDK call safely.
Photo search is whole-library Top-1 at the shared default threshold 0.80 and does not perform liveness checks.
JPEG EXIF orientation is normalized. Oversized JPEG/PNG/BMP images are scaled to 2048 then cropped to even dimensions;
limits are 64 MiB, 64 megapixels and 16384 pixels per edge. Each PPM edge is limited to 2048 pixels.

The face library menu has three actions.

- **Import Local Face Photos** lets you select 1–100 images. Check the files and choose **Import**. The Demo processes each photo on the device, saves the largest face and its thumbnail, and skips unreadable photos and photos without a face. The Face ID uses the immediate folder name and the filename without its final extension. For example, `Team/Alex.front.jpg` becomes `Team_Alex.front`. If the folder name is unavailable, the Demo uses just the filename without its final extension. Matching IDs replace existing records. You can stop at any time and see the saved and failed counts.
- **Import Face Feature Encodings** imports 10,000 bundled features offline.
- **Import Online Face Photos** downloads 200 images after confirmation. It requires `curl` and CA certificates. Extraction runs locally.

All three imports replace matching Face IDs. Stopping keeps the records already saved. Failed images are skipped.

**The bundled features use reviewed demonstration data.**
The approved samples may be random vectors or features extracted from AI-generated face images;
random vectors generated by `generate-demo-features` use IDs `synthetic-*`, group `synthetic-demo`,
and tag `not-a-person`, and only test import, paging and performance. Image-derived samples can be
searched with their corresponding AI images; neither sample measures real-world recognition accuracy.
Import your own authorized adult photos/features to verify real matches. JSON follows the Android HF1 exchange schema.
The CLI export preserves original HF1 data and refuses to overwrite an existing file. Check the current gallery limit reported by the SDK before importing records.
Exports and saved settings/references use private file permissions (`0600`). Concurrent exports never replace
an existing file or symbolic link. Error details can retry the current library query, selected photo,
comparison slot or settings draft without clearing the selection.

## Build without private SDK source

Install CMake 3.22.1+ and a GNU C++17 compiler, then run from this directory:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

CMake selects the SDK for the host architecture. Override with `-DHIFACE_SDK_DIR=/absolute/path/to/sdk`.
Use `-DHIFACE_BUILD_LINUX_DESKTOP=OFF` for CLI only. No NCNN/Core build is needed.
Set paths for CLI commands (`runtime=.` for a package with direct `bin/` and `sdk/` directories). The SDK uses built-in protected models; pass `--builtin`, not a model directory:

```bash
runtime=runtimes/x86_64  # ARM64: runtimes/arm64
[ -d "$runtime" ] || runtime=.
"$runtime/bin/hiface_demo" --help
"$runtime/bin/hiface_demo" detect --builtin face.jpg
"$runtime/bin/hiface_demo" compare --builtin first.jpg second.png
# Free image-only capture saves the aligned face without producing a feature.
"$runtime/bin/hiface_demo" capture --builtin face.jpg aligned.ppm
# Feature extraction requires the feature grant.
"$runtime/bin/hiface_demo" feature --builtin face.jpg
"$runtime/bin/hiface_demo" enroll --builtin hiface-search.db person-001 face.jpg
"$runtime/bin/hiface_demo" search-faces --builtin hiface-search.db group-photo.jpg
"$runtime/bin/hiface_demo" gallery-import hiface-search.db assets/features_10000.json
"$runtime/bin/hiface_demo" gallery-export hiface-search.db exported.json
# Run a newly compiled program using the same built-in protected models:
./build/hiface_demo self-test --builtin
```

Photo enrollment and CLI `enroll` check the largest face with a default sharpness threshold of 2. Use a clearer photo if it fails. Local and downloaded batches count and skip blurry photos, keeping the existing record. Guided capture scores only after the countdown and repeats the full stability check and hold if the captured face is blurry.

Enrollment and import update matching Face IDs. For repeated IDs in a batch, the last entry supplies the feature, timestamp, group and tag. An invalid record or a write failure rolls back that batch and preserves earlier commits.

For `gallery-import`, each object in `entries` can include an employee ID (`"extra": "staff-001"`) or a nickname (`"extra": "Lin"`).

To import an employee ID and a nickname together, escape the quotes inside the JSON string, as in `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"Lin\"}"`. The decoded `extra` string must fit in 1024 UTF-8 bytes and contain no NUL. This example uses 40 bytes.

Omitting `extra` or passing `null` preserves an existing value and defaults to an empty string for new records. Use `""` to clear it. For repeated IDs, the last explicitly supplied string wins. `gallery-export` includes `extra` in each record. See `readFeatureFile`, `saveEntries` and `exportFeatureFile` in `src/common/gallery.cpp`.

`generate-demo-features OUTPUT.json` creates 10k synthetic vectors without models or personal data.
`-DBUILD_TESTING=ON` enables integration tests; run `ctest --test-dir build --output-on-failure`.
On native Linux, these include thread-start failure injection, synthetic camera disconnect/recovery,
and 100 navigation/write cycles with file-descriptor, thread and resident-memory checks.
They exercise the real SDK with synthetic input and do not replace physical camera or driver validation.
All Demo code consumes `HiFace::HiFace` public C ABI; camera, renderer, image decoder and JSON adapters belong to the Demo.

## Data and diagnostics

Capture reuses a bounded frame pool only after all UI/SDK readers release a frame, waits up to 10ms
for V4L2 readiness, and retains only the latest frames.
The ISP preview prefers V4L2 DMA-BUF input to RGA, falling back to mapped memory if unsupported;
`HIFACE_PREVIEW_DMA=0` forces that compatibility path. Recognition's I420 input is unchanged.
SDK work is event-driven; the UI repaints only on a new frame, state revision or input event.
Static pages no longer continuously composite.
The X11/Xrender portrait backend remains in place; this is not a DRM/KMS backend.
Set `HIFACE_CPU_THREADS=2` to leave CPU headroom for capture/display, or `4` to favor isolated
inference latency. Unset preserves SDK automatic selection. This process-wide setting requires
a restart and does not change models, features, thresholds or liveness checks.
`HIFACE_PERF_LOG=1` enables five-second preview/recognition/paint timing logs for diagnostics.

Default data directory: `${XDG_DATA_HOME:-$HOME/.local/share}/hiface-demo`, overridden by `HIFACE_DATA_DIR`.
It holds `hiface-search.db`, a separate `captured-faces.db`, the selected `reference.hf1` and settings. After feature confirmation, aligned portraits are saved separately in `face-photos-v1/reference/` or `face-photos-v1/search/`. An unconfirmed preview stays in memory. A missing portrait uses a placeholder.
HF1 is a face feature encoding. The application is responsible for protecting and deleting stored features and portraits. UTF-8 file paths and IDs depend on desktop fonts and input methods.

```bash
./diagnose.sh > linux-diagnostic.txt 2>&1
./run-demo.sh /dev/video0 2>&1 | tee desktop-run.log
```

Review diagnostics before sharing them. Do not publish user photos, databases, reference features or logs.
Model files are protected runtime assets, not training/source models. Keep SDK/runtime and Demo dependency notices.
[SDK support](https://github.com/FaceSDKPro/HelloFace/issues).

SDK Settings automatically saves resolution presets, mirror and camera rotation (whole-UI rotation in embedded mode). Exact dimensions, FPS and video format are in the expandable Advanced video settings section; use Apply changes for typed values. These preferences do not change workflow settings. Detection, guided capture and enrollment accept a photo through their Menu; selecting it closes the live camera.
Enrollment first captures a preview, then requires an ID and explicit confirmation. Saving replaces an existing ID. Retaking, cancelling or leaving discards the draft. Enrollment does not replace the verification reference.
Select either photo slot to add or replace its image. Compare uses the cached features once both photos are ready. The footer shows the similarity percentage and lets you copy it. A failed replacement keeps the previous preview and asks you to select another photo. Face library uses a compact table in wide desktop windows and cards on narrow windows or embedded displays with per-record Edit and Delete actions, a single exact-ID query, and 100-row batches appended while scrolling or dragging. Clearing a query restores the list; metadata dialogs support the on-screen keyboard and retry after errors. Add face opens enrollment. Open the menu to import demo data or up to 100 local photos. Portrait image search uses a large photo with a horizontal result strip.
Pending enrollment pauses analysis. Page changes discard old images/search results, and changing the reference clears unrelated previews.

The embedded RGB/IR page uses the SDK's public paired-search API. Set
`HIFACE_DISPLAY_MODE=embedded`, select distinct RGB and IR devices and rotations
in its Settings, then start search. The ordinary desktop remains landscape and
RGB-only. Dual-camera search shows a Face ID only when identity matching and IR
liveness both pass on the same fresh pair. The RGB preview uses the same boxes as
regular search, with 10% extra width on each side for display. Gray means pending.
Red indicates a mismatch or rejected liveness. A green box shows up to eight
characters of the Face ID, similarity and the IR score for that pair.

The dual-camera match interval defaults to 100 ms. Reset restores 100 ms. For both new and saved settings, values below 100 ms are raised to 100 ms and values above 6000 ms are capped at 6000 ms.

During the interval, a single continuously detected face can keep its green box and label at the
latest position for up to 500 ms from the match. A gap over 300 ms, a large jump, a missing or additional face,
or an invalid pair clears the previous match. The result card shows the latest repeated score at most once every
500 ms and updates immediately when the ID or verdict changes. Scores expire after 1.5 seconds without another
score. Detection-only frames never extend either deadline. Retained results have no effect on IR liveness
or illumination.

An IR rejection shows only the liveness
score. Missing frames, multiple faces and geometric misalignment never trigger
RGB fallback. The page clears previous results after about 500 ms without a
synchronized pair or 1.5 seconds without a fresh detection result.
Camera calibration and target-hardware acceptance remain required.
