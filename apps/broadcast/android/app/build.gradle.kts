plugins {
    id("com.android.application")
    id("kotlin-android")
    // The Flutter Gradle Plugin must be applied after the Android and Kotlin Gradle plugins.
    id("dev.flutter.flutter-gradle-plugin")
}

android {
    namespace = "app.lyne.lyne_broadcast"
    compileSdk = flutter.compileSdkVersion
    ndkVersion = flutter.ndkVersion

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    kotlinOptions {
        jvmTarget = JavaVersion.VERSION_17.toString()
    }

    defaultConfig {
        // TODO: Specify your own unique Application ID (https://developer.android.com/studio/build/application-id.html).
        applicationId = "app.lyne.lyne_broadcast"
        // You can update the following values to match your application needs.
        // For more information, see: https://flutter.dev/to/review-gradle-config.
        minSdk = 24  // Android 7 : WebRTC et scanner de QR
        targetSdk = flutter.targetSdkVersion
        versionCode = flutter.versionCode
        versionName = flutter.versionName
    }

    buildTypes {
        release {
            // TODO: Add your own signing config for the release build.
            // Signing with the debug keys for now, so `flutter run --release` works.
            signingConfig = signingConfigs.getByName("debug")
        }
    }
}

flutter {
    source = "../.."
}

// Diffusion SRT (mode local, comme Larix) : StreamPack 3.1.1 (Apache-2.0), compatible avec Kotlin 2.2 ; srtdroid embarque
// libsrt (MPL-2.0).
dependencies {
    implementation("io.github.thibaultbee.streampack:streampack-core:3.1.1")
    implementation("io.github.thibaultbee.streampack:streampack-ui:3.1.1")
    implementation("io.github.thibaultbee.streampack:streampack-srt:3.1.1")
}
