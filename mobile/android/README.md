# CannonBall for Android

A minimal Android wrapper for CannonBall. It uses SDL2's Java `SDLActivity` and builds the native code with the NDK through Gradle's CMake integration:

- `libSDL2.so` is built from the SDL2 source release.
- `libmain.so` is the game, built from `cmake/CMakeLists.txt` with `-DTARGET=android.cmake`. It renders with the OpenGL ES 2.0 renderer (`src/main/sdl2/rendergles.cpp`).

It is built for `arm64-v8a` (phones, tablets) and `armeabi-v7a` (Fire TV Sticks, most of which run 32-bit Fire OS). It runs on Android 5.0 (API 21) and later, and appears on both the phone launcher and the Android TV / Fire TV home screen.

## Requirements

- Android Studio (the build uses its bundled JDK; Java 17 or later)
- Android SDK packages:
  - Platform API 36 and its sources
  - Build-Tools 36.0.0
  - NDK 28.2.13676358
  - CMake 3.31.6

Gradle 9.1.0 and the Android Gradle Plugin 9.0.0 are fetched by the Gradle wrapper. You don't need to open the project in Android Studio.

## Build

From the repository root on Windows:

    powershell -ExecutionPolicy Bypass -File mobile\android\Setup-AndroidEnv.ps1

On Linux or macOS:

    mobile/android/setup-android-env.sh

The two scripts do the same thing. The bash version uses the same options in lowercase with dashes: `--no-refresh`, `--install-missing`, `--no-build`, `--no-fetch`, `--persist` (which writes to `~/.profile`), `--studio-path` and `--sdk-path`. Run it with `--help` for the full list. It needs `curl`, `unzip`, `tar` and `sha256sum` (or `shasum` on macOS).

The script:

1. Finds a JDK and the Android SDK, and sets `JAVA_HOME` and `ANDROID_HOME` for the session. It uses Android Studio's bundled JDK; the bash version also accepts an existing `JAVA_HOME` or `java` on the `PATH` if it is version 17 or later.
2. Reads the required versions from `app\build.gradle` and the Gradle files, and checks that the matching SDK packages are installed.
3. Downloads any missing dependencies into `extern\`: the SDL2 2.32.10 source and the Boost 1.88.0 headers. Both are pinned and checked against SHA-256 hashes. Boost is shared with `zig-setup.ps1`.
4. Runs `gradlew :app:assembleDebug`.

The APK is written to `mobile\android\build\Cannonball.apk`. To install it on a connected device:

    adb install -r mobile\android\build\Cannonball.apk

**APK name.** The name comes from `cannonball.apkName` in `gradle.properties`, which defaults to `Cannonball`. To change it for one build, use `-ApkName MyName` (or `--apk-name MyName` with the bash script), or pass `-Pcannonball.apkName=MyName` to Gradle. Gradle's own copy is still written to `app\build\outputs\apk\debug\app-debug.apk`. A release build is written as `<name>-release.apk`.

Useful options:

| Option | Effect |
| --- | --- |
| `-NoRefresh` | Leave out `--refresh-dependencies`; much faster once Gradle has cached everything |
| `-InstallMissing` | Install missing SDK packages with `sdkmanager` (you accept the licences) |
| `-NoBuild` | Only check prerequisites and fetch dependencies |
| `-NoFetch` | Fail instead of downloading missing dependencies |
| `-Persist` | Also save `JAVA_HOME` and `ANDROID_HOME` to your user environment |
| `-StudioPath`, `-SdkPath` | Use these when Android Studio or the SDK isn't found automatically |
| `-ApkName <name>` | Name of the APK in `mobile\android\build\` (default `Cannonball`) |

Once the dependencies are in `extern\`, you can also build with `gradlew.bat :app:assembleDebug` from this folder, or open the folder in Android Studio.

## ROMs and data files

CannonBall keeps its files in the app's external files folder:

    /storage/emulated/0/Android/data/com.github.djyt.cannonball/files/

On first launch it copies the bundled defaults there: `config.xml` and `res/` (`tilemap.bin`, `tilepatch.bin` and `gamecontrollerdb.txt`). Hiscores are saved there too. Your edits to `config.xml` are kept, because bundled files are only copied when they don't already exist.

### ROMs bundled into the APK

If the repository's `roms/` folder contains the OutRun Revision B ROMs (see `roms/roms.txt`), the build bundles them into the APK. The Gradle output then says "Bundling N ROM file(s)". The first launch copies them into the app's `roms/` subfolder. This is the easiest option for devices without easy file access, such as a Fire TV Stick.

An APK built this way contains the ROMs, so keep it for your own devices and don't distribute it. If `roms/` holds only `roms.txt`, the APK contains no ROMs.

### Copying ROMs yourself

Without bundled ROMs, launch the app once so the folder exists, then copy the ROMs into the `roms/` subfolder. From the folder containing your ROMs:

    adb push . /storage/emulated/0/Android/data/com.github.djyt.cannonball/files/roms/

On a phone you can also copy them over a USB file transfer (MTP). If the ROMs are missing, the app shows a message with this path and exits.

## Controls

**Gamepad (e.g. Xbox controller).** CannonBall uses the first connected game controller with analog sticks: USB, or paired over Bluetooth. If one connects or disconnects while the game is running, it switches over. The bindings are the same as the desktop build:

| Control | Xbox controller |
| --- | --- |
| Steer | Left stick |
| Accelerate / brake | Right / left trigger (also RB / LB) |
| Gear (toggles low/high) | A |
| Start | Start (Menu) |
| Coin | Y |
| Change view | X |
| Menu during a game / back one level in menus | Back (View) |
| Navigate menus | D-pad or left stick, A or Start to select |

**On-screen touch controls.** On phones and tablets without a gamepad, an overlay appears. Its layout depends on where you are.

*During a game* (including the attract mode):

- steering ◀ ▶ at the bottom left
- BRAKE and GAS at the bottom right, with LO and HI gear above them
- COIN and START at the top left
- MENU at the top right, which leaves the game for the CannonBall menus

*In the CannonBall menus:*

- a D-pad at the bottom left. ▲ ▼ move the cursor and repeat while held. ◀ ▶ pick the course on the time trial map.
- SELECT and BACK at the bottom right. BACK goes up one menu level, the same as choosing BACK in the list.

Several fingers work at once, and a finger can slide between buttons. LO and HI select a gear directly. The overlay is hidden while a gamepad is connected, and comes back when it disconnects.

**TV remote.** On TVs with no gamepad, the remote can drive the menus, but it can't drive the car:

| Remote | Action |
| --- | --- |
| D-pad | Move the cursor (left / right pick the course on the time trial map) |
| Centre (select) | Select |
| Back | Back one menu level; during a game, the CannonBall menu |
| Menu (☰) | The CannonBall menu |

**Back button / gesture.** Back works the same way on phones: back one menu level, or the menu during a game. On the main menu it closes the app.

## Fire TV (sideloading)

1. On the Fire TV, go to **Settings > My Fire TV > About** and click the device name seven times to unlock **Developer options**.
2. In **Settings > My Fire TV > Developer options**, turn on **ADB debugging** and allow **Apps from Unknown Sources**.
3. Find the IP address in **Settings > My Fire TV > About > Network**.
4. Pair the Xbox controller in **Settings > Controllers & Bluetooth Devices > Game Controllers**. Hold the controller's pair button until the Xbox logo flashes quickly.
5. Install from the PC (accept the debugging prompt on the TV the first time):

        adb connect <fire-tv-ip>:5555
        adb -s <fire-tv-ip>:5555 install -r mobile\android\build\Cannonball.apk

CannonBall then appears under **Your Apps & Channels**. Build with ROMs in `roms/` so the APK includes them (see above). Otherwise, push them over the same adb connection to the path shown in "Copying ROMs yourself".

**50 Hz TVs.** OutRun's game logic runs at 60 (or 30) frames per second. When the display refreshes at a different rate, for example a TV set to 50 Hz, CannonBall stops pacing itself on vsync. It times frames itself instead, which keeps the game at the right speed and the sound smooth. The cost is some judder in the scrolling, so a 60 Hz output mode on the Fire TV still looks best. A real 50 fps game mode isn't possible, because it would run the whole game about 17% slow.

## Crash reports

On devices without easy access to logcat, such as a Fire TV Stick, CannonBall records why it stopped. If the last session ended in a crash, or Android ended it without a crash being recorded, the next launch shows a report on screen. The report includes the crash location (for example `libmain.so+0x1a2b3c`), a backtrace and the last log lines. It is also saved as `last-crash.txt` in the data folder.

To turn the addresses into source lines, use `llvm-addr2line` from the NDK with the unstripped library from the same build. For a Fire TV Stick (32-bit):

    llvm-addr2line -Cfe app/build/intermediates/cxx/Release/<hash>/obj/armeabi-v7a/libmain.so 0x1a2b3c

No report after an unexpected return to the launcher means the app was asked to quit, for example by the Back button.

## Changing the package name

The package name `com.github.djyt.cannonball` appears in three places:

- `namespace` and `applicationId` in `app/build.gradle`
- the Java package and folder of `MainActivity.java`
