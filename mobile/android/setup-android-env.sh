#!/usr/bin/env bash
# ============================================================
# CannonBall Android build (mobile/android) - Linux / macOS
#
# Bash counterpart of Setup-AndroidEnv.ps1. Builds the debug APK with the
# Gradle wrapper; no Android Studio project import is needed.
#
#   1. Finds a JDK (JAVA_HOME, Android Studio's bundled JBR, or java on
#      PATH) and checks its version.
#   2. Finds the Android SDK and sets ANDROID_HOME.
#   3. Reads the project: Gradle wrapper version, Android Gradle Plugin
#      (AGP) version, and from app/build.gradle the compileSdk, ndkVersion,
#      CMake version (and buildToolsVersion if pinned). Those decide which
#      SDK packages are required, so the check always matches the project.
#   4. Fetches the native dependencies into <repo>/extern if missing
#      (pinned, SHA-256 verified): the SDL2 source release and the Boost
#      headers. Same layout as Setup-AndroidEnv.ps1 / zig-setup.ps1.
#   5. Uses sdkmanager --list_installed to confirm the SDK packages.
#   6. If everything is met: sets ANDROID_NDK_HOME, runs gradlew --stop,
#      then gradlew :app:assembleDebug --refresh-dependencies.
#
# If anything is missing the script stops before building and says how to
# fix it. Exit code: 0 = all checks passed (and the build succeeded).
# Works with the bash 3.2 that ships with macOS.
#
# Usage:
#   mobile/android/setup-android-env.sh [options]
#
#   --project-dir DIR         Android project folder (default: this script's folder)
#   --app-build-file FILE     App build file, relative to the project (default: app/build.gradle)
#   --studio-path DIR         Android Studio install folder (to find its JDK)
#   --sdk-path DIR            Android SDK folder
#   --min-java N              Minimum Java version (default: 17)
#   --default-build-tools V   Build-tools to require when not pinned (default: 36.0.0)
#   --extra-package PKG       Additional SDK package to require (repeatable)
#   --expected-agp V          Required AGP version prefix (default: 9.0)
#   --expected-gradle V       Required Gradle wrapper version (default: 9.1.0)
#   --install-missing         Install missing SDK packages with sdkmanager
#   --no-build                Only set up and check; don't run Gradle
#   --no-refresh              Leave out --refresh-dependencies (faster once cached)
#   --no-fetch                Don't download missing dependencies; fail instead
#   --persist                 Save JAVA_HOME and ANDROID_HOME to ~/.profile
#   --apk-name NAME           Name of the APK written to mobile/android/build/ (default:
#                             cannonball.apkName in gradle.properties, i.e. Cannonball)
#   -h, --help                Show this help
#
# Example:
#   mobile/android/setup-android-env.sh --no-refresh --install-missing
# ============================================================

set -uo pipefail

# Native dependencies (pinned; keep in step with Setup-AndroidEnv.ps1).
SDL2_VERSION="2.32.10"
SDL2_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-$SDL2_VERSION.zip"
SDL2_SHA256="12b2dc2eb8f2836100a7916b5d394a0c82f1f7e32693f95f98305403af242f08"
BOOST_VERSION="1.88.0"
BOOST_URL="https://github.com/boostorg/boost/releases/download/boost-$BOOST_VERSION/boost-$BOOST_VERSION-b2-nodocs.tar.xz"
BOOST_SHA256="ad9ce2c91bc0977a7adc92d51558f3b9c53596bb88246a280175ebb475da1762"

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_BUILD_FILE="app/build.gradle"
STUDIO_PATH=""
SDK_PATH=""
MIN_JAVA=17
DEFAULT_BUILD_TOOLS="36.0.0"
EXTRA_PACKAGES=()
EXPECTED_AGP="9.0"
EXPECTED_GRADLE="9.1.0"
INSTALL_MISSING=0
NO_BUILD=0
NO_REFRESH=0
NO_FETCH=0
PERSIST=0
APK_NAME=""

