# HiFace Windows · 0.8.20

English | [简体中文](README.zh-CN.md)

Windows 10/11 x64, Intel/AMD CPU. Please keep the SDK version up to date.

- [SDK API](sdk/README.md): public C API, DLLs, CMake and C/C++ examples.
- [Demo](demo/README.md): executable, application source and AI-generated sample data.

## Run the Demo

Open `demo/`, run `self_test.bat`, then `run_demo.bat` after `RESULT: PASS`.
Keep the complete directory. No development tools or model downloads are needed.

The Demo opens in Chinese when the Windows display language is Chinese and in English otherwise. You can override the language with `--language en` or `--language zh-CN`. Offline voice prompts use a matching installed Windows voice.

The home screen has three columns on wide windows, two on medium windows and one on narrow windows. Camera controls stay above the preview, parameters in a collapsible sidebar, and confirmation actions below.

The separate portable Demo ZIP starts with `HelloFace.bat` and includes 10,000 synthetic HF1 features in `data/features_10000.json`. Import them from the face library menu. The optional developer bundle includes source code, the CLI, self-tests and the sample image URL list.

## Build from source

Install Visual Studio 2022 Desktop C++ tools, CMake 3.22.1+ and Python `cryptography`. Keep your stable Ed25519 PKCS#8 publisher PEM outside this directory, then run here:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./build_demo.ps1 -PublisherKey C:\BuildKeys\publisher.pem
```

Edit `demo/source/`; the rebuilt executable is `build/demo/bin/Release/hiface_demo.exe`.
GUI and camera testing: package file `demo/Windows真机测试清单.txt`.
