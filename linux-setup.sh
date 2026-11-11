#!/usr/bin/env bash
# ============================================================
# CannonBall (OutRun engine) - Linux setup and build
#
# Linux counterpart of zig-setup.ps1, using the distribution's own
# toolchain and libraries (no Zig, nothing downloaded by hand):
#
#   - Installs missing build dependencies with the system package manager
#     (apt, dnf, pacman or zypper; uses sudo): a C++ compiler, CMake, Ninja,
#     and the SDL2, Boost and OpenGL (or OpenGL ES) development packages
#   - Optionally updates this repository (--git-pull)
#   - Configures cmake/CMakeLists.txt with TARGET=linux.cmake, or
#     linux-gles.cmake for the OpenGL ES renderer
#   - Builds cannonball with Ninja
#   - Copies any ROMs from ./roms next to the executable
#
# ROMs are not needed to build. Place the OutRun Revision B ROMs in
# ./roms (see roms/roms.txt) and they are copied to <build>/roms.
#
# Usage:
#   ./linux-setup.sh [options]
#
#   --git-pull            git pull --ff-only this repository first
#   --clean               delete the build folder before configuring
#   --build-type TYPE     Release (default), Debug, RelWithDebInfo, MinSizeRel
#   --build-folder NAME   build directory name (default: build)
#   --no-install          don't install missing packages; just report them
#   --gles                use the OpenGL ES 2.0 renderer (the default on ARM,
#                         e.g. Raspberry Pi 4 / 5)
#   --no-gles             use the standard renderer, even on ARM
#   -h, --help            show this help
#
# Raspberry Pi 4 / 5: use 64-bit Raspberry Pi OS. On ARM the script picks
# the OpenGL ES renderer (the one the Android build uses), which suits the
# Pi's GPU and also runs from the console without a desktop.
# ============================================================

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

GIT_PULL=0
CLEAN=0
BUILD_TYPE="Release"
BUILD_FOLDER="build"
NO_INSTALL=0
RENDERER=auto

usage() {
    sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --git-pull)      GIT_PULL=1 ;;
        --clean)         CLEAN=1 ;;
        --build-type)    BUILD_TYPE="${2:?--build-type needs a value}"; shift ;;
        --build-folder)  BUILD_FOLDER="${2:?--build-folder needs a value}"; shift ;;
        --no-install)    NO_INSTALL=1 ;;
        --gles)          RENDERER=gles ;;
        --no-gles)       RENDERER=standard ;;
        -h|--help)       usage; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done

case "$BUILD_TYPE" in
    Release|Debug|RelWithDebInfo|MinSizeRel) ;;
    *) echo "Invalid --build-type: $BUILD_TYPE" >&2; exit 2 ;;
esac

# Renderer: OpenGL ES on ARM boards (Raspberry Pi etc.) unless told otherwise.
ARCH="$(uname -m)"
if [[ $RENDERER == auto ]]; then
    case "$ARCH" in
        aarch64|arm64|armv7*|armv6*) RENDERER=gles ;;
        *)                           RENDERER=standard ;;
    esac
fi
if [[ $RENDERER == gles ]]; then
    CMAKE_TARGET=linux-gles.cmake
    RENDERER_TEXT="OpenGL ES 2.0 (cmake/linux-gles.cmake)"
else
    CMAKE_TARGET=linux.cmake
    RENDERER_TEXT="standard (cmake/linux.cmake)"
fi


# ------------------------------------------------------------
# Logging: everything below also goes to logs/linux-setup_<time>.log
# ------------------------------------------------------------

LOG_DIR="$SCRIPT_DIR/logs"
mkdir -p "$LOG_DIR"
LOG_FILE="$LOG_DIR/linux-setup_$(date +%d_%m_%Y_%H_%M_%S).log"
exec > >(tee -a "$LOG_FILE") 2>&1

banner() {
    echo
    echo "============================================================"
    echo " $1"
    echo "============================================================"
    echo
}

on_error() {
    local code=$?
    echo
    echo "============================================================"
    echo " BUILD FAILED (exit code $code)"
    echo "============================================================"
    echo
    echo "Log file:"
    echo "  $LOG_FILE"
    exit "$code"
}
trap on_error ERR

banner "CannonBall - Linux Setup"
echo "Project directory:"
echo "  $SCRIPT_DIR"
echo
echo "Log file:"
echo "  $LOG_FILE"
echo
echo "Build type:  $BUILD_TYPE"
echo "Machine:     $ARCH"
echo "Renderer:    $RENDERER_TEXT"
echo "Git pull:    $([[ $GIT_PULL -eq 1 ]] && echo 'ENABLED (--git-pull)' || echo 'DISABLED')"


