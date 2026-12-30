#!/usr/bin/env bash
# ============================================================
# CannonBall - build the Linux version with Zig, on Linux
#
# Bash counterpart of zig-linux.ps1. Cross-compiles for a PC (x86_64) or a
# Raspberry Pi 4 / 5 (arm64) from any x86_64 or arm64 Linux machine, without
# installing the target's libraries: it downloads Ubuntu 22.04's SDL2 (and
# GLES) packages, checks them against pinned SHA-256 hashes and unpacks them
# into extern/linux-sysroot-<arch>. Zig itself is downloaded into extern/.
#
# The result (glibc 2.31 or newer) runs on Debian 11+, Ubuntu 20.04+ and
# Raspberry Pi OS 11+ (64-bit) with the system's SDL2 installed:
#   sudo apt install libsdl2-2.0-0        # and libgles2 for OpenGL ES
#
# To build with the machine's own compiler and libraries instead, use
# linux-setup.sh. For a .deb package, use zig-linux.ps1 -Deb on Windows.
#
# Usage:
#   ./zig-linux.sh [options]
#
#   --arch x86_64|arm64        Target (default: x86_64)
#   --renderer auto|standard|gles
#                              auto (default): standard on x86_64, gles on arm64
#   --build-type TYPE          Release (default), Debug, RelWithDebInfo, MinSizeRel
#   --build-folder DIR         Build folder (default: build-linux-<arch>)
#   --clean                    Delete the build folder first
#   --no-roms                  Don't copy the ROMs from roms/
#   -h, --help                 Show this help
#
# Needs: cmake, ninja, curl, tar with xz, and dpkg-deb (or ar + zstd).
# ============================================================
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tools/buildlib.sh"

ARCH=x86_64
RENDERER=auto
BUILD_TYPE=Release
BUILD_FOLDER=""
CLEAN=0
NO_ROMS=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --arch)         ARCH="${2:?}"; shift ;;
        --renderer)     RENDERER="${2:?}"; shift ;;
        --build-type)   BUILD_TYPE="${2:?}"; shift ;;
        --build-folder) BUILD_FOLDER="${2:?}"; shift ;;
        --clean)        CLEAN=1 ;;
        --no-roms)      NO_ROMS=no-roms ;;
        -h|--help)      sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)              die "Unknown option: $1 (see --help)" ;;
    esac
    shift
done

# Ubuntu 22.04 (jammy) release packages; keep in step with zig-linux.ps1.
case "$ARCH" in
    x86_64|amd64)
        ARCH=x86_64; TRIPLE=x86_64-linux-gnu; BASE=http://archive.ubuntu.com/ubuntu; DA=amd64
        SHA_DEV=aa75047c41e3e53638930dd13d73b4dc2315cdca576b0974a9fb36ff5391fb7d
        SHA_LIB=22d82568b5f3d90b45a8dbc24b7638917e0dd2e1674c7cda64910aa0c794a14a
        SHA_GLES=d69a414b91f420531e813b08a8b48e594312b29a3b666aa584f221ec19b07346 ;;
    arm64|aarch64)
        ARCH=arm64; TRIPLE=aarch64-linux-gnu; BASE=http://ports.ubuntu.com/ubuntu-ports; DA=arm64
        SHA_DEV=af3746b4c3a6980916ca9e9ec6c6acbf651783752a371014509c01226c2dada7
        SHA_LIB=4af68869b1a1f81ab78c542f8fe1bf43a8239fd2f3082a85ec1cdc2bef7e8122
        SHA_GLES=9bf9ad9dbaa08ffb84bd3af8f128b218590820d939f49bd5ab8de7e242c99677 ;;
    *) die "--arch must be x86_64 or arm64" ;;
esac
PKGS=(
    "libsdl2-dev|pool/universe/libs/libsdl2/libsdl2-dev_2.0.20+dfsg-2build1_$DA.deb|$SHA_DEV|0"
    "libsdl2-2.0-0|pool/main/libs/libsdl2/libsdl2-2.0-0_2.0.20+dfsg-2build1_$DA.deb|$SHA_LIB|0"
    "libgles2|pool/main/libg/libglvnd/libgles2_1.4.0-1_$DA.deb|$SHA_GLES|1"
)

