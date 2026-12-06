import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
}

// Read the original app signing locally; customer exports never include credentials.
//
// 私有仓库沿用已批准的签名配置，公开导出不携带凭据。
val demoSigningFile = layout.projectDirectory.file("signing.properties").asFile
val demoSigning = Properties().apply {
    if (demoSigningFile.isFile) demoSigningFile.reader(Charsets.UTF_8).use { load(it) }
}
val googlePlayBuild = providers.gradleProperty("hiface.googlePlay").orNull == "true"

android {
    namespace = "com.hiface.sdk.demo"
    compileSdk = libs.versions.compileSdk.get().toInt()
    // The application module owns the final APK strip task. Keep it on the same pinned
    // NDK as :sdk so AGP never falls back to a missing default strip tool.
    //
    // 最终 APK 的 strip 由应用模块执行，必须与 :sdk 固定使用同一 NDK。
    ndkVersion = libs.versions.ndk.get()

    buildFeatures {
        buildConfig = true
    }

    defaultConfig {
        applicationId = "com.hiface.sdk.public"
        // Play automatic protection requires Android 7. The SDK and other Demo builds keep Android 6.
        val sdkMinimum = libs.versions.minSdk.get().toInt()
        minSdk = if (googlePlayBuild) maxOf(24, sdkMinimum) else sdkMinimum
        targetSdk = libs.versions.targetSdk.get().toInt()
        versionCode = 8020
        versionName = "0.8.20"

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a")
        }
    }

    // Configure package signing with the integrating application's own credentials.
    //
    // 打包签名，  接入方请使用自己的签名配置
    signingConfigs {
        if (demoSigningFile.isFile) {
            create("release") {
                fun signingValue(name: String): String =
                    requireNotNull(demoSigning.getProperty(name)?.takeIf { it.isNotEmpty() }) {
                        "demo/signing.properties 缺少 $name"
                    }
                storeFile = file(signingValue("storeFile"))
                storePassword = signingValue("storePassword")
                keyAlias = signingValue("keyAlias")
                keyPassword = signingValue("keyPassword")
            }
        }
    }

    buildTypes {
        debug {
            // Keep camera experiments separate from an installed Demo with another signing identity.
            if (providers.gradleProperty("hifaceRgbIrDevelopment").orNull == "true") {
                require(providers.gradleProperty("hifaceLicenseAcceptance").orNull != "true") {
                    "Choose either RGB/IR development or license acceptance"
                }
                applicationIdSuffix = ".rgbirdev"
                versionNameSuffix = "-rgbir-dev"
            }
            // 真机授权验收单独安装，避免换证/到期测试锁存原 Demo 的认证状态或触及其人脸库。
            if (providers.gradleProperty("hifaceLicenseAcceptance").orNull == "true") {
                applicationIdSuffix = ".licenseacceptance"
                versionNameSuffix = "-license-acceptance"
            }
            isDebuggable = true
            // 沿用本机已配置的证书，避免切回默认 Debug 证书后无法覆盖已安装 Demo。
            // 没有本机签名配置时，保留 Android 默认 Debug 签名。
            signingConfigs.findByName("release")?.let { signingConfig = it }
            isMinifyEnabled = false
            isShrinkResources = false
        }
        release {
            isDebuggable = false
            // Release removes unused code and resources; the SDK AAR supplies the JNI keep rules.
            //
            // Release 裁剪无用代码与资源，JNI 保留规则由 SDK 随 AAR 提供。
            isMinifyEnabled = true
            isShrinkResources = true
            signingConfig = signingConfigs.findByName("release")
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
    }
    // Compress native libraries in the APK and extract them on installation to reduce APK size.
    //
    // 压缩 APK 内的 .so，安装时解压，减小 APK 体积。
    packaging.jniLibs.useLegacyPackaging = true
    androidResources {
        // Keep models uncompressed for Native mmap; AAR noCompress settings do not propagate to the host app.
        //
        // 模型必须保持未压缩供 Native mmap；AAR 的 noCompress 不会传递给宿主应用。
        noCompress += "bphfm"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
        // Use an explicit charset so build-machine defaults do not corrupt Chinese strings.
        //
        // 避免构建机默认字符集影响中文字符串。
        encoding = "UTF-8"
    }
}

dependencies {
    //Powered By https://github.com/FaceSDKPro/UVCAndroidCamera
    implementation(files("libs/uvc-android-camera-0.6.5.aar"))

    implementation("io.github.facesdkpro:hiface-android:0.8.20")

    implementation(libs.androidx.core)
    implementation(libs.androidx.activity)
    implementation(libs.androidx.appcompat)
    implementation(libs.androidx.recyclerview)
    implementation(libs.androidx.fragment)
    implementation(libs.androidx.exifinterface)
    implementation(libs.androidx.constraintlayout)
    implementation(libs.material)

    // CameraX captures camera frames; the SDK provides face analysis.
    //
    // CameraX 只负责相机采集，人脸算法由 SDK 提供。
    implementation(libs.androidx.camera.view)
    implementation(libs.androidx.camera.camera2)
    implementation(libs.androidx.camera.lifecycle)
    // Only the Demo persists 1:1 face features and camera settings.
    //
    // 仅 Demo 保存 1:1 人脸特征与相机设置。
    implementation(libs.mmkv)

    testImplementation(libs.junit)
    androidTestImplementation(libs.androidx.test.runner)
    androidTestImplementation(libs.androidx.test.junit)
}

