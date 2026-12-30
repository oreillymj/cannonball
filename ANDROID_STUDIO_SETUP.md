# Building CannonBall for Android (64-bit): Android Studio setup

This branch (`Android64bit_Build`) builds `Cannonball-Android64.apk` for 64-bit Android phones and tablets. The APK contains only `arm64-v8a` code, which every 64-bit ARM device runs, including recent phones that can't run 32-bit apps. It runs on Android 5.0 (API 21) and later. For Fire TV Sticks, use the `FireStick_Build` branch instead.

## What you need

The build runs from the command line: `build.bat` on Windows, `./build.sh` on Linux or macOS. You don't have to open the project in Android Studio, but the build uses Android Studio's JDK and the Android SDK it manages. Install Android Studio first, then add the SDK components below.

| Component | Version | Where to find it in Android Studio |
|---|---|---|
| Android Studio | Any current release (it must include JDK 17 or newer) | [developer.android.com/studio](https://developer.android.com/studio) |
| JDK | 17 or newer: Android Studio's bundled JetBrains Runtime | Comes with Android Studio; nothing to install |
| Android SDK Platform | API 36 | SDK Manager > **SDK Platforms** |
| Sources for Android SDK | API 36 | SDK Manager > **SDK Platforms**, with **Show Package Details** ticked |
| Android SDK Build-Tools | 36.0.0 | SDK Manager > **SDK Tools**, with **Show Package Details** ticked |
| NDK (Side by side) | 28.2.13676358 | SDK Manager > **SDK Tools**, with **Show Package Details** ticked |
| CMake | 3.31.6 | SDK Manager > **SDK Tools**, with **Show Package Details** ticked |
| Android SDK Command-line Tools | latest | SDK Manager > **SDK Tools** |
| Android SDK Platform-Tools | latest | SDK Manager > **SDK Tools** (provides `adb`, for installing the APK) |

The versions must match exactly: the NDK and CMake versions are fixed in `mobile/android/app/build.gradle`, and Gradle stops if they aren't installed. These are the versions the project was built and tested with. The build doesn't need an emulator or a system image.

Gradle 9.1.0 and the Android Gradle Plugin 9.0.0 are downloaded by the Gradle wrapper on the first build, so that build needs an internet connection. So do SDL2 2.32.10 and the Boost 1.88.0 headers, which the build script downloads into `extern/` and checks against pinned SHA-256 hashes.

### Installing the SDK components

1. Open Android Studio. On the Welcome screen, choose **More Actions > SDK Manager**. With a project open, use **Tools > SDK Manager**.
2. Note the **Android SDK Location** at the top. The build finds the default location by itself: `%LOCALAPPDATA%\Android\Sdk` on Windows, `~/Android/Sdk` on Linux and `~/Library/Android/sdk` on macOS.
3. On the **SDK Platforms** tab, tick **Show Package Details**. Under Android 16 (API 36), select **Android SDK Platform 36** and **Sources for Android 36**.
4. On the **SDK Tools** tab, tick **Show Package Details**. Then select:
   - under **Android SDK Build-Tools**: **36.0.0**
   - under **NDK (Side by side)**: **28.2.13676358**
   - under **CMake**: **3.31.6**
   - **Android SDK Command-line Tools (latest)**
   - **Android SDK Platform-Tools**
5. Click **Apply**, accept the licences and wait for the downloads to finish. Together they take about 3 GB.

### Or from the command line

With the Command-line Tools installed, `sdkmanager` can install the rest. On Windows, run it from `%LOCALAPPDATA%\Android\Sdk\cmdline-tools\latest\bin` as `sdkmanager.bat`. On Linux, it's in `~/Android/Sdk/cmdline-tools/latest/bin`:

    sdkmanager "platforms;android-36" "sources;android-36" "build-tools;36.0.0" "ndk;28.2.13676358" "cmake;3.31.6" "platform-tools"
    sdkmanager --licenses

The build script can also do this for you: add `-InstallMissing` to `build.bat`, or `--install-missing` to `build.sh`. You accept the licences when asked. This needs the Command-line Tools to be installed already.

### Checking your setup

To check everything without building, run `build.bat -NoBuild` (Windows) or `./build.sh --no-build` (Linux, macOS). The script finds the JDK and the SDK, sets `JAVA_HOME` and `ANDROID_HOME` for that session, and lists anything missing. If Android Studio or the SDK is in an unusual place, point the script at it with `-StudioPath` and `-SdkPath` (`--studio-path` and `--sdk-path` with `build.sh`).

On Linux, Android Studio is usually unpacked rather than installed. The script looks for it in `/opt/android-studio`, `~/android-studio` and the usual other places. It also accepts a `JAVA_HOME` set to JDK 17 or newer, or a `java` of that version on the `PATH`. The bash script also needs `curl`, `unzip`, `tar` and `sha256sum` (`shasum` on macOS).

## ROMs

If the repository's `roms/` folder contains the OutRun Revision B ROMs (see `roms/roms.txt`), the build puts them inside the APK, and the app copies them into place on first launch. The Gradle output then says "Bundling N ROM file(s)". An APK built this way contains the ROMs, so keep it for your own devices and don't share it. Without ROMs in `roms/`, the APK still builds, and the app tells you where to copy them. See [mobile/android/README.md](mobile/android/README.md) for that, and for the controls.

## Building

From the repository root:

    build.bat            (Windows)
    ./build.sh           (Linux, macOS)

The APK is written to `mobile/android/build/Cannonball-Android64.apk`. Options are passed to the Android build script (`mobile/android/Setup-AndroidEnv.ps1`, or `setup-android-env.sh` with `build.sh`). For example, `-ApkName MyName` (`--apk-name MyName`) changes the APK's name. By default the build skips Gradle's `--refresh-dependencies`, which makes later builds faster.

## Installing on a phone or tablet

1. On the device, open **Settings > About phone** and tap **Build number** seven times to unlock **Developer options**.
2. In **Settings > System > Developer options**, turn on **USB debugging**.
3. Connect the device by USB, accept the debugging prompt on it, then run:

        adb install -r mobile/android/build/Cannonball-Android64.apk

`adb` is in the SDK's `platform-tools` folder. Alternatively, copy the APK to the device and open it there, allowing installs from that app when asked.
