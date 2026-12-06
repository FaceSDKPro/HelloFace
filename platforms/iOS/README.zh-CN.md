# HiFace iOS 集成 Demo

[English](README.md) | 简体中文

SDK：**0.8.20**

支持检测、采集、活体、1:1 比对、1:N/M:N 搜索和人脸库管理，算法在设备端运行。

**模型适用范围：当前模型不支持12周岁以下儿童人脸识别，不能用于金融相关场景。**

## 运行

将 `SDK/` 作为本地 Swift 包添加到工程，选择 `HiFace` 产品即可集成两个 XCFramework，无需导入 SDK 签名证书或描述文件。

1. 用 Xcode 打开 `HiFaceDemo.xcodeproj`，选择 `HiFaceDemo`。
2. 在真机运行时，在 Signing & Capabilities 为宿主 App 设置自己的 Team 和 Bundle ID。
3. 在 iOS 15+ 的 iPhone 或 iPadOS 15+ 的 iPad 上运行，并允许访问相机。

同一个 App 在 iPhone 上使用竖屏，在 iPad 上支持竖屏和左右横屏。模拟器和 My Mac 可用于构建和界面检查，iPad 模拟器可验证旋转。相机采集、人脸识别和性能需在真机验证。

## 工程

| 目录 | 用途 |
|---|---|
| `HiFaceDemo/` | 可修改的 SwiftUI / AVFoundation 示例 |
| `SDK/` | 二进制 SPM；保留 HiFace 和 HiFaceNative 两个目标 |

使用 `HiFaceSDK()` 默认模型配置，在 App Info.plist 添加 `NSCameraUsageDescription`。

接入说明：[SDK API](SDK/API.zh-CN.md) · [Demo](DEMO.zh-CN.md)。

请及时升级 SDK 版本。[更新说明](https://github.com/FaceSDKPro/)。
