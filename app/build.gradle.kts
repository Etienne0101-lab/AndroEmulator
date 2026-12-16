plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.androemulator.app"
    compileSdk = 35
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "com.androemulator.app"
        // Android 12+: Vulkan 1.3-capable devices, AAudio, scoped storage SAF.
        minSdk = 31
        targetSdk = 35
        versionCode = 2
        versionName = "0.2.0"

        // PS5 guest is x86-64; host translation target is ARM64 only.
        ndk {
            abiFilters += "arm64-v8a"
        }
        externalNativeBuild {
            cmake {
                cppFlags += "-std=c++20"
                arguments += "-DANDROID_STL=c++_static"
                // Phase 2 FEXCore engine; tree fetched by tools/fetch_fex.sh.
                arguments += "-DANDRO_WITH_FEX=ON"
                arguments += "-DFEX_SOURCE_DIR=" +
                    file("../../../third_party/FEX").absolutePath
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
    packaging {
        resources {
            excludes += "/META-INF/{AL2.0,LGPL2.1}"
        }
    }
}

// No AndroidX / Compose dependencies on purpose: the host shell is plain
// Android framework views, keeping the APK small and the build fast.
// All emulator substance lives in the native core.
dependencies {
}
