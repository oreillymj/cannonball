# syntax=docker/dockerfile:1
# check=skip=FromPlatformFlagConstDisallowed
# (The Android stages pin linux/amd64 on purpose: the NDK is x86-64 only.)
# ============================================================
# CannonBall - containerised builds
#
# Builds with nothing installed on the host except Docker (with BuildKit/buildx),
# so the same commands work from Linux, macOS and Windows. Use the wrappers in
# the repository root: ./docker-build.sh or .\docker-build.ps1. They run, for example:
#
#   docker buildx build -f docker/Dockerfile --target linux   --output type=local,dest=dist/linux .
#   docker buildx build -f docker/Dockerfile --target android --output type=local,dest=dist/android .
#
# Targets (the final, exported stages contain only the build output):
#   linux    cannonball for Linux (Ubuntu 24.04 toolchain, system SDL2), with
#            config.xml, res/ and roms/. Any --platform Docker can run, e.g.
#            linux/amd64 or linux/arm64 (other architectures need QEMU binfmt).
#   android  Cannonball.apk (debug-signed, arm64-v8a + armeabi-v7a). The
#            Android NDK only runs on x86-64, so this stage always builds as
#            linux/amd64 (emulated on ARM hosts).
#
# Build arguments:
#   INCLUDE_ROMS=1   ROMs from ./roms go into the output (Linux roms/ folder,
#                    bundled into the APK). Set 0 to leave them out.
#   APK_NAME=...     APK file name without .apk (default Cannonball).
# ============================================================

ARG UBUNTU=ubuntu:24.04

# ------------------------------------------------------------
# Linux
# ------------------------------------------------------------
FROM ${UBUNTU} AS linux-build
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config \
        libsdl2-dev libboost-dev libgl-dev libgles-dev \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .
ARG INCLUDE_ROMS=1
RUN if [ "$INCLUDE_ROMS" != 1 ]; then find roms -type f ! -name roms.txt -delete; fi \
 && ./linux-setup.sh --no-install --clean --build-folder build-docker

FROM scratch AS linux
COPY --from=linux-build /src/build-docker/cannonball /
COPY --from=linux-build /src/build-docker/config.xml /
COPY --from=linux-build /src/build-docker/res /res
COPY --from=linux-build /src/build-docker/roms /roms

# ------------------------------------------------------------
# Android
# ------------------------------------------------------------
FROM --platform=linux/amd64 ${UBUNTU} AS android-sdk
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
        openjdk-17-jdk-headless curl ca-certificates unzip xz-utils \
 && rm -rf /var/lib/apt/lists/*

ENV JAVA_HOME=/usr/lib/jvm/java-17-openjdk-amd64 \
    ANDROID_HOME=/opt/android-sdk
ENV PATH=$ANDROID_HOME/cmdline-tools/latest/bin:$PATH

# Android SDK Command-line Tools 19.0 (pinned; SHA-1 matches Google's repository2-3.xml)
ARG CMDLINE_TOOLS_URL=https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip
ARG CMDLINE_TOOLS_SHA256=7ec965280a073311c339e571cd5de778b9975026cfcbe79f2b1cdcb1e15317ee
RUN curl -fsSL -o /tmp/clt.zip "$CMDLINE_TOOLS_URL" \
 && echo "$CMDLINE_TOOLS_SHA256  /tmp/clt.zip" | sha256sum -c - \
 && mkdir -p "$ANDROID_HOME/cmdline-tools" \
 && unzip -q /tmp/clt.zip -d "$ANDROID_HOME/cmdline-tools" \
 && mv "$ANDROID_HOME/cmdline-tools/cmdline-tools" "$ANDROID_HOME/cmdline-tools/latest" \
 && rm /tmp/clt.zip

# The SDK packages mobile/android/app/build.gradle requires. Keep in step with it
# (setup-android-env.sh checks them again, and fails if they no longer match).
RUN yes | sdkmanager --licenses > /dev/null \
 && sdkmanager --install \
        "platforms;android-36" \
        "sources;android-36" \
        "build-tools;36.0.0" \
        "ndk;28.2.13676358" \
        "cmake;3.31.6" \
        > /dev/null

FROM android-sdk AS android-build
WORKDIR /src
COPY . .
ARG INCLUDE_ROMS=1
ARG APK_NAME=Cannonball
# Caches: Gradle downloads, the SDL2/Boost sources the script fetches, and the
# native (CMake) and Gradle intermediates, so rebuilds don't start from scratch.
RUN --mount=type=cache,id=cannonball-gradle,target=/root/.gradle \
    --mount=type=cache,id=cannonball-extern,target=/src/extern \
    --mount=type=cache,id=cannonball-cxx,target=/src/mobile/android/app/.cxx \
    --mount=type=cache,id=cannonball-appbuild,target=/src/mobile/android/app/build \
    if [ "$INCLUDE_ROMS" != 1 ]; then find roms -type f ! -name roms.txt -delete; fi \
 && mobile/android/setup-android-env.sh --sdk-path "$ANDROID_HOME" --no-refresh --apk-name "$APK_NAME" \
 && mkdir -p /out \
 && cp "mobile/android/build/$APK_NAME.apk" /out/

FROM scratch AS android
COPY --from=android-build /out/ /
