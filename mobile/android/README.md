# CannonBall for Android

A minimal Android wrapper for CannonBall. It uses SDL2's Java `SDLActivity` and builds the native code with the NDK through Gradle's CMake integration:

- `libSDL2.so` is built from the SDL2 source release.
- `libmain.so` is the game, built from `cmake/CMakeLists.txt` with `-DTARGET=android.cmake`. It renders with the OpenGL ES 2.0 renderer (`src/main/sdl2/rendergles.cpp`).

Only `arm64-v8a` is built.

## Requirements

- Android Studio (the build uses its bundled JDK; Java 17 or later)
- Android SDK packages:
  - Platform API 36 and its sources
  - Build-Tools 36.0.0
  - NDK 28.2.13676358
  - CMake 3.31.6

Gradle 9.1.0 and the Android Gradle Plugin 9.0.0 are fetched by the Gradle wrapper. You don't need to open the project in Android Studio.

## Build

From the repository root:

    powershell -ExecutionPolicy Bypass -File mobile\android\Setup-AndroidEnv.ps1

The script:

1. Finds Android Studio's JDK and the Android SDK, and sets `JAVA_HOME` and `ANDROID_HOME` for the session.
2. Reads the required versions from `app\build.gradle` and the Gradle files, and checks that the matching SDK packages are installed.
3. Downloads any missing dependencies into `extern\`: the SDL2 2.32.10 source and the Boost 1.88.0 headers. Both are pinned and checked against SHA-256 hashes. Boost is shared with `zig-setup.ps1`.
4. Runs `gradlew :app:assembleDebug`.

The APK is written to `mobile\android\app\build\outputs\apk\debug\app-debug.apk`. To install it on a connected device:

    adb install -r mobile\android\app\build\outputs\apk\debug\app-debug.apk

Useful options:

| Option | Effect |
| --- | --- |
| `-NoRefresh` | Leave out `--refresh-dependencies`; much faster once Gradle has cached everything |
| `-InstallMissing` | Install missing SDK packages with `sdkmanager` (you accept the licences) |
| `-NoBuild` | Only check prerequisites and fetch dependencies |
| `-NoFetch` | Fail instead of downloading missing dependencies |
| `-Persist` | Also save `JAVA_HOME` and `ANDROID_HOME` to your user environment |
| `-StudioPath`, `-SdkPath` | Use these when Android Studio or the SDK isn't found automatically |

Once the dependencies are in `extern\`, you can also build with `gradlew.bat :app:assembleDebug` from this folder, or open the folder in Android Studio.

## ROMs and data files

CannonBall keeps its files in the app's external files folder:

    /storage/emulated/0/Android/data/com.github.djyt.cannonball/files/

On first launch it copies the bundled defaults there: `config.xml` and `res/` (`tilemap.bin`, `tilepatch.bin` and `gamecontrollerdb.txt`). Hiscores are saved there too. Your edits to `config.xml` are kept, because the bundled copy is only written when the file doesn't already exist.

Copy the OutRun Revision B ROMs (see `roms/roms.txt`) into the `roms/` subfolder. Launch the app once first so the folder exists. Then, from the folder containing your ROMs:

    adb push . /storage/emulated/0/Android/data/com.github.djyt.cannonball/files/roms/

You can also copy them over a USB file transfer (MTP) from a PC. If the ROMs are missing, the app shows a message with this path and exits.

## Controls

CannonBall has no on-screen touch controls yet. To play, connect a gamepad (USB or Bluetooth) or a keyboard. Gamepads are recognised through SDL and `res/gamecontrollerdb.txt`, using the same bindings as the desktop build. The Android Back button closes the app.

## Changing the package name

The package name `com.github.djyt.cannonball` appears in three places:

- `namespace` and `applicationId` in `app/build.gradle`
- the Java package and folder of `MainActivity.java`