# ------------------------------------------------------------
# Update repository
# ------------------------------------------------------------

if [[ $GIT_PULL -eq 1 ]]; then
    banner "Updating CannonBall source repository"
    command -v git >/dev/null || { echo "git is required for --git-pull" >&2; exit 1; }
    [[ -d "$SCRIPT_DIR/.git" ]] || { echo "$SCRIPT_DIR is not a Git repository." >&2; exit 1; }
    git -C "$SCRIPT_DIR" pull --ff-only
    echo
    echo "CannonBall repository is up to date."
fi


# ------------------------------------------------------------
# Build dependencies
# ------------------------------------------------------------

banner "Checking build dependencies"

# Package manager and the package names it uses for each requirement.
PM=""
if   command -v apt-get >/dev/null; then PM=apt
elif command -v dnf     >/dev/null; then PM=dnf
elif command -v pacman  >/dev/null; then PM=pacman
elif command -v zypper  >/dev/null; then PM=zypper
fi

pkg_for() {
    # $1 = requirement: compiler cmake ninja sdl2 boost gl gles pkgconfig
    case "$PM:$1" in
        apt:compiler)    echo "build-essential" ;;
        apt:cmake)       echo "cmake" ;;
        apt:ninja)       echo "ninja-build" ;;
        apt:sdl2)        echo "libsdl2-dev" ;;
        apt:boost)       echo "libboost-dev" ;;
        apt:gl)          echo "libgl-dev" ;;
        apt:gles)        echo "libgles-dev" ;;
        apt:pkgconfig)   echo "pkg-config" ;;

        dnf:compiler)    echo "gcc-c++ make" ;;
        dnf:cmake)       echo "cmake" ;;
        dnf:ninja)       echo "ninja-build" ;;
        dnf:sdl2)        echo "SDL2-devel" ;;
        dnf:boost)       echo "boost-devel" ;;
        dnf:gl)          echo "mesa-libGL-devel" ;;
        dnf:gles)        echo "libglvnd-devel" ;;
        dnf:pkgconfig)   echo "pkgconf-pkg-config" ;;

        pacman:compiler) echo "base-devel" ;;
        pacman:cmake)    echo "cmake" ;;
        pacman:ninja)    echo "ninja" ;;
        pacman:sdl2)     echo "sdl2" ;;
        pacman:boost)    echo "boost" ;;
        pacman:gl)       echo "mesa" ;;
        pacman:gles)     echo "mesa" ;;
        pacman:pkgconfig) echo "pkgconf" ;;

        zypper:compiler) echo "gcc-c++ make" ;;
        zypper:cmake)    echo "cmake" ;;
        zypper:ninja)    echo "ninja" ;;
        zypper:sdl2)     echo "libSDL2-devel" ;;
        zypper:boost)    echo "boost-devel" ;;
        zypper:gl)       echo "Mesa-libGL-devel" ;;
        zypper:gles)     echo "Mesa-libGLESv2-devel" ;;
        zypper:pkgconfig) echo "pkg-config" ;;
    esac
}

have_header() {
    # Ask the compiler (or fall back to common include folders) whether a header exists.
    local header="$1"
    if command -v c++ >/dev/null; then
        echo "#include <$header>" | c++ -x c++ -E - >/dev/null 2>&1 && return 0
    fi
    [[ -f "/usr/include/$header" || -f "/usr/local/include/$header" ]]
}

have_sdl2() {
    if command -v pkg-config >/dev/null && pkg-config --exists sdl2; then return 0; fi
    have_header "SDL2/SDL.h"
}

declare -a MISSING=()
check() {
    # $1 = requirement, $2 = description, rest = test command
    local req="$1" desc="$2"; shift 2
    if "$@" >/dev/null 2>&1; then
        echo "[ OK ] $desc"
    else
        echo "[MISS] $desc"
        MISSING+=("$req")
    fi
}

check_all() {
    check compiler  "C++ compiler (c++)"            command -v c++
    check cmake     "CMake"                         command -v cmake
    check ninja     "Ninja"                         command -v ninja
    check pkgconfig "pkg-config"                    command -v pkg-config
    check sdl2      "SDL2 development files"        have_sdl2
    check boost     "Boost headers"                 have_header "boost/version.hpp"
    if [[ $RENDERER == gles ]]; then
        check gles  "OpenGL ES development files"   have_header "GLES2/gl2.h"
    else
        check gl    "OpenGL development files"      have_header "GL/gl.h"
    fi
}
check_all