if [[ "$RENDERER" == auto ]]; then
    [[ "$ARCH" == arm64 ]] && RENDERER=gles || RENDERER=standard
fi
case "$RENDERER" in gles) GLES=ON ;; standard) GLES=OFF ;; *) die "--renderer must be auto, standard or gles" ;; esac

section "CannonBall - Linux build (Zig)"
need_tools cmake ninja curl tar xz
command -v dpkg-deb >/dev/null 2>&1 || need_tools ar zstd
echo "Target:   $TRIPLE (glibc 2.31 or newer)"
echo "Renderer: $([[ $GLES == ON ]] && echo 'OpenGL ES 2.0' || echo 'standard (SDL renderer)')"

section "Checking dependencies"
mkdir -p "$EXTERN_DIR"
get_zig
get_boost

SYSROOT="$EXTERN_DIR/linux-sysroot-$ARCH"
mkdir -p "$SYSROOT"
for entry in "${PKGS[@]}"; do
    IFS='|' read -r name path sha is_gles <<< "$entry"
    [[ "$is_gles" == 1 && "$GLES" == OFF ]] && continue
    file="$(basename "$path")"
    if [[ -f "$SYSROOT/.$name" && "$(cat "$SYSROOT/.$name")" == "$file" ]]; then
        echo "$name: already unpacked"; continue
    fi
    echo "$name:"
    deb="$(fetch_pinned "$BASE/$path" "$sha")"
    if command -v dpkg-deb >/dev/null 2>&1; then
        dpkg-deb -x "$deb" "$SYSROOT"
    else
        # A .deb is an ar archive holding data.tar.zst
        (cd "$SYSROOT" && ar p "$deb" data.tar.zst | zstd -dc | tar -x)
    fi
    echo "$file" > "$SYSROOT/.$name"
    echo "  SHA-256 verified, unpacked."
done

[[ -n "$BUILD_FOLDER" ]] || BUILD_FOLDER="build-linux-$ARCH"
[[ "$BUILD_FOLDER" == /* ]] || BUILD_FOLDER="$REPO_DIR/$BUILD_FOLDER"
[[ $CLEAN == 1 ]] && { echo "Cleaning $BUILD_FOLDER"; rm -rf "$BUILD_FOLDER"; }
mkdir -p "$BUILD_FOLDER"

section "Configuring"
# CMAKE_POLICY_VERSION_MINIMUM: CMakeLists.txt asks for CMake 3.3.2, which CMake 4 rejects.
cmake -S "$REPO_DIR/cmake" -B "$BUILD_FOLDER" -G Ninja -Wno-dev \
    -DCMAKE_TOOLCHAIN_FILE="$REPO_DIR/cmake/zig-linux-toolchain.cmake" \
    -DZIG_EXE="$ZIG_EXE" \
    -DZIG_TARGET="$TRIPLE.2.31" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DTARGET=linux-zig.cmake \
    -DCANNONBALL_LINUX_SYSROOT="$SYSROOT" \
    -DCANNONBALL_BOOST_DIR="$BOOST_DIR" \
    -DCANNONBALL_GLES="$GLES" \
    || die "CMake configuration failed. If you changed the target or the renderer, rerun with --clean."

section "Building cannonball (Linux $ARCH)"
ninja -C "$BUILD_FOLDER"

copy_roms "$BUILD_FOLDER/roms" "$NO_ROMS"

section "BUILD COMPLETE"
echo "Linux executable: $BUILD_FOLDER/cannonball"
echo "Copy the whole folder (cannonball, config.xml, res/, roms/) to the target machine, then:"
echo "  sudo apt install libsdl2-2.0-0$([[ $GLES == ON ]] && echo ' libgles2')"
echo "  cd <folder> && ./cannonball"
