#!/usr/bin/env bash
# ============================================================
# CannonBall - build on Linux (or macOS for Android / web)
#
#   ./build.sh [target] [options]
#
# Targets:
#   windows      cannonball.exe for Windows, cross-compiled with Zig (zig-windows.sh)
#   linux        Linux PC, x86_64: on an x86_64 machine with its own compiler and
#                libraries (linux-setup.sh), otherwise cross-compiled (zig-linux.sh)
#   raspberrypi  Raspberry Pi 4 / 5, 64-bit Raspberry Pi OS: on the Pi itself
#                (linux-setup.sh, OpenGL ES), otherwise cross-compiled (zig-linux.sh)
#   android64    Android APK for 64-bit phones and tablets, arm64-v8a
#                (mobile/android/setup-android-env.sh)
#   firestick    Android APK for Fire TV Sticks, armeabi-v7a (32-bit Fire OS)
#   web          WebAssembly, for web browsers (web-build.sh)
#
# Without a target, the one named in the BUILD_TARGET file is built: each
# platform branch (Windows_Build, Linux_Build, ...) sets its own. Any other
# options are passed to the script that does the build, e.g.
#   ./build.sh --clean
#   ./build.sh android64 --install-missing
# ============================================================
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGETS="windows linux raspberrypi android64 firestick web"

usage() { sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; }

TARGET=""
if [[ $# -gt 0 ]]; then
    first="$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]')"
    case " $TARGETS " in *" $first "*) TARGET="$first"; shift ;; esac
    [[ -z "$TARGET" && "${1:-}" =~ ^(-h|--help)$ ]] && { usage; exit 0; }
fi
if [[ -z "$TARGET" && -f "$ROOT/BUILD_TARGET" ]]; then
    TARGET="$(tr -d '\r\n ' < "$ROOT/BUILD_TARGET" | tr '[:upper:]' '[:lower:]')"
fi
case " $TARGETS " in
    *" $TARGET "*) ;;
    *) echo "Usage: ./build.sh <target> [options]"; echo "Targets: $TARGETS"
       echo "(On a platform branch, BUILD_TARGET names the default target.)"; exit 1 ;;
esac

contains() { local want="$1" a; shift; for a in "$@"; do [[ "$a" == "$want" ]] && return 0; done; return 1; }

HOST_OS="$(uname -s)"
HOST_ARCH="$(uname -m)"

android() {
    # Read by mobile/android/app/build.gradle (Gradle project property cannonballAbis).
    export ORG_GRADLE_PROJECT_cannonballAbis="$1"
    local name="$2"; shift 2
    local extra=()
    contains --apk-name "$@"   || extra+=(--apk-name "$name")
    contains --no-refresh "$@" || extra+=(--no-refresh)
    echo "Android ABIs: $ORG_GRADLE_PROJECT_cannonballAbis"
    exec "$ROOT/mobile/android/setup-android-env.sh" ${extra[@]+"${extra[@]}"} "$@"
}

echo "CannonBall: building target '$TARGET'"
case "$TARGET" in
    windows)
        exec "$ROOT/zig-windows.sh" "$@" ;;
    linux)
        if [[ "$HOST_OS" == Linux && "$HOST_ARCH" == x86_64 ]]; then
            exec "$ROOT/linux-setup.sh" "$@"
        else
            exec "$ROOT/zig-linux.sh" --arch x86_64 "$@"
        fi ;;
    raspberrypi)
        if [[ "$HOST_OS" == Linux && "$HOST_ARCH" =~ ^(aarch64|arm64)$ ]]; then
            exec "$ROOT/linux-setup.sh" --gles "$@"
        else
            extra=()
            contains --build-folder "$@" || extra+=(--build-folder build-raspberrypi)
            exec "$ROOT/zig-linux.sh" --arch arm64 ${extra[@]+"${extra[@]}"} "$@"
        fi ;;
    android64) android arm64-v8a   Cannonball-Android64 "$@" ;;
    firestick) android armeabi-v7a Cannonball-FireTV    "$@" ;;
    web)       exec "$ROOT/web-build.sh" "$@" ;;
esac
