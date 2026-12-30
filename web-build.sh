#!/usr/bin/env bash
# ============================================================
# CannonBall - build the web (WebAssembly) version on Linux or macOS
#
# Bash counterpart of web-build.ps1. Builds with Emscripten, which it
# installs (pinned version) into extern/emsdk on first run (about 1 GB).
# The ROMs from roms/ are embedded in cannonball.data, so they're required.
#
# Output: <build folder>/site/ with index.html (from web/index.html),
# cannonball.js, cannonball.wasm and cannonball.data. Serve that folder from a
# web server (opening index.html from disk doesn't work), e.g. to test:
#   python3 -m http.server 8000 --directory build/web/site
#
# Anyone who can open the page can download cannonball.data, which contains
# the ROMs: keep it on your own network.
#
# Usage:
#   ./web-build.sh [options]
#
#   --build-type TYPE    Release (default), Debug, RelWithDebInfo, MinSizeRel
#   --build-folder DIR   Build folder (default: build/web)
#   --clean              Delete the build folder first
#   --deploy USER@HOST   Copy the site to a web server over SSH
#   --deploy-path DIR    Folder on the server (default: /var/www/html/cannonball)
#   -h, --help           Show this help
#
# Needs: git, python3, cmake, ninja, curl, tar with xz.
# ============================================================
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/tools/buildlib.sh"

EMSDK_VERSION="6.0.13"      # Keep in step with web-build.ps1
EMSDK_REPO="https://github.com/emscripten-core/emsdk.git"

BUILD_TYPE=Release
BUILD_FOLDER=build/web
CLEAN=0
DEPLOY=""
DEPLOY_PATH=/var/www/html/cannonball

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-type)   BUILD_TYPE="${2:?}"; shift ;;
        --build-folder) BUILD_FOLDER="${2:?}"; shift ;;
        --clean)        CLEAN=1 ;;
        --deploy)       DEPLOY="${2:?}"; shift ;;
        --deploy-path)  DEPLOY_PATH="${2:?}"; shift ;;
        -h|--help)      sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; exit 0 ;;
        *)              die "Unknown option: $1 (see --help)" ;;
    esac
    shift
done

section "CannonBall - web build (Emscripten / WebAssembly)"
need_tools git python3 cmake ninja curl tar xz

section "Emscripten $EMSDK_VERSION"
EMSDK_DIR="$EXTERN_DIR/emsdk"
mkdir -p "$EXTERN_DIR"
if [[ -f "$EMSDK_DIR/.cannonball-version" && "$(tr -d '\r\n ' < "$EMSDK_DIR/.cannonball-version")" == "$EMSDK_VERSION" ]]; then
    echo "Already installed in $EMSDK_DIR"
else
    [[ -f "$EMSDK_DIR/emsdk.py" ]] || git clone --quiet "$EMSDK_REPO" "$EMSDK_DIR"
    git -C "$EMSDK_DIR" fetch --quiet --tags
    git -C "$EMSDK_DIR" checkout --quiet "$EMSDK_VERSION"
    echo "Installing Emscripten $EMSDK_VERSION (first time only; about 1 GB)..."
    python3 "$EMSDK_DIR/emsdk.py" install  "$EMSDK_VERSION"
    python3 "$EMSDK_DIR/emsdk.py" activate "$EMSDK_VERSION"
    echo "$EMSDK_VERSION" > "$EMSDK_DIR/.cannonball-version"
fi
# shellcheck disable=SC1091
EMSDK_QUIET=1 source "$EMSDK_DIR/emsdk_env.sh" >/dev/null
command -v emcmake >/dev/null 2>&1 || die "emcmake not found. Delete $EMSDK_DIR and run again."

get_boost

[[ "$BUILD_FOLDER" == /* ]] || BUILD_FOLDER="$REPO_DIR/$BUILD_FOLDER"
[[ $CLEAN == 1 ]] && { echo "Cleaning $BUILD_FOLDER"; rm -rf "$BUILD_FOLDER"; }
mkdir -p "$BUILD_FOLDER"

# ROMs: packed into cannonball.data at link time.
shopt -s nullglob
roms=()
for f in "$REPO_DIR"/roms/*; do [[ -f "$f" && "$(basename "$f")" != roms.txt ]] && roms+=("$f"); done
[[ ${#roms[@]} -gt 0 ]] || die "No ROMs in roms/. The web version embeds them: add the OutRun Revision B ROMs (see roms/roms.txt) and run again."
rm -rf "$BUILD_FOLDER/roms" && mkdir -p "$BUILD_FOLDER/roms"
cp -f "${roms[@]}" "$BUILD_FOLDER/roms/"
echo "Embedding ${#roms[@]} ROM file(s)"

section "Configuring"
emcmake cmake -S "$REPO_DIR/cmake" -B "$BUILD_FOLDER" -G Ninja -Wno-dev \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DTARGET=emscripten.cmake \
    -DCANNONBALL_BOOST_DIR="$BOOST_DIR"

section "Building (the first build also downloads and builds SDL2 for the web)"
# Build the SDL2 port on its own first, so parallel compile jobs don't all fetch it at once.
embuilder build sdl2
rm -f "$BUILD_FOLDER/cannonball.js"     # ROMs are only read at link time: always relink
ninja -C "$BUILD_FOLDER"

SITE="$BUILD_FOLDER/site"
rm -rf "$SITE" && mkdir -p "$SITE"
cp -f "$REPO_DIR/web/index.html" "$SITE/"
for f in cannonball.js cannonball.wasm cannonball.data; do
    [[ -f "$BUILD_FOLDER/$f" ]] || die "Build finished but $BUILD_FOLDER/$f was not found."
    cp -f "$BUILD_FOLDER/$f" "$SITE/"
done

section "BUILD COMPLETE"
ls -l "$SITE"
echo
echo "Web site folder: $SITE"
echo "To test locally:  python3 -m http.server 8000 --directory \"$SITE\"   then open http://localhost:8000/"

if [[ -n "$DEPLOY" ]]; then
    section "Deploying to $DEPLOY:$DEPLOY_PATH"
    # Straight in if the folder is writable (sudo install -d -o <user> -g <user> <path>, once),
    # otherwise via the home folder and sudo.
    if ssh "$DEPLOY" "test -d '$DEPLOY_PATH' && test -w '$DEPLOY_PATH'"; then
        scp -q "$SITE"/* "$DEPLOY:$DEPLOY_PATH/"
        ssh "$DEPLOY" "chmod 644 '$DEPLOY_PATH'/*"
    else
        ssh "$DEPLOY" "rm -rf ~/cannonball-web-upload && mkdir -p ~/cannonball-web-upload"
        scp -q "$SITE"/* "$DEPLOY:cannonball-web-upload/"
        ssh -t "$DEPLOY" "sudo mkdir -p '$DEPLOY_PATH' && sudo cp ~/cannonball-web-upload/* '$DEPLOY_PATH/' && sudo chmod 755 '$DEPLOY_PATH' && sudo chmod 644 '$DEPLOY_PATH'/* && rm -rf ~/cannonball-web-upload"
    fi
    echo "Deployed: http://${DEPLOY##*@}/$(basename "$DEPLOY_PATH")/"
fi