usage() {
    sed -n '3,/^# =\{20,\}$/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --project-dir)          PROJECT_DIR="${2:?}"; shift ;;
        --app-build-file)       APP_BUILD_FILE="${2:?}"; shift ;;
        --studio-path)          STUDIO_PATH="${2:?}"; shift ;;
        --sdk-path)             SDK_PATH="${2:?}"; shift ;;
        --min-java)             MIN_JAVA="${2:?}"; shift ;;
        --default-build-tools)  DEFAULT_BUILD_TOOLS="${2:?}"; shift ;;
        --extra-package)        EXTRA_PACKAGES+=("${2:?}"); shift ;;
        --expected-agp)         EXPECTED_AGP="${2:?}"; shift ;;
        --expected-gradle)      EXPECTED_GRADLE="${2:?}"; shift ;;
        --install-missing)      INSTALL_MISSING=1 ;;
        --no-build)             NO_BUILD=1 ;;
        --no-refresh)           NO_REFRESH=1 ;;
        --no-fetch)             NO_FETCH=1 ;;
        --persist)              PERSIST=1 ;;
        --apk-name)             APK_NAME="${2:?}"; shift ;;
        -h|--help)              usage; exit 0 ;;
        *) echo "Unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done

PROJECT_DIR="${PROJECT_DIR%/}"

FAILED=0
REQUIRED=()
MISSING=()
NDK_VERSION=""

if [[ -t 1 ]]; then
    C_OK=$'\033[32m'; C_WARN=$'\033[33m'; C_FAIL=$'\033[31m'; C_STEP=$'\033[36m'; C_OFF=$'\033[0m'
else
    C_OK=""; C_WARN=""; C_FAIL=""; C_STEP=""; C_OFF=""
fi
pass()    { echo "${C_OK}[ OK ]${C_OFF} $*"; }
caution() { echo "${C_WARN}[WARN]${C_OFF} $*"; }
fail()    { echo "${C_FAIL}[FAIL]${C_OFF} $*"; FAILED=1; }
step()    { echo; echo "${C_STEP}== $*${C_OFF}"; }
add_required() {
    local p
    for p in ${REQUIRED[@]+"${REQUIRED[@]}"}; do [[ "$p" == "$1" ]] && return; done
    REQUIRED+=("$1")
}

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) IS_WINDOWS=1 ;;   # Git Bash on Windows
    *)                    IS_WINDOWS=0 ;;
esac

# Paths handed to Java tools (Gradle, sdkmanager) must be native paths under Git Bash.
native_path() {
    if [[ $IS_WINDOWS -eq 1 ]] && command -v cygpath >/dev/null; then cygpath -w "$1"; else echo "$1"; fi
}

