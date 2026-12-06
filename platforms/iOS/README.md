# HiFace iOS Integration Demo

English | [简体中文](README.zh-CN.md)

SDK: **0.8.20**

On-device detection, capture, liveness, 1:1 comparison, 1:N/M:N search and face-library management.

**Model scope: The current model does not support face recognition for people under 12 and must not be used in financial scenarios.**

## Run

Add `SDK/` as a local Swift package and select the `HiFace` product. It includes both XCFrameworks and requires no SDK signing certificate or provisioning profile.

1. Open `HiFaceDemo.xcodeproj` in Xcode and select `HiFaceDemo`.
2. To run on a physical device, set the host app’s Team and bundle ID in Signing & Capabilities.
3. Run on an iPhone with iOS 15+ or an iPad with iPadOS 15+ and allow camera access.

The same app uses portrait on iPhone and supports portrait and both landscape orientations on iPad. Simulator and My Mac support build and layout checks. Use an iPad simulator to check rotation. Test camera capture, face recognition, and performance on a physical device.

## Project

| Path | Purpose |
|---|---|
| `HiFaceDemo/` | Editable SwiftUI / AVFoundation examples |
| `SDK/` | Binary SPM; retain both HiFace and HiFaceNative targets |

Use `HiFaceSDK()` with its default model bundle. Add `NSCameraUsageDescription` to your App Info.plist.

Guides: [SDK API](SDK/API.md) · [Demo](DEMO.md).

Please keep the SDK version up to date. [Updates](https://github.com/FaceSDKPro/).
