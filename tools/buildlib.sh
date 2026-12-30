# shellcheck shell=bash
# -----------------------------------------------------------------------------
# Shared helpers for the bash build scripts (zig-windows.sh, zig-linux.sh,
# web-build.sh). Source it; don't run it.
#
# Downloads are pinned and checked against SHA-256 hashes, and go into
# <repo>/extern, the same layout the PowerShell scripts use. Nothing is
# installed system-wide.
# -----------------------------------------------------------------------------

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EXTERN_DIR="$REPO_DIR/extern"
DOWNLOADS_DIR="$EXTERN_DIR/_downloads"

ZIG_VERSION="0.17.0"
ZIG_SHA256_x86_64="1cbe9df9f27e6b78d14ccbca43b6703a404ef79ef1c463de901d7f088d4e2026"
ZIG_SHA256_aarch64="9e8d11661d4ae3bd57702a3832781e23ad151dde5798e16a5ccd503f65234ff8"

BOOST_VERSION="1.88.0"
BOOST_URL="https://github.com/boostorg/boost/releases/download/boost-$BOOST_VERSION/boost-$BOOST_VERSION-b2-nodocs.tar.xz"
BOOST_SHA256="ad9ce2c91bc0977a7adc92d51558f3b9c53596bb88246a280175ebb475da1762"

section() {
    echo
    echo "============================================================"
    echo " $*"
    echo "============================================================"
}
die()  { echo "ERROR: $*" >&2; exit 1; }
warn() { echo "WARNING: $*" >&2; }

need_tools() {
    local missing=() t
    for t in "$@"; do command -v "$t" >/dev/null 2>&1 || missing+=("$t"); done
    if [[ ${#missing[@]} -gt 0 ]]; then
        echo "Missing: ${missing[*]}" >&2
        echo "On Debian / Ubuntu / Raspberry Pi OS:  sudo apt install cmake ninja-build curl xz-utils unzip zstd python3 git" >&2
        exit 1
    fi
}

sha256_of() {
    if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1" | cut -d' ' -f1
    else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# fetch_pinned URL SHA256 -> prints the downloaded file's path
fetch_pinned() {
    local url="$1" sha="$2" file
    mkdir -p "$DOWNLOADS_DIR"
    file="$DOWNLOADS_DIR/$(basename "${url%%\?*}")"
    if [[ -f "$file" && "$(sha256_of "$file")" == "$sha" ]]; then
        echo "$file"; return
    fi
    echo "  Downloading $url" >&2
    curl -fL --retry 3 -o "$file.part" "$url" || die "Download failed: $url"
    local got; got="$(sha256_of "$file.part")"
    if [[ "$got" != "$sha" ]]; then
        rm -f "$file.part"
        die "SHA-256 check failed for $url (expected $sha, got $got)"
    fi
    mv "$file.part" "$file"
    echo "$file"
}

# Boost headers into extern/boost (shared with the other build scripts)
get_boost() {
    BOOST_DIR="$EXTERN_DIR/boost"
    if [[ -f "$BOOST_DIR/.cannonball-version" && "$(tr -d '\r\n ' < "$BOOST_DIR/.cannonball-version")" == "$BOOST_VERSION" ]]; then
        echo "Boost $BOOST_VERSION: already in $BOOST_DIR"; return
    fi
    echo "Boost $BOOST_VERSION:"
    local archive staging
    archive="$(fetch_pinned "$BOOST_URL" "$BOOST_SHA256")"
    staging="$EXTERN_DIR/_staging_Boost"
    rm -rf "$staging" && mkdir -p "$staging"
    tar -xJf "$archive" -C "$staging" "boost-$BOOST_VERSION/boost" || die "Failed to unpack Boost"
    rm -rf "$BOOST_DIR"
    mv "$staging/boost-$BOOST_VERSION" "$BOOST_DIR"
    rm -rf "$staging"
    echo "$BOOST_VERSION" > "$BOOST_DIR/.cannonball-version"
}

# Zig for this (Linux) machine into extern/zig-<arch>-linux-<version>. Sets ZIG_EXE.
get_zig() {
    local host; host="$(uname -m)"
    case "$host" in
        x86_64|amd64)  host=x86_64 ;;
        aarch64|arm64) host=aarch64 ;;
        *) die "No pinned Zig for a $host machine (x86_64 and aarch64 only)." ;;
    esac
    [[ "$(uname -s)" == "Linux" ]] || die "These scripts download Zig for Linux; on Windows use the .ps1 scripts (or build.bat)."
    local name="zig-$host-linux-$ZIG_VERSION"
    ZIG_EXE="$EXTERN_DIR/$name/zig"
    if [[ -x "$ZIG_EXE" ]]; then
        echo "Zig $ZIG_VERSION: already in $EXTERN_DIR/$name"; return
    fi
    echo "Zig $ZIG_VERSION:"
    local sha_var="ZIG_SHA256_$host" archive
    archive="$(fetch_pinned "https://ziglang.org/download/$ZIG_VERSION/$name.tar.xz" "${!sha_var}")"
    tar -xJf "$archive" -C "$EXTERN_DIR" || die "Failed to unpack Zig"
    [[ -x "$ZIG_EXE" ]] || die "Zig not found at $ZIG_EXE after unpacking"
}

# copy_roms DEST [no-roms]: roms.txt always, the ROMs unless "no-roms"
copy_roms() {
    local dest="$1" skip="${2:-}" n=0 f
    mkdir -p "$dest"
    cp -f "$REPO_DIR/roms/roms.txt" "$dest/" 2>/dev/null || true
    if [[ "$skip" == "no-roms" ]]; then
        find "$dest" -maxdepth 1 -type f ! -name roms.txt -delete
        return
    fi
    for f in "$REPO_DIR"/roms/*; do
        [[ -f "$f" && "$(basename "$f")" != "roms.txt" ]] || continue
        cp -f "$f" "$dest/"; n=$((n + 1))
    done
    if [[ $n -gt 0 ]]; then echo "Copied $n ROM file(s) to $dest"
    else warn "No ROMs in roms/; add the OutRun Revision B ROMs (see roms/roms.txt) to play."; fi
}

