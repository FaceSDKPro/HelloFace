<h3 align="left">
  <a href="README.md">English</a> · <strong>简体中文</strong> · <a href="docs/readme/README.es.md">Español</a> · <a href="docs/readme/README.pt-BR.md">Português (Brasil)</a><br>
  <a href="docs/readme/README.fr.md">Français</a> · <a href="docs/readme/README.de.md">Deutsch</a> · <a href="docs/readme/README.ja.md">日本語</a> · <a href="docs/readme/README.ko.md">한국어</a> · <a href="docs/readme/README.ms.md">Bahasa Melayu</a>
</h3>

<p align="left">
  <img src="images/technology-badges.svg" alt="本地计算 · 原生 SDK · 五个平台" width="349" height="20">
</p>

<br>

<div align="center">
  <p>
    <a href="https://www.helloface.dev/zh/"><img src="images/hello-face-icon.webp" alt="" width="51" height="51" align="bottom"><img src="images/helloface-wordmark.svg" alt="HelloFace" width="170" height="40" align="bottom"></a>
    &nbsp; <strong>0.8.19</strong>
  </p>
  <p><strong>离线人脸检测、采集、活体、1:1 比对及 1:N/M:N 搜索。</strong></p>
  <p>🌍 <strong>官方网站</strong> · <a href="https://www.helloface.dev">helloface.dev ↗</a> &nbsp; | &nbsp; <img src="images/github-mark.svg" alt="" width="16" height="16" align="bottom"> <strong>GitHub 集成源码</strong> · <a href="https://github.com/FaceSDKPro/HelloFace">FaceSDKPro/HelloFace</a></p>
</div>

<br>

<table>
  <thead>
    <tr height="44">
      <th scope="col" align="left" nowrap>功能</th>
      <th scope="col" align="left">说明</th>
    </tr>
  </thead>
  <tbody>
    <tr height="44">
      <th scope="row" align="left" nowrap>🔒&ensp;离线与隐私</th>
      <td align="left">在本地处理人脸数据，无需将图像或人脸特征上传至云端。 <a href="docs/privacy/DATA_PROCESSING_AND_PRIVACY.zh-CN.md"><strong>更多</strong></a></td>
    </tr>
    <tr height="44">
      <th scope="row" align="left" nowrap>🎯&ensp;人脸能力</th>
      <td align="left">支持人脸检测、特征提取、活体检测、1:1 验证及 1:N/M:N 搜索。</td>
    </tr>
    <tr height="44">
      <th scope="row" align="left" nowrap>🌍&ensp;跨平台支持</th>
      <td align="left">已经支持 Android · iOS · HarmonyOS · Windows · Linux；更多平台请期待或提 <a href="https://github.com/FaceSDKPro/HelloFace/issues">issues</a> 描述需求。</td>
    </tr>
    <tr height="44">
      <th scope="row" align="left" nowrap>🧩&ensp;便捷接入</th>
      <td align="left">通过 SDK API、接入指南和可自定义的 Demo 快速开始开发。</td>
    </tr>
    <tr height="44">
      <th scope="row" align="left" nowrap>⚡&ensp;实时处理</th>
      <td align="left">毫秒级别实时人脸检测、验证与搜索。</td>
    </tr>
  </tbody>
</table>

<details>
  <summary><strong>展开产品概览与应用场景</strong></summary>
  <p align="center"><img src="images/AboutHelloFace.png" alt="HelloFace 产品概览与应用场景" width="100%"></p>
</details>

## 平台接入