# find_value FILE REGEX GROUP: first non-comment line of FILE matching the bash (ERE) REGEX.
# Sets FV_VALUE to capture group GROUP and FV_LINE to the line number; returns 1 if none.
# Pure bash, so it behaves the same with GNU and BSD (macOS) tools.
CR=$'\r'
find_value() {
    local file="$1" re="$2" group="$3" n=0 line
    FV_VALUE=""; FV_LINE=""
    while IFS= read -r line || [[ -n "$line" ]]; do
        n=$((n + 1))
        line="${line%"$CR"}"
        [[ "$line" =~ ^[[:space:]]*(//|#) ]] && continue
        if [[ "$line" =~ $re ]]; then
            FV_VALUE="${BASH_REMATCH[$group]}"
            FV_LINE=$n
            return 0
        fi
    done < "$file"
    return 1
}

Q="['\"]"          # Either quote character
NQ="[^'\"]"        # Anything but a quote


# ------------------------------------------------------------------ 1. JAVA_HOME
# java_version HOME: prints "<version> <major>", or nothing.
java_version() {
    local home="$1" v="" major=0
    if [[ -f "$home/release" ]]; then
        v="$(sed -n 's/^JAVA_VERSION="*\([^"]*\)"*.*/\1/p' "$home/release" | head -n1)"
    fi
    if [[ -z "$v" ]]; then
        local java="$home/bin/java"
        [[ -x "$java" ]] || java="$home/bin/java.exe"
        [[ -x "$java" ]] && v="$("$java" -version 2>&1 | sed -n 's/.*version "\([^"]*\)".*/\1/p' | head -n1)"
    fi
    [[ -z "$v" ]] && return 1
    if [[ "$v" =~ ^1\.([0-9]+) ]]; then major="${BASH_REMATCH[1]}"
    elif [[ "$v" =~ ^([0-9]+) ]];  then major="${BASH_REMATCH[1]}"
    fi
    echo "$v $major"
}

find_studio_jdk() {
    local candidates=() d c jdk
    [[ -n "$STUDIO_PATH" ]] && candidates+=("$STUDIO_PATH")
    candidates+=(
        "/opt/android-studio"
        "/usr/local/android-studio"
        "$HOME/android-studio"
        "/snap/android-studio/current"
        "/Applications/Android Studio.app/Contents"
        "$HOME/Applications/Android Studio.app/Contents"
    )
    # JetBrains Toolbox installs
    for d in "$HOME"/.local/share/JetBrains/Toolbox/apps/[Aa]ndroid* \
             "$HOME/Library/Application Support/JetBrains/Toolbox/apps/"[Aa]ndroid*; do
        [[ -d "$d" ]] && candidates+=("$d")
    done
    if [[ $IS_WINDOWS -eq 1 ]]; then
        candidates+=("/c/Program Files/Android/Android Studio")
        [[ -n "${LOCALAPPDATA:-}" ]] && candidates+=("$(cygpath -u "$LOCALAPPDATA")/Programs/Android Studio")
    fi

    for c in "${candidates[@]}"; do
        # jbr/Contents/Home on macOS; older Studio versions used "jre"
        for jdk in "$c/jbr" "$c/jbr/Contents/Home" "$c/jre"; do
            if [[ -x "$jdk/bin/java" || -x "$jdk/bin/java.exe" ]]; then
                echo "$c|$jdk"
                return 0
            fi
        done
    done
    return 1
}

step "JDK (JAVA_HOME)"
JDK=""
if [[ -n "${JAVA_HOME:-}" ]]; then
    jhome="$JAVA_HOME"
    [[ $IS_WINDOWS -eq 1 ]] && jhome="$(cygpath -u "$jhome")"
    if info="$(java_version "$jhome")" && [[ "${info#* }" -ge $MIN_JAVA ]]; then
        JDK="$jhome"
        pass "Using existing JAVA_HOME"
    fi
fi
if [[ -z "$JDK" ]]; then
    if found="$(find_studio_jdk)"; then
        pass "Android Studio: ${found%%|*}"
        JDK="${found#*|}"
    elif command -v java >/dev/null; then
        # java on PATH: derive its home, resolving symlinks such as /usr/bin/java.
        java_bin="$(command -v java)"
        java_bin="$(readlink -f "$java_bin" 2>/dev/null || echo "$java_bin")"
        JDK="$(cd "$(dirname "$java_bin")/.." && pwd)"
        pass "Using java on PATH: $JDK"
    fi
fi

if [[ -z "$JDK" ]]; then
    fail "No JDK found. Install Android Studio or JDK $MIN_JAVA+, or re-run with --studio-path DIR (or set JAVA_HOME)."
else
    export JAVA_HOME
    JAVA_HOME="$(native_path "$JDK")"
    export PATH="$JDK/bin:$PATH"
    pass "JAVA_HOME = $JAVA_HOME"
    if info="$(java_version "$JDK")"; then
        jv="${info% *}"; jmajor="${info#* }"
        if [[ $jmajor -lt $MIN_JAVA ]]; then
            fail "Java $jv is older than the required $MIN_JAVA"
        else
            pass "Java $jv (>= $MIN_JAVA)"
        fi
    else
        fail "Could not determine the Java version in $JDK"
    fi
fi


# ---------------------------------------------------------------- 2. ANDROID_HOME
step "Android SDK (ANDROID_HOME)"
SDK=""
sdk_candidates=("$SDK_PATH" "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}" "$HOME/Android/Sdk" "$HOME/Library/Android/sdk")
[[ $IS_WINDOWS -eq 1 && -n "${LOCALAPPDATA:-}" ]] && sdk_candidates+=("$LOCALAPPDATA/Android/Sdk")
for c in "${sdk_candidates[@]}"; do
    [[ -n "$c" ]] || continue
    [[ $IS_WINDOWS -eq 1 ]] && c="$(cygpath -u "$c")"
    if [[ -d "$c/platforms" ]]; then SDK="${c%/}"; break; fi
done

if [[ -z "$SDK" ]]; then
    fail "No Android SDK found (looked for a 'platforms' folder). Re-run with --sdk-path DIR."
else
    export ANDROID_HOME
    ANDROID_HOME="$(native_path "$SDK")"
    pass "ANDROID_HOME = $ANDROID_HOME"
    if [[ -n "${ANDROID_SDK_ROOT:-}" ]]; then
        root="$ANDROID_SDK_ROOT"
        [[ $IS_WINDOWS -eq 1 ]] && root="$(cygpath -u "$root")"
        [[ "${root%/}" != "$SDK" ]] &&
            caution "ANDROID_SDK_ROOT ($ANDROID_SDK_ROOT) differs from ANDROID_HOME; run: unset ANDROID_SDK_ROOT"
    fi
fi


# ------------------------------------------------- 3. Project: wrapper, AGP, app build file
step "Project: Gradle wrapper, AGP and $APP_BUILD_FILE"
if [[ ! -f "$PROJECT_DIR/gradlew" ]]; then
    fail "gradlew not found in $PROJECT_DIR. Pass --project-dir."
else
    pass "Project: $PROJECT_DIR"

    # Gradle wrapper version
    props="$PROJECT_DIR/gradle/wrapper/gradle-wrapper.properties"
    if [[ -f "$props" ]] && find_value "$props" 'gradle-([0-9.]+(-[A-Za-z0-9.]+)?)-(bin|all)\.zip' 1; then
        if [[ "$FV_VALUE" == "$EXPECTED_GRADLE" ]]; then
            pass "Gradle wrapper $FV_VALUE"
        else
            fail "Gradle wrapper is $FV_VALUE, expected $EXPECTED_GRADLE (edit distributionUrl in $props)"
        fi
    else
        fail "Could not read the Gradle version from $props"
    fi

    # AGP: plugins block (Groovy or Kotlin DSL), buildscript classpath, or version catalog.
    # Each entry is "group|regex".
    agp="" agp_file="" agp_line=""
    agp_patterns=(
        "2|com\\.android\\.(application|library)${Q}\\)?[[:space:]]+version[[:space:]]+${Q}(${NQ}+)${Q}"
        "1|com\\.android\\.tools\\.build:gradle:([A-Za-z0-9.-]+)"
        "1|^[[:space:]]*agp[[:space:]]*=[[:space:]]*${Q}(${NQ}+)${Q}"
    )
    for rel in build.gradle build.gradle.kts settings.gradle settings.gradle.kts gradle/libs.versions.toml; do
        f="$PROJECT_DIR/$rel"
        [[ -f "$f" ]] || continue
        for p in "${agp_patterns[@]}"; do
            if find_value "$f" "${p#*|}" "${p%%|*}"; then
                agp="$FV_VALUE"; agp_line="$FV_LINE"; agp_file="$f"
                break 2
            fi
        done
    done
    if [[ -z "$agp" ]]; then
        caution "Could not find an AGP version in build.gradle, settings.gradle or libs.versions.toml (it may be set elsewhere)"
    elif [[ "$agp" == "$EXPECTED_AGP" || "$agp" == "$EXPECTED_AGP".* || "$agp" == "$EXPECTED_AGP"-* ]]; then
        pass "Android Gradle Plugin $agp  ($agp_file:$agp_line)"
    else
        fail "Android Gradle Plugin is $agp, expected $EXPECTED_AGP.x. Edit $agp_file line $agp_line."
    fi

    # App module: the SDK, NDK, CMake (and build-tools) versions the build will ask for
    app_file="$PROJECT_DIR/$APP_BUILD_FILE"
    [[ ! -f "$app_file" && -f "$app_file.kts" ]] && app_file="$app_file.kts"
    if [[ ! -f "$app_file" ]]; then
        fail "App build file not found: $app_file"
    else
        leaf="$(basename "$app_file")"
        echo "Reading required versions from $app_file"

        if find_value "$app_file" '^[[:space:]]*compileSdk(Version)?[[:space:]]*=?[[:space:]]*([0-9]+(\.[0-9]+)?)([^0-9.]|$)' 2 ||
           find_value "$app_file" 'release\(([0-9]+(\.[0-9]+)?)' 1; then
            pass "compileSdk $FV_VALUE  ($leaf:$FV_LINE)"
            add_required "platforms;android-$FV_VALUE"
            add_required "sources;android-$FV_VALUE"
        else
            caution "compileSdk not found in $leaf; platform and sources packages not checked"
        fi

        if find_value "$app_file" "^[[:space:]]*buildToolsVersion[[:space:]]*=?[[:space:]]*${Q}(${NQ}+)${Q}" 1; then
            pass "buildToolsVersion $FV_VALUE  ($leaf:$FV_LINE)"
            add_required "build-tools;$FV_VALUE"
        else
            caution "buildToolsVersion is not pinned in $leaf; AGP picks its default, so requiring build-tools $DEFAULT_BUILD_TOOLS (--default-build-tools to change)"
            add_required "build-tools;$DEFAULT_BUILD_TOOLS"
        fi

        if find_value "$app_file" "^[[:space:]]*ndkVersion[[:space:]]*=?[[:space:]]*${Q}(${NQ}+)${Q}" 1; then
            NDK_VERSION="$FV_VALUE"
            pass "ndkVersion $NDK_VERSION  ($leaf:$FV_LINE)"
            add_required "ndk;$NDK_VERSION"
        else
            caution "ndkVersion not found in $leaf; NDK not checked and ANDROID_NDK_HOME will not be set"
        fi

        if find_value "$app_file" "^[[:space:]]*version[[:space:]]*=?[[:space:]]*${Q}([0-9.]+)\\+?${Q}" 1; then
            pass "CMake $FV_VALUE  ($leaf:$FV_LINE)"
            add_required "cmake;$FV_VALUE"
        else
            caution "CMake version is not pinned in $leaf; CMake not checked"
        fi
    fi
fi


# ---------------------------------------------- 4. Native dependencies (extern)
sha256_of() {
    if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1
    else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# install_pinned NAME VERSION URL SHA256 DESTINATION EXTRACT_FUNCTION
# Downloads URL (verified against SHA256) into extern/_downloads, runs
# EXTRACT_FUNCTION ARCHIVE STAGING (which prints the extracted root folder) and moves the
# result to DESTINATION. A .cannonball-version marker (same as the PowerShell scripts)
# skips the work next time.
install_pinned() {
    local name="$1" version="$2" url="$3" sha="$4" dest="$5" extract="$6"
    local marker="$dest/.cannonball-version"

    if [[ -f "$marker" && "$(tr -d '[:space:]' < "$marker")" == "$version" ]]; then
        pass "$name $version  ($dest)"
        return
    fi
    if [[ $NO_FETCH -eq 1 ]]; then
        fail "$name $version is not in $dest (re-run without --no-fetch to download it)"
        return
    fi

    local downloads="$EXTERN_DIR/_downloads"
    mkdir -p "$downloads"
    local archive
    archive="$downloads/$(basename "$url")"

    if [[ ! -f "$archive" || "$(sha256_of "$archive")" != "$sha" ]]; then
        echo "Downloading $url"
        if ! curl -fL --retry 3 -o "$archive" "$url"; then
            rm -f "$archive"
            fail "Could not download $name from $url"
            return
        fi
        local hash
        hash="$(sha256_of "$archive")"
        if [[ "$hash" != "$sha" ]]; then
            rm -f "$archive"
            fail "$name download failed SHA-256 verification (expected $sha, got $hash)"
            return
        fi
    fi

    local staging="$EXTERN_DIR/_staging_$name"
    rm -rf "$staging"
    mkdir -p "$staging"

    echo "Extracting $name..."
    local root
    if ! root="$("$extract" "$archive" "$staging")" || [[ ! -d "$root" ]]; then
        fail "Could not extract $name (expected folder: ${root:-?})"
        rm -rf "$staging"
        return
    fi
    rm -rf "$dest"
    mv "$root" "$dest"
    echo "$version" > "$marker"
    rm -rf "$staging"
    pass "$name $version installed  ($dest)"
}

# shellcheck disable=SC2329  # called indirectly by install_pinned
extract_sdl2() {
    unzip -q "$1" -d "$2" >&2 || return 1
    echo "$2/SDL2-$SDL2_VERSION"
}

# shellcheck disable=SC2329  # called indirectly by install_pinned
extract_boost() {
    # Header-only use, so only the boost/ folder is extracted.
    tar -xJf "$1" -C "$2" "boost-$BOOST_VERSION/boost" >&2 || return 1
    echo "$2/boost-$BOOST_VERSION"
}

step "Native dependencies (extern)"
REPO_ROOT="$(cd "$PROJECT_DIR/../.." 2>/dev/null && pwd)"
EXTERN_DIR="$REPO_ROOT/extern"
if [[ ! -f "$REPO_ROOT/cmake/CMakeLists.txt" ]]; then
    fail "CannonBall repository not found at $REPO_ROOT (expected cmake/CMakeLists.txt)"
else
    tools_ok=1
    for tool in curl unzip tar; do
        command -v "$tool" >/dev/null || { fail "'$tool' is required to fetch dependencies"; tools_ok=0; }
    done
    if ! command -v sha256sum >/dev/null && ! command -v shasum >/dev/null; then
        fail "'sha256sum' or 'shasum' is required to verify downloads"; tools_ok=0
    fi

    if [[ $tools_ok -eq 1 ]]; then
        mkdir -p "$EXTERN_DIR"
        # SDL2 source: built by CMake as libSDL2.so, and provides SDLActivity (Java).
        install_pinned SDL2-src "$SDL2_VERSION" "$SDL2_URL" "$SDL2_SHA256" "$EXTERN_DIR/SDL2-src" extract_sdl2
        install_pinned Boost "$BOOST_VERSION" "$BOOST_URL" "$BOOST_SHA256" "$EXTERN_DIR/boost" extract_boost
    fi

    # ROMs found in <repo>/roms are bundled into the APK by app/build.gradle.
    rom_count="$(find "$REPO_ROOT/roms" -maxdepth 1 -type f ! -name roms.txt 2>/dev/null | wc -l | tr -d ' ')"
    if [[ "$rom_count" -gt 0 ]]; then
        pass "$rom_count ROM file(s) in $REPO_ROOT/roms will be bundled into the APK (keep it private)"
    else
        caution "No ROMs in $REPO_ROOT/roms; the APK will not include any (copy them to the device instead)"
    fi
fi


# --------------------------------------------------------------- 5. SDK packages
SDKMANAGER=""
INSTALLED=""        # Lines of "package|version" from sdkmanager

list_installed() {
    INSTALLED=""
    echo "Running sdkmanager --list_installed (can take a few seconds)..."
    local line re='^[[:space:]]*([A-Za-z][A-Za-z0-9;._-]*)[[:space:]]*\|[[:space:]]*([^|]*[^|[:space:]])[[:space:]]*\|'
    while IFS= read -r line; do
        line="${line%"$CR"}"
        if [[ "$line" =~ $re && "${BASH_REMATCH[1]}" != "Path" ]]; then
            INSTALLED="$INSTALLED${BASH_REMATCH[1]}|${BASH_REMATCH[2]}"$'\n'
        fi
    done < <("$SDKMANAGER" --list_installed 2>/dev/null)
}

installed_version() {
    local line
    while IFS= read -r line; do
        [[ "${line%%|*}" == "$1" ]] && { echo "${line#*|}"; return 0; }
    done <<< "$INSTALLED"
    return 1
}

check_packages() {
    MISSING=()
    local pkg ver
    for pkg in "$@"; do
        if ver="$(installed_version "$pkg")"; then
            pass "$pkg (version $ver)"
        elif [[ -z "$INSTALLED" && -d "$SDK/${pkg//;//}" ]]; then
            # sdkmanager unavailable: the package id maps to a folder, e.g. cmake;3.31.6 -> <sdk>/cmake/3.31.6
            pass "$pkg (folder present)"
        else
            echo "${C_FAIL}[MISS]${C_OFF} $pkg"
            MISSING+=("$pkg")
        fi
    done
}

step "SDK packages"
PACKAGES=(${REQUIRED[@]+"${REQUIRED[@]}"} ${EXTRA_PACKAGES[@]+"${EXTRA_PACKAGES[@]}"})
if [[ -z "$SDK" ]]; then
    fail "Skipped: no SDK"
elif [[ ${#PACKAGES[@]} -eq 0 ]]; then
    caution "No packages to check (no versions found in the build file)"
else
    for c in "$SDK/cmdline-tools/latest/bin" "$SDK"/cmdline-tools/*/bin "$SDK/tools/bin"; do
        for exe in sdkmanager sdkmanager.bat; do
            if [[ -f "$c/$exe" ]]; then SDKMANAGER="$c/$exe"; break 2; fi
        done
    done

    if [[ -z "$SDKMANAGER" ]]; then
        caution "sdkmanager not found (install 'Android SDK Command-line Tools'); checking folders instead"
    elif [[ -z "${JAVA_HOME:-}" ]]; then
        caution "JAVA_HOME is not set, so sdkmanager cannot run; checking folders instead"
    else
        list_installed
        [[ -z "$INSTALLED" ]] && caution "sdkmanager returned no package list; checking folders instead"
    fi

    check_packages "${PACKAGES[@]}"

    if [[ ${#MISSING[@]} -gt 0 && $INSTALL_MISSING -eq 1 ]]; then
        if [[ -n "$SDKMANAGER" && -n "${JAVA_HOME:-}" ]]; then
            echo "Installing with sdkmanager (accept the licences when asked): ${MISSING[*]}"
            "$SDKMANAGER" "${MISSING[@]}"
            list_installed
            check_packages "${PACKAGES[@]}"
        else
            caution "--install-missing needs sdkmanager and a working JAVA_HOME"
        fi
    fi

    if [[ ${#MISSING[@]} -gt 0 ]]; then
        fail "Missing SDK packages: ${MISSING[*]}"
        echo
        echo "${C_WARN}  Install them from Android Studio: Tools > SDK Manager.${C_OFF}"
        echo "${C_WARN}    - 'SDK Platforms' tab: tick 'Show Package Details', then the API platform and 'Sources for Android ...'${C_OFF}"
        echo "${C_WARN}    - 'SDK Tools' tab: tick 'Show Package Details', then Build-Tools, CMake and NDK (Side by side) at the versions listed above${C_OFF}"
        if [[ -n "$SDKMANAGER" ]]; then
            cmdline="'$SDKMANAGER'"
            for pkg in "${MISSING[@]}"; do cmdline="$cmdline '$pkg'"; done
            echo "${C_WARN}  The command-line equivalent works without opening Studio:${C_OFF}"
            echo "${C_WARN}    $cmdline${C_OFF}"
            echo "${C_WARN}  or re-run this script with --install-missing.${C_OFF}"
        fi
    fi
fi


# ----------------------------------------------------------------------- summary
step "Summary"
echo "JAVA_HOME    = ${JAVA_HOME:-}"
echo "ANDROID_HOME = ${ANDROID_HOME:-}"
if [[ $FAILED -ne 0 ]]; then
    echo "${C_FAIL}One or more prerequisites are not met; not building.${C_OFF}"
    exit 1
fi
echo "${C_OK}All prerequisites met.${C_OFF}"

if [[ $PERSIST -eq 1 ]]; then
    profile="$HOME/.profile"
    begin="# >>> cannonball android env >>>"
    end="# <<< cannonball android env <<<"
    tmp="$(mktemp)"
    # Replace any block written by an earlier run.
    if [[ -f "$profile" ]]; then
        awk -v b="$begin" -v e="$end" '$0 == b { skip = 1 } !skip { print } $0 == e { skip = 0 }' "$profile" > "$tmp"
    fi
    {
        echo "$begin"
        echo "export JAVA_HOME=\"$JDK\""
        echo "export ANDROID_HOME=\"$SDK\""
        echo "$end"
    } >> "$tmp"
    mv "$tmp" "$profile"
    pass "JAVA_HOME and ANDROID_HOME saved to $profile"
fi


# ---------------------------------------------------------------------- 6. build
if [[ -n "$NDK_VERSION" ]]; then
    export ANDROID_NDK_HOME
    ANDROID_NDK_HOME="$(native_path "$SDK/ndk/$NDK_VERSION")"
    pass "ANDROID_NDK_HOME = $ANDROID_NDK_HOME"
fi
[[ $NO_BUILD -eq 1 ]] && exit 0

cd "$PROJECT_DIR" || exit 1

# gradlew is run through sh, so a checkout without the executable bit still works.
step "./gradlew --stop"
sh ./gradlew --stop

gradle_args=(:app:assembleDebug)
[[ $NO_REFRESH -eq 0 ]] && gradle_args+=(--refresh-dependencies)
[[ -n "$APK_NAME" ]] && gradle_args+=("-Pcannonball.apkName=$APK_NAME")
step "./gradlew ${gradle_args[*]}"
sh ./gradlew "${gradle_args[@]}"
code=$?

if [[ $code -eq 0 ]]; then
    # app/build.gradle copies the APK to build/<name>.apk (cannonball.apkName, default Cannonball)
    name="$APK_NAME"
    if [[ -z "$name" ]] && find_value "$PROJECT_DIR/gradle.properties" '^[[:space:]]*cannonball\.apkName[[:space:]]*=[[:space:]]*([^[:space:]]+)' 1; then
        name="$FV_VALUE"
    fi
    apk="$PROJECT_DIR/build/${name:-Cannonball}.apk"
    echo
    echo "${C_OK}Build succeeded.${C_OFF}"
    if [[ -f "$apk" ]]; then
        echo "APK: $apk"
        echo "Install: adb install -r \"$apk\""
    fi
else
    echo "${C_FAIL}Build failed (exit code $code).${C_OFF}"
fi
exit $code