if [[ ${#MISSING[@]} -gt 0 ]]; then
    echo
    if [[ -z "$PM" ]]; then
        echo "No supported package manager found (apt, dnf, pacman, zypper)."
        echo "Install the missing items above manually, then rerun this script."
        exit 1
    fi

    PACKAGES=()
    for req in "${MISSING[@]}"; do
        # shellcheck disable=SC2207  # package lists are plain words
        PACKAGES+=($(pkg_for "$req"))
    done

    case "$PM" in
        apt)    INSTALL=(apt-get install -y) ;;
        dnf)    INSTALL=(dnf install -y) ;;
        pacman) INSTALL=(pacman -S --needed --noconfirm) ;;
        zypper) INSTALL=(zypper --non-interactive install) ;;
    esac

    echo "Missing packages ($PM): ${PACKAGES[*]}"

    if [[ $NO_INSTALL -eq 1 ]]; then
        echo
        echo "Install them with:"
        echo "  sudo ${INSTALL[*]} ${PACKAGES[*]}"
        echo "(--no-install was given, so nothing was installed.)"
        exit 1
    fi

    SUDO=()
    [[ $EUID -ne 0 ]] && SUDO=(sudo)

    echo "Installing (you may be asked for your password)..."
    [[ $PM == apt ]] && "${SUDO[@]}" apt-get update
    "${SUDO[@]}" "${INSTALL[@]}" "${PACKAGES[@]}"

    # Re-check after installing.
    MISSING=()
    echo
    check_all
    if [[ ${#MISSING[@]} -gt 0 ]]; then
        echo "Some dependencies are still missing: ${MISSING[*]}" >&2
        exit 1
    fi
fi

echo
echo "Compiler: $(c++ --version | head -n1)"
echo "CMake:    $(cmake --version | head -n1)"
echo "Ninja:    $(ninja --version)"


# ------------------------------------------------------------
# Configure
#
# CannonBall's CMakeLists.txt lives in ./cmake and selects a platform
# file with -DTARGET: linux.cmake, or linux-gles.cmake for OpenGL ES.
#
# CMAKE_POLICY_VERSION_MINIMUM is required because CMakeLists.txt
# declares cmake_minimum_required(3.3.2), which CMake 4.x rejects.
# ------------------------------------------------------------

BUILD_DIR="$SCRIPT_DIR/$BUILD_FOLDER"

if [[ $CLEAN -eq 1 && -d "$BUILD_DIR" ]]; then
    echo
    echo "Cleaning build directory:"
    echo "  $BUILD_DIR"
    rm -rf "$BUILD_DIR"
fi
mkdir -p "$BUILD_DIR"

banner "Configuring Linux build"

cmake \
    -S "$SCRIPT_DIR/cmake" \
    -B "$BUILD_DIR" \
    -G Ninja \
    -Wno-dev \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DTARGET="$CMAKE_TARGET"


# ------------------------------------------------------------
# Build
# ------------------------------------------------------------

banner "Building cannonball"

ninja -C "$BUILD_DIR"


# ------------------------------------------------------------
# Runtime files
#
# CMake already copies config.xml and res/ into the build folder.
# Add the ROMs (config.xml expects ./roms/).
# ------------------------------------------------------------

banner "Copying runtime files"

ROM_SRC="$SCRIPT_DIR/roms"
ROM_DST="$BUILD_DIR/roms"
mkdir -p "$ROM_DST"

ROM_COUNT=0
if [[ -d "$ROM_SRC" ]]; then
    while IFS= read -r -d '' rom; do
        cp -f "$rom" "$ROM_DST/"
        ROM_COUNT=$((ROM_COUNT + 1))
    done < <(find "$ROM_SRC" -maxdepth 1 -type f ! -name roms.txt -print0)
fi

if [[ $ROM_COUNT -eq 0 ]]; then
    echo "WARNING: No ROM files were found in $ROM_SRC"
    echo
    echo "The game will not start without the OutRun Revision B ROMs."
    echo "Place them (see roms/roms.txt) in either:"
    echo "  $ROM_SRC   (then rerun this script)"
    echo "  $ROM_DST"
else
    echo "Copied $ROM_COUNT ROM file(s) to:"
    echo "  $ROM_DST"
fi


# ------------------------------------------------------------
# Final result
# ------------------------------------------------------------

banner "BUILD COMPLETE"

EXE="$BUILD_DIR/cannonball"
if [[ -x "$EXE" ]]; then
    echo "Executable:"
    echo "  $EXE"
    echo
    echo "Run it from the build folder so it finds config.xml, res/ and roms/:"
    echo "  cd \"$BUILD_DIR\" && ./cannonball"
else
    echo "WARNING: Build completed but cannonball was not found at:"
    echo "  $EXE"
fi
echo
echo "Log file:"
echo "  $LOG_FILE"
