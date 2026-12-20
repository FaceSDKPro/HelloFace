# HiFace Windows · 0.8.50

English | [简体中文](README.zh-CN.md)

Windows 10/11 x64, Intel/AMD CPU. Please keep the SDK version up to date.

- [SDK API](sdk/README.md): public C API, DLLs, CMake and C/C++ examples.
- [Demo](demo/README.md): executable, application source and AI-generated sample data.

In camera settings, choose the default camera, resolution, mirroring, rotation and digital zoom from 1× to 2×. A centered crop keeps the preview and recognition frames aligned. Set the match threshold, liveness and post-match interval separately on the Face Search page.

During the interval, the Demo shows “Search successful” without a countdown. The box turns gray when the previous score expires. When the face leaves the frame, the Demo clears the identity and score and asks the user to face the camera. Liveness rejection, multiple faces in single-face mode and camera errors take priority.

## Run the Demo

Open `demo/`, run `self_test.bat`, then `run_demo.bat` after `RESULT: PASS`.
Keep the complete directory. No development tools or model downloads are needed.

The Demo opens in Chinese when the Windows display language is Chinese and in English otherwise. You can override the language with `--language en` or `--language zh-CN`. Offline voice prompts use a matching installed Windows voice.

The home screen has three columns on wide windows, two on medium windows and one on narrow windows. Camera controls stay above the preview, parameters in a collapsible sidebar, and confirmation actions below.

To run the portable Demo, extract the ZIP and double-click `HelloFace.bat`. The face library menu lists **Import Local Face Photos**, **Import Face Feature Encodings**, and **Import Online Face Photos** in that order. The ZIP includes 10,000 synthetic face feature encodings in `data/features_10000.json` for offline import. It also includes the URLs of 200 sample photos in `data/images_200.json`. The Demo downloads the photos only after you confirm. The optional developer bundle adds source code, the CLI, and self-tests.

In custom feature or photo manifests, use `extra` for an employee ID, a nickname or a JSON string. To import an employee ID and a nickname together, escape the quotes inside the JSON string, as in `"extra": "{\"staffId\":\"staff-001\",\"nickname\":\"Lin\"}"`. The decoded `extra` string must fit in 1024 UTF-8 bytes and contain no NUL. This example uses 40 bytes.

## Build from source

Install Visual Studio 2022 Desktop C++ tools, CMake 3.22.1+ and Python `cryptography`. Keep your stable Ed25519 PKCS#8 publisher PEM outside this directory, then run here:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./build_demo.ps1 -PublisherKey C:\BuildKeys\publisher.pem
```

Edit `demo/source/`; the rebuilt executable is `build/demo/bin/Release/hiface_demo.exe`.
GUI and camera testing: package file `demo/Windows真机测试清单.txt`.
