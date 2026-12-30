# HiFace Windows · 0.8.80

[English](README.md) | 简体中文

支持 Windows 10/11 x64、Intel/AMD CPU。请及时升级 SDK 版本。

- [SDK API](sdk/README.zh-CN.md)：公共 C API、DLL、CMake 和 C/C++ 示例。
- [Demo 使用](demo/README.md)：可执行程序、应用源码和 AI 合成人脸演示数据。

在相机设置中选择默认摄像头、分辨率、镜像、旋转和 1× 至 2× 数字变焦。所有摄像头均默认使用 1.0×，保留完整画面。放大时，预览和识别使用相同的居中裁剪区域。匹配门限、活体和成功间隔在人脸搜索页单独设置。

人脸搜索在成功间隔内提示“搜索成功”，不显示倒计时。旧评分过期后，人脸框恢复灰色。人脸离开画面时清除身份与评分，提示“请正对镜头”。活体失败、单人模式下多人入镜或相机异常时，优先显示相应提示。

## 人脸识别页的静默活体阈值

`demo/source/main.cpp` 的 `readSettings()` 将 `FlowOptions.rgb_liveness_threshold` 设为 SDK 默认值 0.88，可在代码中改为 0.80–0.99，含边界。独立活体始终执行静默检测，1:1 仅在开启 `silent_liveness` 时检查。SDK 从 7 帧中各去掉一个最高分和最低分，其余 5 帧均分达到阈值即通过活体检测。身份相似度阈值（默认 0.80）和 1:N 搜索参数独立设置。

1:1 验证的最终阶段默认限时 4 秒。俯仰、左右转头和歪头的角度均以 ±25° 为正脸范围，包含边界。开启静默活体时，7 帧采样都须满足角度要求。仅比对身份时，角度只影响提示。

配置动作后，从最后一个动作完成时起算。两种活体都关闭时，从锁定人脸起算。关闭动作活体、保留静默活体时，从人脸尺寸、关键点和姿态首次合格时起算。此时持续保持正脸，最早在 400 毫秒采集第 1 帧，约 1.55 秒采齐 7 帧。调整分数阈值不会延长采样时间。

## 运行 Demo

进入 `demo/`，先运行 `self_test.bat`，看到 `RESULT: PASS` 后运行 `run_demo.bat`。
保留完整目录，无需安装开发工具或下载模型。

Windows 显示语言为中文时，Demo 自动使用中文，其他语言使用英文。可通过 `--language en` 或 `--language zh-CN` 手动切换。离线语音提示使用本机已安装的对应语言声音。

首页会随窗口宽度调整，大窗口显示三列，中等窗口显示两列，窄窗口显示一列。相机操作位于预览上方，参数位于可收起侧栏，确认操作固定在下方。

使用精简 Demo ZIP 时，完整解压后双击 `HelloFace.bat`。人脸库菜单依次提供 **导入本地人脸图**、**导入人脸特征编码** 和 **导入网络人脸图**。随包的 `data/features_10000.json` 包含 1 万条合成的人脸特征编码，支持离线导入。`data/images_200.json` 包含 200 张演示图片的网址，确认后才下载图片。可选开发包另含源码、CLI 和自检工具。

在自定义特征或图片清单中，可用 `extra` 保存工号、昵称或 JSON 字符串。同时导入工号和昵称时，将 JSON 字符串中的双引号转义，例如 `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"小林\"}"`。长度按解析清单后得到的 `extra` 字符串计算，最多 1024 个 UTF-8 字节，不得含 NUL。此例占 43 字节。

## 编译 Demo

安装 Visual Studio 2022 的 C++ 桌面工具、CMake 3.22.1+ 和 Python `cryptography`。将固定使用的 Ed25519 PKCS#8 发布者 PEM 保存在本目录外，然后执行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./build_demo.ps1 -PublisherKey C:\BuildKeys\publisher.pem
```

修改 `demo/source/` 后重新编译，程序位于 `build/demo/bin/Release/hiface_demo.exe`。
界面与相机验收见包内 `demo/Windows真机测试清单.txt`。
