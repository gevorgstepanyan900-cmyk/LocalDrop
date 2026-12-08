plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.localdrop.app"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.localdrop.app"
        minSdk = 21          // Android 5.0 ... runs on Android 15
        targetSdk = 34
        versionCode = 3
        versionName = "1.0.2"
    }

    // Release signing: from the environment (GitHub secrets). Without it the debug key is used, so the APK can still be installed.
    val ks = System.getenv("LD_KEYSTORE")
    signingConfigs {
        if (ks != null && file(ks).exists()) {
            create("release") {
                storeFile = file(ks)
                storePassword = System.getenv("LD_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("LD_KEY_ALIAS")
                keyPassword = System.getenv("LD_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }

    lint { abortOnError = false }

    packaging {
        resources.excludes += setOf("/META-INF/*.version", "/META-INF/*.kotlin_module", "DebugProbesKt.bin", "kotlin-tooling-metadata.json")
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}

// The unit tests compare the Kotlin rules with the C++ ones through the shared files in testvectors/
tasks.withType<Test> {
    systemProperty("ld.vectors", rootProject.file("../testvectors").absolutePath)
    systemProperty("file.encoding", "UTF-8")
    environment("LC_ALL", "C.UTF-8")
}
