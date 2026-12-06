# HiFace Windows · 0.8.20

[English](README.md) | 简体中文

支持 Windows 10/11 x64、Intel/AMD CPU。请及时升级 SDK 版本。

- [SDK API](sdk/README.zh-CN.md)：公共 C API、DLL、CMake 和 C/C++ 示例。
- [Demo 使用](demo/README.md)：可执行程序、应用源码和 AI 合成人脸演示数据。

## 运行 Demo

进入 `demo/`，先运行 `self_test.bat`，看到 `RESULT: PASS` 后运行 `run_demo.bat`。
保留完整目录，无需安装开发工具或下载模型。

Windows 显示语言为中文时，Demo 自动使用中文，其他语言使用英文。可通过 `--language en` 或 `--language zh-CN` 手动切换。离线语音提示使用本机已安装的对应语言声音。

首页会随窗口宽度调整，大窗口显示三列，中等窗口显示两列，窄窗口显示一列。相机操作位于预览上方，参数位于可收起侧栏，确认操作固定在下方。

单独的精简 Demo ZIP 双击 `HelloFace.bat` 启动，随包提供 `data/features_10000.json`，可从人脸库菜单导入 1 万条合成 HF1 特征。源码、CLI、自检和演示图片 URL 清单放在可选开发包中。

## 编译 Demo

安装 Visual Studio 2022 的 C++ 桌面工具、CMake 3.22.1+ 和 Python `cryptography`。将固定使用的 Ed25519 PKCS#8 发布者 PEM 保存在本目录外，然后执行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./build_demo.ps1 -PublisherKey C:\BuildKeys\publisher.pem
```

修改 `demo/source/` 后重新编译，程序位于 `build/demo/bin/Release/hiface_demo.exe`。
界面与相机验收见包内 `demo/Windows真机测试清单.txt`。
