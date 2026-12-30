Cannonball - OutRun Engine
==========================

CannonBall is an souped up game engine for the OutRun arcade game. The original 68000 and Z80 assembler code has been rewritten in C++. This makes it possible to make improvements suitable for modern platforms, including a higher frame-rate and widescreen support. It requires the original ROMs, as these contain elements including the graphics and audio data. 

* For an overview of CannonBall and its features, please read the [manual](https://github.com/djyt/cannonball/wiki).
* [Reassembler Blog](http://reassembler.blogspot.co.uk/)
* [Twitter](https://twitter.com/djyt)

Please note that I  maintain the Windows build of CannonBall. Whilst I strive to ensure this is a fully cross-platform project that compiles across Linux, Wii, Mac, Pi4 etc. I do not maintain those ports. Port specific issues should be raised with the respective person. 

Thank you! 
Chris White (Project Creator). 


Getting Started
---------------

CannonBall is coded in C++ and makes use of the SDL 2 and Boost libraries. 

CannonBall has been successfully built for Windows, Mac OS X, Linux, Open Pandora and the Raspberry Pi.

CannonBall can use OpenGL, OpenGLES (mobile platforms) or plain SDL2 for rendering. 

I have recently deprecated support for SDL 1, to focus on SDL 2. But feel free to grab an older version from github if you need it. 

* Install your favourite C++11 environment (e.g. GCC, Visual Studio, Xcode, MingGW etc.)
* Install [CMake](http://www.cmake.org/). This generates your platform and compiler build files. 
* Extract the [Boost Library](http://www.boost.org/) somewhere, for example: c:\coding\lib\boost_1_74_0  Note that Boost does not need to be compiled, as only the header libraries are used. This keeps things nice and lightweight.
* Extract the [SDL Development Library](https://www.libsdl.org/download-2.0.php) somewhere, for example: c:\coding\lib\SDL2-2.0.12
* Read the SDL documentation & build the SDL Library for your system.
* Windows only: I needed to copy cannonball/cmake/windows_copy_to_sdl2_lib_directory/sdl2-config.cmake to c:\coding\lib\SDL2-2.0.12
* Windows only: download and install the [Direct 8.1 SDK](https://archive.org/details/dx81sdk_full). This is used for force-feedback and a legacy from when I was using SDL 1. I should update it sometime to use SDL 2 instead. 
* Extract the Cannonball code somewhere, for example: c:\coding\cannonball
* You may need to create a .cmake file for your system to configure specific options. See the cmake subdirectory for more details.

Build
-----

* Run CMake to generate the relevant build files for your compiler. You can optionally pass -DTARGET=filename to pass a custom .cmake file
* Compile using your chosen compiler. Further details below.

### One command: build.bat and build.sh

`build.bat` (Windows) and `./build.sh` (Linux) build any platform from either kind of machine, fetching what they need:

    build.bat <target> [options]
    ./build.sh <target> [options]

| Target | Result | On Windows | On Linux |
|---|---|---|---|
| `windows` | `cannonball.exe` | `zig-setup.ps1` | `zig-windows.sh` (cross-compiled with Zig) |
| `linux` | Linux PC (x86_64) | `zig-linux.ps1 -Arch x86_64` | `linux-setup.sh` on an x86_64 machine; otherwise `zig-linux.sh` |
| `raspberrypi` | Raspberry Pi 4 / 5, 64-bit Raspberry Pi OS (OpenGL ES) | `zig-linux.ps1 -Arch arm64` | `linux-setup.sh --gles` on the Pi; otherwise `zig-linux.sh --arch arm64` |
| `android64` | `Cannonball-Android64.apk`, for 64-bit phones and tablets (arm64-v8a) | `mobile\android\Setup-AndroidEnv.ps1` | `mobile/android/setup-android-env.sh` |
| `firestick` | `Cannonball-FireTV.apk`, for Fire TV Sticks (armeabi-v7a, which every Fire TV device runs) | as `android64` | as `android64` |
| `web` | WebAssembly site for web browsers | `web-build.ps1` | `web-build.sh` |

Other options go to the script in the table, so they are the ones described in the sections below. For example, `build.bat raspberrypi -Deb` also makes a Debian package, and `./build.sh windows --clean` rebuilds from scratch. On Windows, the `linux`, `raspberrypi` and `web` targets first run `zig-setup.ps1 -ToolsOnly`, which installs CMake, Ninja and Zig if they're missing. The Linux scripts download Zig and Emscripten into `extern/` themselves, and need `cmake`, `ninja-build`, `curl`, `xz-utils`, `unzip`, `zstd`, `git` and `python3` from the system. The Android targets need Android Studio and its SDK components: see `ANDROID_STUDIO_SETUP.md` on the `Android64bit_Build` and `FireStick_Build` branches, or [mobile/android/README.md](mobile/android/README.md).

**Platform branches.** The branches `Windows_Build`, `Linux_Build`, `RaspberryPi_Build`, `Android64bit_Build`, `FireStick_Build` and `WebAssembly` each name their platform in a `BUILD_TARGET` file. On those branches, `build.bat` or `./build.sh` with no target builds that platform. All branches contain the whole source tree, so changes can be merged between them.

### Visual Studio 2019 Community Edition

* Create to the sub-directory you want to create your build files in (e.g. or vs_build)

    cmake -G "Visual Studio 16 2019" ../cmake

* Open the created CannonBall solution in VS 2019. 
* Right click and choose 'Set as StartUp project'. 
* Set working directory to something sensible. Right click -> Configuration properties -> Debugging
* Ensure config.xml is in the working directory. _You can specify an alternate location on the command line_
* Edit config.xml to reflect the paths of your roms and res directories. By default, they should be in the working directory.
* Copy the OutRun revision B romset to the roms subdirectory. 
* You can then compile, debug and run from Visual Studio as expected.

### Windows with Zig (no Visual Studio required)

`zig-setup.ps1` builds CannonBall using [Zig](https://ziglang.org/) as the C++ compiler. It needs no Visual Studio, MinGW or DirectX SDK, and it downloads everything else for you.

From the repository root, run:

    powershell -ExecutionPolicy Bypass -File zig-setup.ps1

The script:

1. Installs CMake, Ninja and Zig 0.17.0 if they are missing. It asks for Administrator rights only when it needs to install something.
2. Generates the Zig CMake toolchain (`zig-windows.cmake`) and its wrapper scripts (`zig-*.cmd`) in the repository root.
3. Downloads SDL2 (MinGW package) and the Boost headers into `extern/`. Both versions are pinned and their SHA-256 hashes are verified.
4. Configures `cmake/` with `-DTARGET=win64-zig.cmake` and builds with Ninja.
5. Copies `SDL2.dll` and any ROMs from `roms/` next to the executable.

The result is `build\cannonball.exe`, with `config.xml`, `res\` and `roms\` alongside it. Run it from the `build` folder.

**ROMs:** ROMs are not needed to build, only to play. Copy the OutRun Revision B romset (see `roms/roms.txt`) into `roms/` and rerun the script, or copy the files straight into `build\roms\`.

**Options:**

| Option | Effect |
| --- | --- |
| `-BuildType <type>` | `Release` (default), `Debug`, `RelWithDebInfo` or `MinSizeRel` |
| `-Clean` | Delete the build folder first. Required after changing the Zig install or the toolchain file. |
| `-BuildFolder <name>` | Build directory name (default `build`) |
| `-GitPull` | Run `git pull --ff-only` on this repository first, installing Git if necessary |
| `-BackupFiles` | Keep timestamped copies of the regenerated toolchain and wrapper files |
| `-NoPause` | Don't wait for ENTER at the end (useful for automation) |

Example of a clean debug build:

    powershell -ExecutionPolicy Bypass -File zig-setup.ps1 -Clean -BuildType Debug

Each run writes a log to `logs/`. Running the script again reuses the files already downloaded to `extern/` and only rebuilds what has changed.

**Building manually:** once the script has run at least once, you can rebuild without it:

    cmake -S cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=../zig-windows.cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DTARGET=win64-zig.cmake
    ninja -C build

### Linux

`linux-setup.sh` builds CannonBall with your distribution's own compiler and libraries. From the repository root, run:

    ./linux-setup.sh

The script:

1. Checks for a C++ compiler, CMake, Ninja, pkg-config, and the SDL2, Boost and OpenGL (or OpenGL ES) development files.
2. Installs anything missing with `apt`, `dnf`, `pacman` or `zypper`, using `sudo`. With `--no-install` it only prints the install command.
3. Configures `cmake/` with `-DTARGET=linux.cmake` (or `linux-gles.cmake`, see below) and builds with Ninja.
4. Copies any ROMs from `roms/` into `build/roms/`.

The result is `build/cannonball`. Run it from the `build` folder. Options mirror the Windows script: `--clean`, `--build-type <type>`, `--build-folder <name>` and `--git-pull`. Each run writes a log to `logs/`.

**Raspberry Pi 4 / 5 and other ARM boards.** Run the same script on the board, using 64-bit Raspberry Pi OS. On ARM it builds the OpenGL ES 2.0 renderer, the one the Android build uses (`cmake/linux-gles.cmake`, with `libgles-dev`). That suits the Pi's GPU, and it also runs from the console without a desktop, through SDL's KMS/DRM video driver. `--gles` picks this renderer on any machine, and `--no-gles` picks the standard one even on ARM. (`cmake/pi4-opengles.cmake` is the original author's Pi 4 file for cross-compiling from Windows with VisualGDB; the script doesn't use it.)

**Building for Linux on Windows.** `zig-linux.ps1` cross-compiles the Linux version on Windows with Zig, with no Docker, WSL or Linux machine needed. It uses the Zig, CMake and Ninja that `zig-setup.ps1` installs, so run that once first. From the repository root, run:

    powershell -ExecutionPolicy Bypass -File zig-linux.ps1                 # PC (x86_64)
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch arm64     # Raspberry Pi 4 / 5

The script downloads Ubuntu 22.04's SDL2 packages and checks them against pinned SHA-256 hashes; they provide the headers and libraries to link against. It unpacks them into `extern/linux-sysroot-<arch>/` and builds `build-linux-<arch>/`, which contains `cannonball`, `config.xml`, `res/` and `roms/`. Copy that whole folder to the Linux machine. As `linux-setup.sh` does, it builds the standard renderer on x86_64 and OpenGL ES on arm64; `-Renderer standard|gles` overrides that. Other options: `-Clean`, `-BuildType <type>`, `-BuildFolder <name>`, `-NoRoms`.

The executable needs glibc 2.31 or newer and the target machine's own SDL2 (built against 2.0.20), plus `libGLESv2` for the OpenGL ES build. That covers Debian 12, Ubuntu 22.04 and Raspberry Pi OS 12 or newer:

    sudo apt install libsdl2-2.0-0        # and libgles2 for the OpenGL ES build
    chmod +x cannonball
    ./cannonball

To build both versions into the Windows `build` folder, each in its own subfolder with `config.xml`, `res/` and `roms/`, run:

    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch x86_64 -BuildFolder build\linux-x86_64
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch arm64  -BuildFolder build\linux-arm64

To copy one to the Linux machine, pack it with Windows' `tar`, which keeps the executable permission (zip files and Windows shares usually lose it):

    tar -czf cannonball-linux-arm64.tar.gz -C build\linux-arm64 cannonball config.xml res roms

Then, on the Linux machine:

    mkdir cannonball && tar -xzf cannonball-linux-arm64.tar.gz -C cannonball
    cd cannonball && ./cannonball

**Debian package.** Add `-Deb` to make an installable package for Ubuntu, Debian and Raspberry Pi OS. It is built on Windows too, with no Linux tools:

    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch x86_64 -BuildFolder build\linux-x86_64 -Deb
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch arm64  -BuildFolder build\linux-arm64  -Deb

This writes `cannonball_<version>_amd64.deb` or `cannonball_<version>_arm64.deb` into the build folder. On the Linux machine, install it with `apt`, which also installs SDL2 (and `libgles2`) if they are missing:

    sudo apt install ./cannonball_<version>_arm64.deb

CannonBall then appears in the Games section of the applications menu, or you can run `cannonball`. The package installs:

| Path | Contents |
|---|---|
| `/usr/games/cannonball` | Launcher script |
| `/usr/lib/games/cannonball/cannonball` | The game |
| `/usr/share/games/cannonball/` | Default `config.xml`, `res/` and `roms.txt` |
| `/usr/share/games/cannonball/roms/` | The ROMs from `roms/`, if you have them (not with `-NoRoms`) |
| `/usr/share/applications/cannonball.desktop` | Menu entry |
| `/usr/share/icons/hicolor/256x256/apps/cannonball.png` | Icon |

The game reads its files from, and saves settings and high scores to, the folder it runs in. So the launcher runs it from `~/.local/share/cannonball`, copying the default `config.xml` there on first run. If `roms/` has the ROMs, they go into the package too, installed in `/usr/share/games/cannonball/roms/` for every user, so the game runs straight after installing. `-NoRoms` leaves them out. A user's own ROMs in `~/.local/share/cannonball/roms` take priority over the packaged ones. If there are none in either place, the launcher shows a message saying where to put them. `-Maintainer "Name <email>"` sets the package's maintainer; by default it is the name and email on your git commits. Remove the package with `sudo apt remove cannonball`.

### Web browser (WebAssembly)

`web-build.ps1` builds CannonBall to run in a web browser, with the ROMs from `roms/` embedded. It uses [Emscripten](https://emscripten.org/), which provides SDL2 for the browser: WebGL for graphics, Web Audio for sound and the Gamepad API for joypads. Zig can compile to WebAssembly too, but it has no browser SDL2. On first run, the script installs a pinned Emscripten into `extern/emsdk/` (about 1 GB). It also needs CMake and Ninja (`zig-setup.ps1` installs them), Git and Python.

    powershell -ExecutionPolicy Bypass -File web-build.ps1

The result is in `build/web/site/`: `index.html` (the launcher page, from `web/index.html`), `cannonball.js`, `cannonball.wasm` and `cannonball.data`. The same files run on any device, because each browser compiles the WebAssembly for its own processor. They must be served by a web server; opening `index.html` from disk doesn't work. To try it locally:

    python -m http.server 8000 --directory build\web\site

Then open http://localhost:8000/. The game starts after a click or key press, because browsers only allow sound after one. Keys: arrows to steer, `Z` to accelerate, `X` to brake, `Space` to change gear, `1` or `Enter` to start, and `Esc` for the menu. A gamepad appears to the page once you press one of its buttons.

`-Deploy user@host` copies the site to a Linux web server over SSH, into `/var/www/html/cannonball` (change it with `-DeployPath`). To deploy without `sudo`, give that user the folder once on the server:

    sudo install -d -o <user> -g <user> /var/www/html/cannonball

`cannonball.data` contains the ROMs, and anyone who can open the page can download it. Keep it on your own network. `-BuildType Debug` adds Emscripten's run-time checks and function names to error messages in the browser console.

### Android

A minimal Android project (SDL2 + NDK, built with Gradle) lives in `mobile/android`. To build a debug APK on Windows, run:

    powershell -ExecutionPolicy Bypass -File mobile\android\Setup-AndroidEnv.ps1

On Linux or macOS, run:

    mobile/android/setup-android-env.sh

See [mobile/android/README.md](mobile/android/README.md) for the requirements, ROMs (they can be bundled into the APK), controls (gamepad or on-screen touch) and sideloading onto a Fire TV.

### Docker (any host)

`docker/Dockerfile` builds the Linux version and the Android APK inside containers, so the only requirement is Docker with buildx: Docker Engine on Linux, or Docker Desktop on Windows and macOS. From the repository root, run:

    ./docker-build.sh linux          # or: android, all

On Windows, use PowerShell:

    powershell -ExecutionPolicy Bypass -File docker-build.ps1 android

The results go to `dist/`:

- `dist/linux/` contains `cannonball`, `config.xml`, `res/` and `roms/`. The executable is built on Ubuntu 24.04 and needs that system's SDL2 at run time, so on the target machine install `libsdl2-2.0-0` (or your distribution's SDL2 package). Run it from that folder.
- `dist/android/` contains `Cannonball.apk`.

Options (PowerShell names in brackets):

| Option | Effect |
| --- | --- |
| `--platform linux/amd64,linux/arm64` (`-Platform`) | Build the Linux version for other CPU architectures. Each one goes to its own subfolder, such as `dist/linux/linux_arm64/`. |
| `--no-roms` (`-NoRoms`) | Leave the ROMs in `roms/` out of the output and the APK |
| `--apk-name <name>` (`-ApkName`) | APK file name (default `Cannonball`) |
| `--output <dir>` (`-Output`) | Output folder (default `dist`) |
| `--no-cache` (`-NoCache`) | Rebuild every image layer |

The first Android build downloads the Android SDK, NDK and CMake (about 3 GB) into a Docker image layer. Later builds reuse it, along with cached Gradle downloads and native build files. The Android NDK only runs on x86-64, so on an ARM host (such as an Apple Silicon Mac) that stage runs under emulation and is much slower.

Building Linux for a different architecture needs QEMU emulation. Docker Desktop includes it. On Docker Engine, register it once with:

    docker run --privileged --rm tonistiigi/binfmt --install arm64

### Repaired sound samples (optional)

OutRun shipped with a faulty sample ROM, `opr-10188.71`, which distorts some percussion in most of the music ([details](https://reassembler.blogspot.com/2013/01/outrun-original-game-shipped-with.html)). To create the repaired `opr-10188.71f` next to it in `roms/`, run:

    python tools/fix-pcm-rom.py

The script downloads Chris White's OutRun Enhanced Edition package, which contains the patch (free for non-commercial use), and checks the patch and the resulting ROM before writing it. If you already have the package, pass it with `--patch <file>`. Then turn on **Settings > Sound > Fix Samples** in CannonBall. Builds include `opr-10188.71f` along with the other ROMs; the Android app copies it over on its next launch.

To apply any of the Enhanced Edition bsdiff patches yourself, use `tools/rompatch.py SOURCE PATCH DEST`. It checks the patch, the source ROM and the result by CRC32, and writes nothing unless all three match. For example:

    python tools/rompatch.py roms/opr-10188.71 patches/patch-opr-10188.71 roms/opr-10188.71f

`python tools/rompatch.py --help` lists every known patch, with an example and a description of each. The four `patch-epr-*` patches build the Enhanced Edition program ROMs for arcade boards or MAME. CannonBall doesn't use those, so write them outside `roms/`. The `patches/` folder is ignored by git.
