#!/usr/bin/env bash
# ============================================================
# CannonBall - build in Docker (Linux, macOS, Git Bash on Windows)
#
# Builds with docker/Dockerfile, so nothing but Docker (with buildx) is needed
# on this machine. The results are written to ./dist:
#
#   dist/linux/     cannonball, config.xml, res/, roms/
#                   (dist/linux/linux_amd64/ etc. when several platforms are built)
#   dist/android/   Cannonball.apk
#
# Usage:
#   ./docker-build.sh [linux|android|all] [options]      (default: linux)
#
#   --platform LIST   Linux target platform(s), comma separated, e.g.
#                     linux/amd64,linux/arm64 (default: this machine's)
#   --no-roms         Leave the ROMs in ./roms out of the output and the APK
#   --apk-name NAME   APK file name without .apk (default: Cannonball)
#   --output DIR      Output folder (default: dist)
#   --no-cache        Rebuild every image layer
#   -h, --help        Show this help
#
# Building for another CPU architecture needs QEMU emulation registered on the
# host once (Docker Desktop has it already):
#   docker run --privileged --rm tonistiigi/binfmt --install arm64
# ============================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

TARGET="linux"
PLATFORM=""
INCLUDE_ROMS=1
APK_NAME="Cannonball"
OUTPUT="dist"
EXTRA=()

usage() {
    sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        linux|android|all) TARGET="$1" ;;
        --platform)  PLATFORM="${2:?--platform needs a value}"; shift ;;
        --no-roms)   INCLUDE_ROMS=0 ;;
        --apk-name)  APK_NAME="${2:?--apk-name needs a value}"; shift ;;
        --output)    OUTPUT="${2:?--output needs a value}"; shift ;;
        --no-cache)  EXTRA+=(--no-cache) ;;
        -h|--help)   usage; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done

if ! docker buildx version >/dev/null 2>&1; then
    echo "Docker with the buildx plugin is required (docker buildx version failed)." >&2
    exit 1
fi

build() {
    # $1 = Dockerfile target, rest = extra docker buildx arguments
    local target="$1"; shift
    local dest="$OUTPUT/$target"
    echo
    echo "=== Building $target -> $dest ==="
    rm -rf "$dest"
    docker buildx build \
        -f docker/Dockerfile \
        --target "$target" \
        --build-arg INCLUDE_ROMS="$INCLUDE_ROMS" \
        --build-arg APK_NAME="$APK_NAME" \
        --output "type=local,dest=$dest" \
        ${EXTRA[@]+"${EXTRA[@]}"} \
        "$@" \
        .
    echo "Output:"
    find "$dest" -maxdepth 2 -type f ! -path '*/res/*' ! -path '*/roms/*' | sed 's/^/  /'
}

if [[ $TARGET == linux || $TARGET == all ]]; then
    if [[ -n $PLATFORM ]]; then
        build linux --platform "$PLATFORM"
    else
        build linux
    fi
fi
if [[ $TARGET == android || $TARGET == all ]]; then
    build android
fi