<table>
  <thead>
    <tr height="44">
      <th nowrap>平台</th>
      <th>环境</th>
      <th>接入说明</th>
      <th>应用</th>
    </tr>
  </thead>
  <tbody>
    <tr height="44">
      <td nowrap><img src="https://raw.githubusercontent.com/devicons/devicon/v2.18.0/icons/android/android-original.svg" alt="" width="18" height="18" align="texttop">&nbsp;<strong>Android</strong></td>
      <td>Android 6.0+ · ARM64/ARMv7 · JDK 11</td>
      <td><a href="platforms/Android/README.zh-CN.md">Demo</a> · <a href="platforms/Android/docs/SDK.zh-CN.md">SDK API</a></td>
      <td><a href="https://www.pgyer.com/HelloFace">蒲公英</a></td>
    </tr>
    <tr height="44">
      <td nowrap><img src="https://cdn.simpleicons.org/apple/828A96" alt="" width="18" height="18" align="texttop">&nbsp;<strong>iOS</strong></td>
      <td>iOS 15+ · Swift 6 · Xcode</td>
      <td><a href="platforms/iOS/README.zh-CN.md">Demo</a> · <a href="platforms/iOS/SDK/API.zh-CN.md">SDK API</a></td>
      <td>—</td>
    </tr>
    <tr height="44">
      <td nowrap><img src="images/harmonyos-mark.png" alt="" width="16" height="16" align="absmiddle">&nbsp;&hairsp;<strong>Harmony</strong></td>
      <td>HarmonyOS API 20+ · ARM64 · DevEco Studio 26</td>
      <td><a href="platforms/Harmony/README.zh-CN.md">Demo</a> · <a href="platforms/Harmony/SDK.zh-CN.md">SDK API</a></td>
      <td><a href="https://appgallery.huawei.com/app/detail?id=com.hiface.sdk.debug">华为应用市场</a></td>
    </tr>
    <tr height="44">
      <td nowrap><img src="images/linux-mark.svg" alt="" width="20" height="20" align="texttop">&thinsp;<strong>Linux</strong></td>
      <td>Ubuntu 22.04+ · x86_64/ARM64 · X11/XWayland</td>
      <td><a href="platforms/Linux/README.zh-CN.md">Demo</a> · <a href="platforms/Linux/runtimes/x86_64/sdk/README.zh-CN.md">SDK API</a></td>
      <td><a href="https://snapcraft.io/helloface">Snap Store</a></td>
    </tr>
    <tr height="44">
      <td nowrap><img src="images/microsoft-mark.svg" alt="" width="18" height="18" align="texttop">&nbsp;<strong>Windows</strong></td>
      <td>Windows 10/11 x64 · CPU</td>
      <td><a href="platforms/Windows/README.zh-CN.md">Demo</a> · <a href="platforms/Windows/sdk/README.zh-CN.md">SDK API</a></td>
      <td><a href="https://apps.microsoft.com/detail/9N6PRPJRV309">Microsoft Store</a></td>
    </tr>
    <tr height="44">
      <td nowrap>🌐&nbsp;&hairsp;<strong>Web 人脸录入</strong></td>
      <td>浏览器 + 摄像头（仅采集和裁剪）</td>
      <td>—</td>
      <td><a href="https://hiface-mdp.pages.dev/face/">人脸录入</a></td>
    </tr>
  </tbody>
</table>

**更多平台（计划）：** 将支持微信小程序、ChromeOS、uni-app、Flutter 插件、React Native（RN）插件等。

直接阅读[在线 HTML SDK API](https://www.helloface.dev/sdk-api/index.zh-CN.html)，或通过上表查看 GitHub 上的 Markdown 指南。离线使用时，克隆或下载仓库后，用浏览器打开 `docs/SDK-API/index.html`。

## 获取代码

本仓库使用 Git LFS 管理 SDK 二进制等大文件，若只需默认分支的最新提交，建议使用浅克隆以跳过历史提交：

```bash
git clone --depth 1 --single-branch https://github.com/FaceSDKPro/HelloFace.git
```

## 部署须知

- 各平台Demo UI仅供演示SDK，你可以自由定制你的UI交互。
- 请及时更新 SDK。
- 当前模型不支持12周岁以下儿童人脸识别，不能用于金融相关场景。
- 人脸搜索识别要求摄像头成像清晰；室外环境下，摄像头宽动态范围须大于 100 dB。

## 联系我们

其他平台在完善支持中，有问题请提 issues。

邮箱联系：[FaceAISDK.Service@gmail.com](mailto:FaceAISDK.Service@gmail.com)

**如果HelloFace 能帮到你, 请你尊贵的手点点赞加个 ⭐. 谢谢!**

<table>
  <tr>
    <th align="center">Android APK</th>
    <th align="center">华为应用市场</th>
    <th align="center">微信</th>
    <th align="center">Google Play</th>
  </tr>
  <tr>
    <td align="center" valign="top" width="25%">
      <a href="https://www.pgyer.com/HelloFace"><img src="images/AndroidAPK.svg" alt="Android APK 下载二维码" width="180" height="180"></a><br>
      <a href="https://www.pgyer.com/HelloFace">下载</a>
    </td>
    <td align="center" valign="top" width="25%">
      <a href="https://appgallery.huawei.com/app/detail?id=com.hiface.sdk.debug"><img src="images/AppGallery.svg" alt="鸿蒙 Demo 下载二维码" width="180" height="180"></a><br>
      <a href="https://appgallery.huawei.com/app/detail?id=com.hiface.sdk.debug">下载</a>
    </td>
    <td align="center" valign="top" width="25%">
      <img src="images/WeChat.svg" alt="微信二维码" width="180" height="180"><br>
      扫码联系
    </td>
    <td align="center" valign="top" width="25%">
      <a href="https://play.google.com/store/apps/details?id=com.hiface.sdk.debug"><img src="images/GooglePlay.svg" alt="Google Play 下载二维码" width="180" height="180"></a><br>
      <a href="https://play.google.com/store/apps/details?id=com.hiface.sdk.debug&amp;referrer=utm_source%3Dgithub%26utm_medium%3Dreferral%26utm_campaign%3Dandroid_demo">下载</a>
    </td>
  </tr>
</table>
