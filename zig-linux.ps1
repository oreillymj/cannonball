#Requires -Version 5.1
<#
.SYNOPSIS
    CannonBall - build the Linux version on Windows, cross-compiling with Zig.

.DESCRIPTION
    Builds a Linux "cannonball" executable without Docker, WSL or a Linux machine.
    Uses the same Zig, CMake and Ninja as zig-setup.ps1 (run that once first if
    they aren't installed).

    The Linux SDL2 headers and libraries to link against are taken from Ubuntu
    22.04 packages, downloaded from archive.ubuntu.com / ports.ubuntu.com and
    checked against pinned SHA-256 hashes, then unpacked into
    .\extern\linux-sysroot-<arch>. Nothing is installed on this machine.

    Output (default .\build-linux-<arch>): cannonball, config.xml, res\, roms\
    (with any ROMs from .\roms). Copy the whole folder to the Linux machine.

    The Linux machine needs SDL2 2.0.20 or newer (Debian 12, Ubuntu 22.04,
    Raspberry Pi OS 12 or newer), plus libGLESv2 for the OpenGL ES build:
        sudo apt install libsdl2-2.0-0          (and libgles2 for -Renderer gles)
    then:  chmod +x cannonball && ./cannonball

.PARAMETER Arch
    x86_64 (default; PCs) or arm64 (Raspberry Pi 4/5 and other 64-bit ARM boards).
.PARAMETER Renderer
    auto (default: standard on x86_64, gles on arm64, as linux-setup.sh does),
    standard (SDL renderer) or gles (OpenGL ES 2.0).
.PARAMETER BuildType
    Release (default), Debug, RelWithDebInfo or MinSizeRel.
.PARAMETER BuildFolder
    Build folder (default: build-linux-<arch>).
.PARAMETER Clean
    Delete the build folder first.
.PARAMETER NoRoms
    Leave the ROMs in .\roms out of the output folder and the -Deb package.
.PARAMETER Deb
    Also make a Debian package (cannonball_<version>_<amd64|arm64>.deb in the
    build folder) for Ubuntu, Debian and Raspberry Pi OS. It installs:
      /usr/games/cannonball                      launcher (runs the game from
                                                 ~/.local/share/cannonball)
      /usr/lib/games/cannonball/cannonball       the executable
      /usr/share/games/cannonball/               config.xml (default), res/
      /usr/share/applications/cannonball.desktop menu entry (Games)
      /usr/share/icons/hicolor/256x256/apps/cannonball.png
      /usr/share/games/cannonball/roms/          the ROMs from .\roms, if any
                                                 (leave them out with -NoRoms)
    A user's own ROMs in ~/.local/share/cannonball/roms take priority over the
    packaged ones. Install on the target with:
      sudo apt install ./cannonball_<version>_<arch>.deb
.PARAMETER Maintainer
    Maintainer field of the package, "Name <email>". Default: the name and email
    git puts on your commits.
.PARAMETER NoPause
    Don't wait for ENTER at the end.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch arm64
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File zig-linux.ps1 -Arch arm64 -Deb
#>
param(
    [ValidateSet('x86_64', 'arm64')]
    [string]$Arch = 'x86_64',
    [ValidateSet('auto', 'standard', 'gles')]
    [string]$Renderer = 'auto',
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$BuildType = 'Release',
    [string]$BuildFolder,
    [switch]$Clean,
    [switch]$NoRoms,
    [switch]$Deb,
    [string]$Maintainer,
    [switch]$NoPause
)

$ErrorActionPreference = 'Stop'
$ProgressPreference    = 'SilentlyContinue'   # Invoke-WebRequest is very slow with the progress bar
[Net.ServicePointManager]::SecurityProtocol =
    [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$SCRIPT_DIR = $PSScriptRoot

# ------------------------------------------------------------
# Pinned versions
# ------------------------------------------------------------

$ZIG_VERSION = '0.17.0'

# Oldest glibc the executable runs on (Debian 11 / Ubuntu 20.04 and newer).
$GLIBC_VERSION = '2.31'

$BOOST_VERSION = '1.88.0'
$BOOST_URL     = "https://github.com/boostorg/boost/releases/download/boost-$BOOST_VERSION/boost-$BOOST_VERSION-b2-nodocs.tar.xz"
$BOOST_SHA256  = 'ad9ce2c91bc0977a7adc92d51558f3b9c53596bb88246a280175ebb475da1762'

# Ubuntu 22.04 (jammy) release packages. Their pool files are never removed.
#   Members: what to unpack from each package's data archive.
$UBUNTU_PACKAGES = @{
    'x86_64' = @{
        Triple = 'x86_64-linux-gnu'
        Base   = 'http://archive.ubuntu.com/ubuntu'
        Debs   = @(
            @{ Name = 'libsdl2-dev';   Gles = $false; Path = 'pool/universe/libs/libsdl2/libsdl2-dev_2.0.20+dfsg-2build1_amd64.deb'
               Sha256 = 'aa75047c41e3e53638930dd13d73b4dc2315cdca576b0974a9fb36ff5391fb7d'
               Members = @('./usr/include/SDL2/*', './usr/include/*/SDL2/_real_SDL_config.h') },
            @{ Name = 'libsdl2-2.0-0'; Gles = $false; Path = 'pool/main/libs/libsdl2/libsdl2-2.0-0_2.0.20+dfsg-2build1_amd64.deb'
               Sha256 = '22d82568b5f3d90b45a8dbc24b7638917e0dd2e1674c7cda64910aa0c794a14a'
               Members = @('./usr/lib/*/libSDL2-2.0.so.0.*') },
            @{ Name = 'libgles2';      Gles = $true;  Path = 'pool/main/libg/libglvnd/libgles2_1.4.0-1_amd64.deb'
               Sha256 = 'd69a414b91f420531e813b08a8b48e594312b29a3b666aa584f221ec19b07346'
               Members = @('./usr/lib/*/libGLESv2.so.2.*') }
        )
    }
    'arm64' = @{
        Triple = 'aarch64-linux-gnu'
        Base   = 'http://ports.ubuntu.com/ubuntu-ports'
        Debs   = @(
            @{ Name = 'libsdl2-dev';   Gles = $false; Path = 'pool/universe/libs/libsdl2/libsdl2-dev_2.0.20+dfsg-2build1_arm64.deb'
               Sha256 = 'af3746b4c3a6980916ca9e9ec6c6acbf651783752a371014509c01226c2dada7'
               Members = @('./usr/include/SDL2/*', './usr/include/*/SDL2/_real_SDL_config.h') },
            @{ Name = 'libsdl2-2.0-0'; Gles = $false; Path = 'pool/main/libs/libsdl2/libsdl2-2.0-0_2.0.20+dfsg-2build1_arm64.deb'
               Sha256 = '4af68869b1a1f81ab78c542f8fe1bf43a8239fd2f3082a85ec1cdc2bef7e8122'
               Members = @('./usr/lib/*/libSDL2-2.0.so.0.*') },
            @{ Name = 'libgles2';      Gles = $true;  Path = 'pool/main/libg/libglvnd/libgles2_1.4.0-1_arm64.deb'
               Sha256 = '9bf9ad9dbaa08ffb84bd3af8f128b218590820d939f49bd5ab8de7e242c99677'
               Members = @('./usr/lib/*/libGLESv2.so.2.*') }
        )
    }
}

# ------------------------------------------------------------
# Helpers
# ------------------------------------------------------------

function Finish-Script([int]$Code) {
    if (-not $NoPause) {
        Write-Host
        Read-Host 'Press ENTER to close' | Out-Null
    }
    exit $Code
}

function Write-Section([string]$Text) {
    Write-Host
    Write-Host '============================================================'
    Write-Host " $Text"
    Write-Host '============================================================'
}

function ConvertTo-CMakePath([string]$Path) {
    return ($Path -replace '\\', '/')
}

function Find-Tool([string]$Name, [string[]]$Fallbacks) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd) { return $cmd.Source }
    foreach ($f in $Fallbacks) {
        $hit = Get-ChildItem -Path $f -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

# Download $Url to the downloads folder (reused when the hash still matches) and
# check its SHA-256. Returns the file's path.
function Get-PinnedFile([string]$Url, [string]$Sha256) {
    $downloadDir = Join-Path $externDir '_downloads'
    New-Item -ItemType Directory -Path $downloadDir -Force | Out-Null
    $file = Join-Path $downloadDir ([Uri]::UnescapeDataString([IO.Path]::GetFileName($Url)))

    if ((Test-Path -LiteralPath $file) -and
        ((Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ieq $Sha256)) {
        return $file
    }

    Write-Host "Downloading:"
    Write-Host "  $Url"
    Invoke-WebRequest -Uri $Url -OutFile $file -UseBasicParsing

    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash
    if ($hash -ine $Sha256) {
        Remove-Item -Force -LiteralPath $file
        throw "SHA-256 check failed for $Url`n  expected $Sha256`n  got      $hash"
    }
    return $file
}

# ------------------------------------------------------------
# Tools
# ------------------------------------------------------------

Write-Section 'CannonBall - Linux build (Zig cross-compile)'

$tarExe = Join-Path $env:SystemRoot 'System32\tar.exe'
if (-not (Test-Path $tarExe)) {
    throw "tar.exe was not found at $tarExe (requires Windows 10 1803 or later)."
}

$zigExe = Find-Tool 'zig' @(
    "$env:ProgramFiles\zig-x86_64-windows-$ZIG_VERSION\zig.exe",
    "$env:ProgramFiles\zig*\zig.exe")
$cmakeExe = Find-Tool 'cmake' @("$env:ProgramFiles\CMake\bin\cmake.exe")
$ninjaExe = Find-Tool 'ninja' @(
    "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Ninja-build.Ninja*\ninja.exe",
    "$env:LOCALAPPDATA\Microsoft\WinGet\Links\ninja.exe")

$missing = @()
if (-not $zigExe)   { $missing += 'Zig' }
if (-not $cmakeExe) { $missing += 'CMake' }
if (-not $ninjaExe) { $missing += 'Ninja' }
if ($missing) {
    Write-Host
    Write-Warning "Not found: $($missing -join ', ')"
    Write-Host 'Run zig-setup.ps1 once (the Windows build); it installs them. Then run this again.'
    Finish-Script 1
}

$zigVersion = (& $zigExe version).Trim()
Write-Host "Zig:      $zigVersion  ($zigExe)"
Write-Host "CMake:    $((& $cmakeExe --version | Select-Object -First 1))"
Write-Host "Ninja:    $((& $ninjaExe --version))"
if ($zigVersion -ne $ZIG_VERSION) {
    Write-Warning "Tested with Zig $ZIG_VERSION; continuing with $zigVersion."
}

if ($Renderer -eq 'auto') {
    $Renderer = if ($Arch -eq 'arm64') { 'gles' } else { 'standard' }
}
$gles   = ($Renderer -eq 'gles')
$pkgs   = $UBUNTU_PACKAGES[$Arch]
$triple = $pkgs.Triple
Write-Host "Target:   $triple (glibc $GLIBC_VERSION or newer)"
Write-Host "Renderer: $(if ($gles) { 'OpenGL ES 2.0' } else { 'standard (SDL renderer)' })"

# ------------------------------------------------------------
# Dependencies
# ------------------------------------------------------------

Write-Section 'Checking dependencies'

$externDir = Join-Path $SCRIPT_DIR 'extern'
New-Item -ItemType Directory -Path $externDir -Force | Out-Null

# Boost headers (shared with zig-setup.ps1)
$boostDir    = Join-Path $externDir 'boost'
$boostMarker = Join-Path $boostDir '.cannonball-version'
if ((Test-Path $boostMarker) -and ((Get-Content $boostMarker -Raw).Trim() -eq $BOOST_VERSION)) {
    Write-Host "Boost ${BOOST_VERSION}: already in $boostDir"
}
else {
    Write-Host "Boost ${BOOST_VERSION}:"
    $archive = Get-PinnedFile $BOOST_URL $BOOST_SHA256
    $staging = Join-Path $externDir '_staging_Boost'
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    Write-Host 'Extracting...'
    & $tarExe -xf $archive -C $staging "boost-$BOOST_VERSION/boost"
    if ($LASTEXITCODE -ne 0) { throw "Failed to extract Boost (tar exit code $LASTEXITCODE)." }
    if (Test-Path $boostDir) { Remove-Item -Recurse -Force $boostDir }
    Move-Item -LiteralPath (Join-Path $staging "boost-$BOOST_VERSION") -Destination $boostDir
    Set-Content -Path $boostMarker -Value $BOOST_VERSION -Encoding ASCII
    Remove-Item -Recurse -Force $staging
}

# Linux SDL2 (and GLES) from Ubuntu packages, unpacked into the sysroot folder.
$sysroot = Join-Path $externDir "linux-sysroot-$Arch"
New-Item -ItemType Directory -Path $sysroot -Force | Out-Null

foreach ($pkg in $pkgs.Debs) {
    if ($pkg.Gles -and -not $gles) { continue }

    $pkgFile = [Uri]::UnescapeDataString([IO.Path]::GetFileName($pkg.Path))
    $marker  = Join-Path $sysroot ".$($pkg.Name)"
    if ((Test-Path $marker) -and ((Get-Content $marker -Raw).Trim() -eq $pkgFile)) {
        Write-Host "$($pkg.Name): already unpacked"
        continue
    }

    Write-Host "$($pkg.Name):"
    $file = Get-PinnedFile "$($pkgs.Base)/$($pkg.Path)" $pkg.Sha256

    # A .deb is an ar archive holding data.tar.* (zstd on Ubuntu 22.04); tar.exe
    # reads both. Only regular files are taken: the packages' symlinks aren't needed.
    $staging = Join-Path $externDir "_staging_$($pkg.Name)"
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
    New-Item -ItemType Directory -Path $staging -Force | Out-Null

    & $tarExe -xf $file -C $staging
    if ($LASTEXITCODE -ne 0) { throw "Failed to unpack $pkgFile (tar exit code $LASTEXITCODE)." }
    $data = Get-ChildItem -Path $staging -Filter 'data.tar*' | Select-Object -First 1
    if (-not $data) { throw "$pkgFile contains no data archive." }

    & $tarExe -xf $data.FullName -C $sysroot @($pkg.Members)
    if ($LASTEXITCODE -ne 0) { throw "Failed to unpack $($data.Name) from $pkgFile (tar exit code $LASTEXITCODE)." }

    Remove-Item -Recurse -Force $staging
    Set-Content -Path $marker -Value $pkgFile -Encoding ASCII
    Write-Host '  SHA-256 verified, unpacked.'
}

# ------------------------------------------------------------
# Configure and build
#
# CMAKE_POLICY_VERSION_MINIMUM: CMakeLists.txt declares
# cmake_minimum_required(3.3.2), which CMake 4.x rejects.
# ------------------------------------------------------------

if ([string]::IsNullOrWhiteSpace($BuildFolder)) { $BuildFolder = "build-linux-$Arch" }
$buildDir = Join-Path $SCRIPT_DIR $BuildFolder

if ($Clean -and (Test-Path $buildDir)) {
    Write-Host
    Write-Host "Cleaning $buildDir"
    Remove-Item -Recurse -Force $buildDir
}
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null

Write-Section 'Configuring'

& $cmakeExe `
    -S (Join-Path $SCRIPT_DIR 'cmake') `
    -B $buildDir `
    -G Ninja `
    -Wno-dev `
    "-DCMAKE_MAKE_PROGRAM=$(ConvertTo-CMakePath $ninjaExe)" `
    "-DCMAKE_TOOLCHAIN_FILE=$(ConvertTo-CMakePath (Join-Path $SCRIPT_DIR 'cmake\zig-linux-toolchain.cmake'))" `
    "-DZIG_EXE=$(ConvertTo-CMakePath $zigExe)" `
    "-DZIG_TARGET=$triple.$GLIBC_VERSION" `
    "-DCMAKE_BUILD_TYPE=$BuildType" `
    '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON' `
    '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
    '-DTARGET=linux-zig.cmake' `
    "-DCANNONBALL_LINUX_SYSROOT=$(ConvertTo-CMakePath $sysroot)" `
    "-DCANNONBALL_BOOST_DIR=$(ConvertTo-CMakePath $boostDir)" `
    "-DCANNONBALL_GLES=$(if ($gles) { 'ON' } else { 'OFF' })"

if ($LASTEXITCODE -ne 0) {
    throw 'CMake configuration failed. If you changed Zig, the target or the renderer, rerun with -Clean.'
}

Write-Section 'Building cannonball (Linux)'

& $ninjaExe -C $buildDir
if ($LASTEXITCODE -ne 0) { throw 'Ninja build failed.' }

# ------------------------------------------------------------
# ROMs (CMake already copied config.xml and res\)
# ------------------------------------------------------------

$romDestDir = Join-Path $buildDir 'roms'
New-Item -ItemType Directory -Path $romDestDir -Force | Out-Null
Copy-Item -Force (Join-Path $SCRIPT_DIR 'roms\roms.txt') $romDestDir -ErrorAction SilentlyContinue

if (-not $NoRoms) {
    $romFiles = @(Get-ChildItem -Path (Join-Path $SCRIPT_DIR 'roms') -File -ErrorAction SilentlyContinue |
                  Where-Object { $_.Name -ne 'roms.txt' })
    foreach ($rom in $romFiles) { Copy-Item -Force $rom.FullName $romDestDir }
    if ($romFiles.Count) { Write-Host "Copied $($romFiles.Count) ROM file(s) to $romDestDir" }
    else                 { Write-Warning 'No ROMs in .\roms; add them to roms\ on the Linux machine.' }
}
else {
    # Remove any copied by an earlier build.
    Get-ChildItem -Path $romDestDir -File | Where-Object { $_.Name -ne 'roms.txt' } | Remove-Item -Force
}

# ------------------------------------------------------------
# Debian package (-Deb)
#
# A .deb is an ar archive of three members: debian-binary ("2.0"),
# control.tar.gz (package metadata) and data.tar.gz (the files, with paths
# from /). tar.exe builds the two tars from an mtree file list, which sets
# Linux owners (root) and permissions that NTFS can't hold; the ar wrapper is
# written here. No Linux tools needed.
# ------------------------------------------------------------

# The installed game is read-only, but CannonBall reads config.xml, res/ and
# roms/ from, and saves settings and high scores to, the current folder. So the
# launcher runs it from a per-user folder, set up on first run.
$DEB_LAUNCHER = @'
#!/bin/sh
# CannonBall launcher (installed by the cannonball package).
# The game reads config.xml, res/ and roms/ from the current folder and saves
# its settings and high scores there, so run it from a per-user folder.
LIB=/usr/lib/games/cannonball
SHARE=/usr/share/games/cannonball
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/cannonball"

mkdir -p "$DATA/roms" || exit 1
cd "$DATA" || exit 1
[ -e config.xml ]     || cp "$SHARE/config.xml" config.xml
[ -e res ]            || ln -s "$SHARE/res" res
[ -e roms/roms.txt ]  || cp "$SHARE/roms.txt" roms/roms.txt 2>/dev/null

# Your own ROMs in $DATA/roms, else any that came with the package.
ROMS=roms/
if ! find roms/ -maxdepth 1 -type f ! -name roms.txt | grep -q .; then
    if [ -d "$SHARE/roms" ]; then
        ROMS="$SHARE/roms/"
    else
        msg="CannonBall needs the OutRun Revision B ROMs (listed in roms.txt). Copy them to $DATA/roms"
        echo "$msg" >&2
        zenity --error --title=CannonBall --text="$msg" 2>/dev/null ||
            kdialog --error "$msg" 2>/dev/null ||
            notify-send CannonBall "$msg" 2>/dev/null ||
            xmessage "$msg" 2>/dev/null
        exit 1
    fi
fi

exec "$LIB/cannonball" -r "$ROMS" "$@"
'@

$DEB_DESKTOP = @'
[Desktop Entry]
Type=Application
Name=CannonBall
GenericName=Arcade racing game
Comment=Enhanced OutRun engine
Exec=cannonball
Icon=cannonball
Terminal=false
Categories=Game;ArcadeGame;
Keywords=OutRun;racing;arcade;driving;
'@

function Write-LfFile([string]$Path, [string]$Text) {
    [IO.File]::WriteAllText($Path, ($Text -replace "`r`n", "`n"), (New-Object Text.UTF8Encoding $false))
}

# mtree escapes special characters as \ooo octal.
function ConvertTo-MtreePath([string]$Path) {
    return ($Path -replace '\\', '\134' -replace ' ', '\040' -replace '#', '\043')
}

# $Entries: objects with Path ('./usr/...'), Src (file on this machine), Mode ('0755').
# Parent folders are added automatically.
function New-DebTar([string]$Path, $Entries, [long]$MTime) {
    $dirs = New-Object 'System.Collections.Generic.SortedSet[string]' ([StringComparer]::Ordinal)
    foreach ($e in $Entries) {
        $p = $e.Path
        while (($i = $p.LastIndexOf('/')) -gt 0) { $p = $p.Substring(0, $i); [void]$dirs.Add($p) }
    }
    $common = "uid=0 gid=0 uname=root gname=root time=$MTime.0"
    $lines  = @('#mtree')
    foreach ($d in $dirs)    { $lines += "$(ConvertTo-MtreePath $d) type=dir mode=0755 $common" }
    foreach ($e in $Entries) {
        $lines += "$(ConvertTo-MtreePath $e.Path) type=file mode=$($e.Mode) $common contents=$(ConvertTo-MtreePath (ConvertTo-CMakePath $e.Src))"
    }
    $spec = "$Path.mtree"
    Write-LfFile $spec (($lines -join "`n") + "`n")
    & $tarExe -czf $Path --format=ustar "@$spec"
    if ($LASTEXITCODE -ne 0) { throw "tar failed creating $Path (exit code $LASTEXITCODE)." }
    Remove-Item -Force $spec
}

# ar archive: "!<arch>\n", then per member a 60-byte text header and the data,
# padded to an even length.
function New-ArArchive([string]$Path, [string[]]$Members, [long]$MTime) {
    $ascii = [Text.Encoding]::ASCII
    $out = [IO.File]::Create($Path)
    try {
        $b = $ascii.GetBytes("!<arch>`n"); $out.Write($b, 0, $b.Length)
        foreach ($m in $Members) {
            $data = [IO.File]::ReadAllBytes($m)
            $h = ('{0,-16}{1,-12}{2,-6}{3,-6}{4,-8}{5,-10}' -f
                  [IO.Path]::GetFileName($m), $MTime, 0, 0, '100644', $data.Length) + '`' + "`n"
            $b = $ascii.GetBytes($h); $out.Write($b, 0, $b.Length)
            $out.Write($data, 0, $data.Length)
            if ($data.Length % 2) { $out.WriteByte(10) }
        }
    }
    finally { $out.Close() }
}

function Get-GitValue([string[]]$GitArgs) {
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { return $null }
    $v = & git -C $SCRIPT_DIR @GitArgs 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $v) { return $null }
    return ([string]$v).Trim()
}

$debFile = $null
if ($Deb) {
    Write-Section 'Making the Debian package'

    $debArch = @{ 'x86_64' = 'amd64'; 'arm64' = 'arm64' }[$Arch]

    # Version: the game's own (from the About menu) + the commit it was built from.
    $baseVersion = '0.0'
    $hit = Select-String -Path (Join-Path $SCRIPT_DIR 'src\main\frontend\menu.cpp') `
                         -Pattern 'CANNONBALL (\d+\.\d+)' | Select-Object -First 1
    if ($hit) { $baseVersion = $hit.Matches[0].Groups[1].Value }
    $commitDate = Get-GitValue @('log', '-1', '--format=%cd', '--date=format:%Y%m%d')
    $commitSha  = Get-GitValue @('rev-parse', '--short', 'HEAD')
    $commitTime = Get-GitValue @('log', '-1', '--format=%ct')
    if ($commitDate -and $commitSha) { $version = "$baseVersion+git$commitDate.$commitSha" }
    else                             { $version = "$baseVersion+$((Get-Date).ToString('yyyyMMdd'))" }
    $mtime = if ($commitTime) { [long]$commitTime } else { [DateTimeOffset]::UtcNow.ToUnixTimeSeconds() }

    if (-not $Maintainer) {
        # The name and email git puts on your commits ("Name <email> <time> <zone>").
        $ident = Get-GitValue @('var', 'GIT_AUTHOR_IDENT')
        $Maintainer = if ($ident -match '^(.+? <[^>]+>)') { $Matches[1] } else { 'CannonBall builder <nobody@localhost>' }
    }

    $work = Join-Path $buildDir 'deb-work'
    if (Test-Path $work) { Remove-Item -Recurse -Force $work }
    New-Item -ItemType Directory -Path $work -Force | Out-Null

    $launcher = Join-Path $work 'cannonball.sh'
    $desktop  = Join-Path $work 'cannonball.desktop'
    Write-LfFile $launcher $DEB_LAUNCHER
    Write-LfFile $desktop  $DEB_DESKTOP

    $share   = './usr/share/games/cannonball'
    $entries = New-Object System.Collections.Generic.List[object]
    function Add-Entry([string]$Path, [string]$Src, [string]$Mode = '0644') {
        $entries.Add([pscustomobject]@{ Path = $Path; Src = $Src; Mode = $Mode })
    }
    Add-Entry './usr/games/cannonball'                $launcher '0755'
    Add-Entry './usr/lib/games/cannonball/cannonball' (Join-Path $buildDir 'cannonball') '0755'
    Add-Entry "$share/config.xml"                     (Join-Path $buildDir 'config.xml')
    Add-Entry "$share/roms.txt"                       (Join-Path $SCRIPT_DIR 'roms\roms.txt')
    foreach ($f in Get-ChildItem -Path (Join-Path $buildDir 'res') -File) {
        Add-Entry "$share/res/$($f.Name)" $f.FullName
    }
    # ROMs from .\roms, unless -NoRoms. Without any, each user adds their own.
    $debRoms = @()
    if (-not $NoRoms) {
        $debRoms = @(Get-ChildItem -Path (Join-Path $SCRIPT_DIR 'roms') -File -ErrorAction SilentlyContinue |
                     Where-Object { $_.Name -ne 'roms.txt' })
    }
    foreach ($f in $debRoms) { Add-Entry "$share/roms/$($f.Name)" $f.FullName }
    $debHasRoms = ($debRoms.Count -gt 0)
    Add-Entry './usr/share/applications/cannonball.desktop' $desktop
    Add-Entry './usr/share/icons/hicolor/256x256/apps/cannonball.png' (Join-Path $SCRIPT_DIR 'res\icon.png')

    $installedKiB = [long][Math]::Ceiling((($entries | ForEach-Object { (Get-Item $_.Src).Length } |
                                            Measure-Object -Sum).Sum) / 1024)

    $depends = "libc6 (>= $GLIBC_VERSION), libsdl2-2.0-0 (>= 2.0.20)"
    if ($gles) { $depends += ', libgles2' }

    $control = @"
Package: cannonball
Version: $version
Architecture: $debArch
Maintainer: $Maintainer
Installed-Size: $installedKiB
Depends: $depends
Section: games
Priority: optional
Homepage: https://github.com/djyt/cannonball
Description: Enhanced OutRun engine
 CannonBall runs Sega's 1986 arcade game OutRun, translated from the original
 arcade code to C++, with optional enhancements such as widescreen, higher
 resolution, smoothing and time trial modes. It needs the original OutRun
 Revision B arcade ROMs$(if ($debHasRoms) { ', which are included.' } else { ', which are not included: each user copies them to\n ~/.local/share/cannonball/roms.' })
 .
 Cross-compiled on Windows with Zig ($(if ($gles) { 'OpenGL ES renderer' } else { 'standard renderer' })).

"@ -replace '\\n', "`n"
    $md5sums = ($entries | ForEach-Object {
        "$((Get-FileHash -Algorithm MD5 -LiteralPath $_.Src).Hash.ToLower())  $($_.Path.Substring(2))"
    }) -join "`n"

    $controlFile = Join-Path $work 'control'
    $md5File     = Join-Path $work 'md5sums'
    Write-LfFile $controlFile ($control.TrimEnd() + "`n")
    Write-LfFile $md5File ($md5sums + "`n")

    $binaryFile = Join-Path $work 'debian-binary'
    Write-LfFile $binaryFile "2.0`n"

    $controlTar = Join-Path $work 'control.tar.gz'
    $dataTar    = Join-Path $work 'data.tar.gz'
    New-DebTar $controlTar @(
        [pscustomobject]@{ Path = './control'; Src = $controlFile; Mode = '0644' },
        [pscustomobject]@{ Path = './md5sums'; Src = $md5File;     Mode = '0644' }) $mtime
    New-DebTar $dataTar $entries $mtime

    $debFile = Join-Path $buildDir "cannonball_$($version)_$debArch.deb"
    Get-ChildItem -Path $buildDir -Filter 'cannonball_*.deb' | Remove-Item -Force
    New-ArArchive $debFile @($binaryFile, $controlTar, $dataTar) $mtime
    Remove-Item -Recurse -Force $work

    Write-Host "Package:   cannonball $version ($debArch), $($entries.Count) files, $installedKiB KiB installed"
    Write-Host "Depends:   $depends"
    Write-Host "ROMs:      $(if ($debHasRoms) { "$($debRoms.Count) included" } elseif ($NoRoms) { 'left out (-NoRoms)' } else { 'none in .\roms, so not included' })"
}

# ------------------------------------------------------------
# Result
# ------------------------------------------------------------

Write-Section 'BUILD COMPLETE'

$exe = Join-Path $buildDir 'cannonball'
if (-not (Test-Path $exe)) {
    Write-Warning "Build finished but $exe was not found."
    Finish-Script 1
}

Write-Host "Linux executable ($triple):"
Write-Host "  $exe"
Write-Host
Write-Host 'Copy the whole folder (cannonball, config.xml, res, roms) to the Linux machine, then:'
Write-Host "  sudo apt install libsdl2-2.0-0$(if ($gles) { ' libgles2' })"
Write-Host '  chmod +x cannonball'
Write-Host '  ./cannonball'
Write-Host
Write-Host 'Tip: tar keeps the executable bit, e.g. from this folder:'
Write-Host "  tar -czf cannonball-linux-$Arch.tar.gz -C $BuildFolder cannonball config.xml res roms"

if ($debFile) {
    Write-Host
    Write-Host 'Debian package (Ubuntu, Debian, Raspberry Pi OS):'
    Write-Host "  $debFile"
    Write-Host 'Install it on the Linux machine (apt also installs SDL2 if needed):'
    Write-Host "  sudo apt install ./$([IO.Path]::GetFileName($debFile))"
    Write-Host 'Then start CannonBall from the Games menu, or run: cannonball'
    if (-not $debHasRoms) { Write-Host 'Each user puts the ROMs in ~/.local/share/cannonball/roms' }
}

Finish-Script 0
