#Requires -Version 5.1

param(
    [switch]$GitPull,
    [switch]$BackupFiles,
    [switch]$Clean,
    [switch]$NoPause,
    [switch]$ToolsOnly,
    [ValidateSet("Release", "Debug", "RelWithDebInfo", "MinSizeRel")]
    [string]$BuildType = "Release",
    [string]$BuildFolder
)
$DEFAULT_BUILD_FOLDER = "build"
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # Invoke-WebRequest is very slow in PS 5.1 with the progress bar

# Windows PowerShell 5.1 may default to TLS 1.0; GitHub requires TLS 1.2.
[Net.ServicePointManager]::SecurityProtocol =
    [Net.ServicePointManager]::SecurityProtocol -bor
    [Net.SecurityProtocolType]::Tls12

# ============================================================
# CannonBall (OutRun engine) - Windows / Zig setup and build
#
# This script:
#   - Installs CMake, Ninja and Zig 0.17.0 if missing
#     (elevates to Administrator ONLY when something must be installed)
#   - Installs Git if missing and -GitPull is used
#   - Optionally updates this repository (-GitPull)
#   - Generates the Zig CMake toolchain + wrapper files
#   - Downloads pinned, SHA-256 verified dependencies into .\extern:
#       * SDL2 MinGW development package (SDL2.dll + import libs)
#       * Boost headers (header-only use: property_tree, crc, algorithm)
#   - Configures cmake\CMakeLists.txt with TARGET=win64-zig.cmake
#   - Builds cannonball.exe with Ninja
#   - Copies SDL2.dll and any ROMs from .\roms next to the executable
#
# DirectInput / OpenGL import libraries ship with Zig's MinGW-w64,
# so the DirectX 8.1 SDK and Visual Studio are NOT required.
#
# ROMs are not needed to build. Place the OutRun Revision B ROMs in
# .\roms (see roms\roms.txt) and they are copied to <build>\roms.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File zig-setup.ps1
#   powershell -ExecutionPolicy Bypass -File zig-setup.ps1 -GitPull
#   powershell -ExecutionPolicy Bypass -File zig-setup.ps1 -Clean -BuildType Debug
#
#   -GitPull       git pull --ff-only this repository first
#   -BackupFiles   keep timestamped copies of regenerated toolchain files
#   -Clean         delete the build folder before configuring (needed
#                  after changing Zig location / toolchain file)
#   -BuildType     Release (default), Debug, RelWithDebInfo, MinSizeRel
#   -BuildFolder   build directory name (default: build)
#   -NoPause       don't wait for ENTER at the end (for automation)
#   -ToolsOnly     only install CMake, Ninja and Zig, then stop (used by
#                  build.bat for the Linux, Raspberry Pi and web builds)
# ============================================================


# ------------------------------------------------------------
# Pinned versions
# ------------------------------------------------------------

$ZIG_VERSION   = "0.17.0"
$CMAKE_VERSION = "4.4.4"
$NINJA_VERSION = "1.13.2"

$SDL2_VERSION = "2.32.10"
$SDL2_URL     = "https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-devel-$SDL2_VERSION-mingw.zip"
$SDL2_SHA256  = "f15cff5fca62ec9381a016ef1d42a95c638cd72d2f226ba5781c76fe43dbd1ac"

$BOOST_VERSION = "1.88.0"
$BOOST_URL     = "https://github.com/boostorg/boost/releases/download/boost-$BOOST_VERSION/boost-$BOOST_VERSION-b2-nodocs.tar.xz"
$BOOST_SHA256  = "ad9ce2c91bc0977a7adc92d51558f3b9c53596bb88246a280175ebb475da1762"


# ------------------------------------------------------------
# Paths
# ------------------------------------------------------------

$SCRIPT_DIR = Split-Path -Parent $MyInvocation.MyCommand.Definition

Set-Location $SCRIPT_DIR

$script:TranscriptStarted = $false


# ------------------------------------------------------------
# Helper: finish (stop logging, optionally wait, exit)
# ------------------------------------------------------------

function Finish-Script {
    param(
        [int]$ExitCode = 0
    )

    if ($script:TranscriptStarted) {
        Write-Host
        Write-Host "Log file:"
        Write-Host "  $logFile"
        Write-Host

        Stop-Transcript | Out-Null
        $script:TranscriptStarted = $false
    }

    if (-not $NoPause) {
        Write-Host
        Write-Host "Press ENTER to close..."
        Read-Host | Out-Null
    }

    exit $ExitCode
}

# Any terminating error: report it, keep the window open, exit 1.
trap {
    Write-Host
    Write-Host "============================================================" -ForegroundColor Red
    Write-Host " BUILD FAILED" -ForegroundColor Red
    Write-Host "============================================================" -ForegroundColor Red
    Write-Host
    Write-Host $_.Exception.Message -ForegroundColor Red
    Write-Host $_.InvocationInfo.PositionMessage
    Finish-Script 1
}


# ------------------------------------------------------------
# Helper: refresh PATH
# ------------------------------------------------------------

function Refresh-Path {
    $machinePath = [Environment]::GetEnvironmentVariable(
        "Path",
        "Machine"
    )

    $userPath = [Environment]::GetEnvironmentVariable(
        "Path",
        "User"
    )

    $env:Path = "$machinePath;$userPath"
}


# ------------------------------------------------------------
# Helper: add directory to machine PATH
# ------------------------------------------------------------

function Add-MachinePath([string]$PathToAdd) {

    $machinePath = [Environment]::GetEnvironmentVariable(
        "Path",
        "Machine"
    )

    $entries = $machinePath -split ';' |
        Where-Object {
            $_ -and $_.Trim() -ne ""
        }

    $normalised = $PathToAdd.TrimEnd('\')

    $exists = $entries |
        Where-Object {
            $_.TrimEnd('\') -ieq $normalised
        }

    if (-not $exists) {

        Write-Host "Adding to machine PATH:"
        Write-Host "  $PathToAdd"

        $newPath =
            $machinePath.TrimEnd(';') +
            ";" +
            $PathToAdd

        [Environment]::SetEnvironmentVariable(
            "Path",
            $newPath,
            "Machine"
        )
    }
}


# ------------------------------------------------------------
# Helper: test whether a command exists / locate it
# ------------------------------------------------------------

function Test-CommandExists([string]$Command) {

    $result = Get-Command $Command -ErrorAction SilentlyContinue

    return ($null -ne $result)
}

function Find-Executable([string]$Name) {

    $command = Get-Command $Name -ErrorAction SilentlyContinue

    if ($null -eq $command) {
        return $null
    }

    return $command.Source
}


# ------------------------------------------------------------
# Helper: Zig version (or $null)
# ------------------------------------------------------------

function Get-ZigVersion([string]$ZigExe) {

    if (-not $ZigExe) {
        return $null
    }

    try {
        return (& $ZigExe version).Trim()
    }
    catch {
        return $null
    }
}


# ------------------------------------------------------------
# Helper: CMake-friendly path (forward slashes)
# ------------------------------------------------------------

function ConvertTo-CMakePath([string]$Path) {
    return ($Path -replace '\\', '/')
}


# ------------------------------------------------------------
# Helper: backup an existing generated file
# ------------------------------------------------------------

function Backup-IfExists([string]$Path) {

    if (-not $BackupFiles) {
        return
    }

    if (-not (Test-Path $Path -PathType Leaf)) {
        return
    }

    $directory = Split-Path -Parent $Path
    $filename  = Split-Path -Leaf $Path

    $stamp = Get-Date -Format "dd_MM_yyyy_HH_mm_ss"

    $backup = Join-Path `
        $directory `
        "${filename}_${stamp}"

    # Avoid collisions if the script runs more than once
    # during the same second.
    $counter = 1

    while (Test-Path $backup) {

        $backup = Join-Path `
            $directory `
            "${filename}_${stamp}_${counter}"

        $counter++
    }

    Write-Host
    Write-Host "Backing up existing file:"
    Write-Host "  $Path"
    Write-Host "  -> $backup"

    Move-Item `
        -LiteralPath $Path `
        -Destination $backup
}


# ------------------------------------------------------------
# Helper: write a generated text file (ASCII)
# ------------------------------------------------------------

function Write-GeneratedFile([string]$Path, [string]$Content) {

    Backup-IfExists $Path

    $Content | Set-Content `
        -Path $Path `
        -Encoding ASCII

    Write-Host "Generated:"
    Write-Host "  $Path"
}


# ------------------------------------------------------------
# Helper: download, verify and extract a pinned archive
#
# $Extract is a scriptblock: param($Archive, $Staging) that
# extracts the archive into $Staging and returns the path of
# the directory that should become $Destination.
# ------------------------------------------------------------

function Install-PinnedArchive {
    param(
        [string]$Name,
        [string]$Version,
        [string]$Url,
        [string]$Sha256,
        [string]$Destination,
        [scriptblock]$Extract
    )

    Write-Host
    Write-Host "------------------------------------------------------------"
    Write-Host "Dependency: $Name $Version"
    Write-Host "------------------------------------------------------------"

    $marker = Join-Path $Destination ".cannonball-version"

    if ((Test-Path $marker) -and
        ((Get-Content $marker -Raw).Trim() -eq $Version)) {

        Write-Host "Already installed:"
        Write-Host "  $Destination"
        return
    }

    $downloadDir = Join-Path $externDir "_downloads"

    New-Item `
        -ItemType Directory `
        -Path $downloadDir `
        -Force | Out-Null

    $archive = Join-Path $downloadDir ([IO.Path]::GetFileName($Url))

    $haveValidArchive = $false

    if (Test-Path $archive) {
        $hash = (Get-FileHash -Algorithm SHA256 -Path $archive).Hash
        $haveValidArchive = ($hash -ieq $Sha256)
    }

    if (-not $haveValidArchive) {

        Write-Host "Downloading:"
        Write-Host "  $Url"

        Invoke-WebRequest `
            -Uri $Url `
            -OutFile $archive `
            -UseBasicParsing

        $hash = (Get-FileHash -Algorithm SHA256 -Path $archive).Hash

        if ($hash -ine $Sha256) {
            Remove-Item -Force $archive
            throw "$Name download failed SHA-256 verification.`n  expected $Sha256`n  got      $hash"
        }
    }

    Write-Host "SHA-256 verified."

    $staging = Join-Path $externDir "_staging_$Name"

    if (Test-Path $staging) {
        Remove-Item -Recurse -Force $staging
    }

    New-Item `
        -ItemType Directory `
        -Path $staging `
        -Force | Out-Null

    Write-Host "Extracting..."

    $extractedRoot = & $Extract $archive $staging

    if (-not (Test-Path $extractedRoot)) {
        throw "$Name archive did not contain the expected directory: $extractedRoot"
    }

    if (Test-Path $Destination) {
        Write-Host "Removing previous version:"
        Write-Host "  $Destination"
        Remove-Item -Recurse -Force $Destination
    }

    Move-Item `
        -LiteralPath $extractedRoot `
        -Destination $Destination

    Set-Content `
        -Path $marker `
        -Value $Version `
        -Encoding ASCII

    Remove-Item -Recurse -Force $staging

    Write-Host "Installed:"
    Write-Host "  $Destination"
}


# ============================================================
# Detect missing tools and elevate only if an install is needed
# ============================================================

Refresh-Path

$missingTools = @()

if ($GitPull -and -not (Test-CommandExists "git.exe")) {
    $missingTools += "Git"
}

if (-not (Test-CommandExists "cmake.exe")) {
    $missingTools += "CMake"
}

if (-not (Test-CommandExists "ninja.exe")) {
    $missingTools += "Ninja"
}

if ((Get-ZigVersion (Find-Executable "zig.exe")) -ne $ZIG_VERSION) {
    $missingTools += "Zig $ZIG_VERSION"
}

$principal = New-Object Security.Principal.WindowsPrincipal(
    [Security.Principal.WindowsIdentity]::GetCurrent()
)

$isAdmin = $principal.IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator
)

if ($missingTools.Count -gt 0 -and -not $isAdmin) {

    Write-Host
    Write-Host "The following tools must be installed:"
    $missingTools | ForEach-Object { Write-Host "  $_" }
    Write-Host
    Write-Host "Administrator privileges are required."
    Write-Host "Restarting PowerShell as Administrator..."
    Write-Host

    $arguments = @(
        "-NoProfile"
        "-ExecutionPolicy"
        "Bypass"
        "-File"
        "`"$PSCommandPath`""
    )

    # Forward every parameter the user passed.
    foreach ($param in $PSBoundParameters.GetEnumerator()) {

        if ($param.Value -is [System.Management.Automation.SwitchParameter]) {
            if ($param.Value.IsPresent) {
                $arguments += "-$($param.Key)"
            }
        }
        else {
            $arguments += "-$($param.Key)"
            $arguments += "`"$($param.Value)`""
        }
    }

    # Wait for the elevated copy, so a caller (such as build.bat) doesn't carry on
    # before the tools are installed, and pass on its exit code.
    $elevated = Start-Process `
        -FilePath "powershell.exe" `
        -Verb RunAs `
        -ArgumentList $arguments `
        -Wait `
        -PassThru

    exit $elevated.ExitCode
}


# ============================================================
# Logging
# ============================================================

$logDir = Join-Path $SCRIPT_DIR "logs"

New-Item `
    -ItemType Directory `
    -Path $logDir `
    -Force | Out-Null

$timestamp = Get-Date -Format "dd_MM_yyyy_HH_mm_ss"

$logFile = Join-Path `
    $logDir `
    "zig-setup_$timestamp.log"

Start-Transcript `
    -Path $logFile `
    -Append | Out-Null

$script:TranscriptStarted = $true

Write-Host
Write-Host "============================================================"
Write-Host " CannonBall - Windows Zig Setup"
Write-Host "============================================================"
Write-Host
Write-Host "Project directory:"
Write-Host "  $SCRIPT_DIR"
Write-Host
Write-Host "Log file:"
Write-Host "  $logFile"
Write-Host
Write-Host "Build type:     $BuildType"
Write-Host "Git pull:       $(if ($GitPull) { 'ENABLED (-GitPull)' } else { 'DISABLED' })"
Write-Host "Administrator:  $isAdmin"
Write-Host


# ------------------------------------------------------------
# Check / install Git (only needed for -GitPull)
# ------------------------------------------------------------

if ($GitPull) {

    Write-Host
    Write-Host "============================================================"
    Write-Host " Checking Git"
    Write-Host "============================================================"
    Write-Host

    if (-not (Test-CommandExists "git.exe")) {

        Write-Host "Git was not found."
        Write-Host "Installing Git using winget..."
        Write-Host

        winget install `
            --id Git.Git `
            --exact `
            --accept-source-agreements `
            --accept-package-agreements

        if ($LASTEXITCODE -ne 0) {
            throw "Git installation failed."
        }

        Refresh-Path
    }

    $gitExe = Find-Executable "git.exe"

    if (-not $gitExe) {
        throw "Git could not be located after installation."
    }

    Write-Host "Git:"
    Write-Host "  $gitExe"


    # --------------------------------------------------------
    # Update CannonBall repository
    # --------------------------------------------------------

    Write-Host
    Write-Host "============================================================"
    Write-Host " Updating CannonBall source repository"
    Write-Host "============================================================"
    Write-Host

    if (-not (Test-Path (Join-Path $SCRIPT_DIR ".git"))) {
        throw "$SCRIPT_DIR is not a Git repository."
    }

    Push-Location $SCRIPT_DIR

    try {

        & $gitExe pull --ff-only

        if ($LASTEXITCODE -ne 0) {
            throw "git pull --ff-only failed."
        }

    }
    finally {
        Pop-Location
    }

    Write-Host
    Write-Host "CannonBall repository is up to date."
}


# ------------------------------------------------------------
# Check / install CMake
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Checking CMake"
Write-Host "============================================================"
Write-Host

$CMAKE_MSI_URL = "https://github.com/Kitware/CMake/releases/download/v$CMAKE_VERSION/cmake-$CMAKE_VERSION-windows-x86_64.msi"

if (-not (Test-CommandExists "cmake.exe")) {

    Write-Host "CMake was not found."
    Write-Host
    Write-Host "Installing CMake $CMAKE_VERSION using the official Kitware MSI..."
    Write-Host

    $tempDir = Join-Path $env:TEMP "cannonball-cmake-install"
    $cmakeMsi = Join-Path $tempDir "cmake-$CMAKE_VERSION-windows-x86_64.msi"

    New-Item `
        -ItemType Directory `
        -Path $tempDir `
        -Force | Out-Null

    try {

        Write-Host "Downloading:"
        Write-Host "  $CMAKE_MSI_URL"
        Write-Host

        Invoke-WebRequest `
            -Uri $CMAKE_MSI_URL `
            -OutFile $cmakeMsi `
            -UseBasicParsing

        if (-not (Test-Path $cmakeMsi)) {
            throw "CMake MSI download failed."
        }

        Write-Host "Installing CMake MSI..."
        Write-Host

        $msiProcess = Start-Process `
            -FilePath "msiexec.exe" `
            -ArgumentList @(
                "/i"
                "`"$cmakeMsi`""
                "/quiet"
                "/norestart"
                "ADD_CMAKE_TO_PATH=System"
            ) `
            -Wait `
            -PassThru

        if ($msiProcess.ExitCode -ne 0) {
            throw "CMake MSI installation failed with exit code $($msiProcess.ExitCode)."
        }

        Write-Host "CMake MSI installation completed."

    }
    catch {

        Write-Warning "CMake MSI installation failed."
        Write-Warning $_.Exception.Message
        Write-Host

        # ----------------------------------------------------
        # Fall back to WinGet
        # ----------------------------------------------------

        if (Test-CommandExists "winget.exe") {

            Write-Host "Falling back to WinGet..."
            Write-Host

            winget install `
                --id Kitware.CMake `
                --exact `
                --accept-source-agreements `
                --accept-package-agreements

            if ($LASTEXITCODE -ne 0) {
                throw "CMake installation failed using both the official MSI and WinGet."
            }

        }
        else {
            throw @"
CMake installation failed using the official MSI, and WinGet is not available.

MSI:
  $CMAKE_MSI_URL

Please install CMake manually and rerun this script.
"@
        }
    }

    Refresh-Path
}

$cmakeExe = Find-Executable "cmake.exe"

if (-not $cmakeExe) {
    throw "CMake could not be located after installation."
}

$cmakeDir = Split-Path -Parent $cmakeExe

Write-Host "CMake:"
Write-Host "  $cmakeExe"


# ------------------------------------------------------------
# Check / install Ninja
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Checking Ninja"
Write-Host "============================================================"
Write-Host

if (-not (Test-CommandExists "ninja.exe")) {

    Write-Host "Ninja was not found."
    Write-Host "Downloading Ninja $NINJA_VERSION..."
    Write-Host

    $ninjaUrl =
        "https://github.com/ninja-build/ninja/releases/download/" +
        "v$NINJA_VERSION/ninja-win.zip"

    $ninjaZip = Join-Path $env:TEMP "ninja-win.zip"
    $ninjaTemp = Join-Path $env:TEMP "ninja-win"

    if (Test-Path $ninjaTemp) {
        Remove-Item `
            -Recurse `
            -Force `
            $ninjaTemp
    }

    Invoke-WebRequest `
        -Uri $ninjaUrl `
        -OutFile $ninjaZip `
        -UseBasicParsing

    Expand-Archive `
        -Path $ninjaZip `
        -DestinationPath $ninjaTemp `
        -Force

    $ninjaSource = Join-Path $ninjaTemp "ninja.exe"

    if (-not (Test-Path $ninjaSource)) {
        throw "Ninja executable was not found in downloaded archive."
    }

    # Ninja goes beside cmake.exe, which is already on PATH.
    $ninjaDestination = Join-Path $cmakeDir "ninja.exe"

    Write-Host "Installing Ninja:"
    Write-Host "  $ninjaDestination"

    Copy-Item `
        -Force `
        $ninjaSource `
        $ninjaDestination

    Add-MachinePath $cmakeDir

    Refresh-Path
}

$ninjaExe = Find-Executable "ninja.exe"

if (-not $ninjaExe) {
    throw "Ninja could not be located."
}

Write-Host "Ninja:"
Write-Host "  $ninjaExe"


# ------------------------------------------------------------
# Check / install Zig
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Checking Zig"
Write-Host "============================================================"
Write-Host

$zigExe = Find-Executable "zig.exe"
$installedVersion = Get-ZigVersion $zigExe

if ($zigExe) {

    Write-Host "Found Zig:"
    Write-Host "  $zigExe"
    Write-Host "  Version: $installedVersion"
    Write-Host
}

if ($installedVersion -ne $ZIG_VERSION) {

    if ($zigExe) {
        Write-Warning "Zig $installedVersion is installed; expected $ZIG_VERSION."
        Write-Host
    }

    $zigPackage = "zig-x86_64-windows-$ZIG_VERSION"

    $zigUrl =
        "https://ziglang.org/download/$ZIG_VERSION/" +
        "$zigPackage.zip"

    $zigZip  = Join-Path $env:TEMP "$zigPackage.zip"
    $zigTemp = Join-Path $env:TEMP $zigPackage

    Write-Host "Downloading Zig $ZIG_VERSION..."
    Write-Host "  $zigUrl"
    Write-Host

    Invoke-WebRequest `
        -Uri $zigUrl `
        -OutFile $zigZip `
        -UseBasicParsing

    if (Test-Path $zigTemp) {
        Remove-Item `
            -Recurse `
            -Force `
            $zigTemp
    }

    Expand-Archive `
        -Path $zigZip `
        -DestinationPath $zigTemp `
        -Force

    $zigExtractedDir = Join-Path $zigTemp $zigPackage

    if (-not (Test-Path $zigExtractedDir)) {
        throw "Zig archive did not contain the expected directory."
    }

    $zigInstallDir = "C:\Program Files\Zig"

    if (Test-Path $zigInstallDir) {

        Write-Host "Removing existing Zig installation:"
        Write-Host "  $zigInstallDir"

        Remove-Item `
            -Recurse `
            -Force `
            $zigInstallDir
    }

    Write-Host "Installing Zig:"
    Write-Host "  $zigInstallDir"

    New-Item `
        -ItemType Directory `
        -Path $zigInstallDir `
        -Force | Out-Null

    Copy-Item `
        -Recurse `
        -Force `
        (Join-Path $zigExtractedDir "*") `
        $zigInstallDir

    Add-MachinePath $zigInstallDir

    Refresh-Path

    # Use the freshly installed copy explicitly, in case an older
    # zig.exe appears earlier on PATH.
    $zigExe = Join-Path $zigInstallDir "zig.exe"
    $installedVersion = Get-ZigVersion $zigExe
}

if ($installedVersion -ne $ZIG_VERSION) {
    throw "Expected Zig $ZIG_VERSION but found Zig $installedVersion."
}

Write-Host "Zig:"
Write-Host "  $zigExe"
Write-Host "  Version: $installedVersion"


# -ToolsOnly: CMake, Ninja and Zig are installed; that's all that was asked for.
if ($ToolsOnly) {
    Write-Host
    Write-Host "Tools ready (-ToolsOnly): CMake, Ninja and Zig $ZIG_VERSION."
    Finish-Script 0
}


# ------------------------------------------------------------
# Generate Zig CMake toolchain
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Generating Zig CMake toolchain"
Write-Host "============================================================"
Write-Host

$zigCmakePath = ConvertTo-CMakePath $zigExe

$toolchainFile = Join-Path $SCRIPT_DIR "zig-windows.cmake"

Write-GeneratedFile $toolchainFile @"
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(ZIG "${zigCmakePath}")

set(CMAKE_C_COMPILER "`${ZIG}")
set(CMAKE_CXX_COMPILER "`${ZIG}")

set(CMAKE_C_COMPILER_ARG1 "cc")
set(CMAKE_CXX_COMPILER_ARG1 "c++")

set(CMAKE_C_COMPILER_TARGET "x86_64-windows-gnu")
set(CMAKE_CXX_COMPILER_TARGET "x86_64-windows-gnu")

set(CMAKE_AR "`${CMAKE_CURRENT_LIST_DIR}/zig-ar.cmd"
    CACHE FILEPATH "Zig archiver")

set(CMAKE_RANLIB "`${CMAKE_CURRENT_LIST_DIR}/zig-ranlib.cmd"
    CACHE FILEPATH "Zig ranlib")

set(CMAKE_C_COMPILER_AR "`${ZIG}"
    CACHE FILEPATH "Zig compiler archiver")

set(CMAKE_CXX_COMPILER_AR "`${ZIG}"
    CACHE FILEPATH "Zig CXX compiler archiver")

set(CMAKE_LINKER "`${ZIG}"
    CACHE FILEPATH "Zig linker")

set(CMAKE_C_FLAGS_INIT "-fno-sanitize=all")
set(CMAKE_CXX_FLAGS_INIT "-fno-sanitize=all")

# Windows resources (res/cannonball.rc - the exe icon): use Zig's bundled
# resource compiler (resinator). It produces a .res file that zig c++ links
# directly, so windres / a MinGW install is not needed.
set(CMAKE_RC_COMPILER "`${ZIG}")
set(CMAKE_RC_COMPILE_OBJECT
    "<CMAKE_RC_COMPILER> rc /:auto-includes gnu <DEFINES> <INCLUDES> <FLAGS> /fo <OBJECT> -- <SOURCE>")
"@


# ------------------------------------------------------------
# Generate Zig wrapper scripts
#
# zig-ar / zig-ranlib are used by the toolchain. zig-cc / zig-c++
# are for compatibility/manual use only; the toolchain uses
# CMAKE_<LANG>_COMPILER_ARG1 instead.
# ------------------------------------------------------------

$zigCmdPath = $zigExe.Replace('"', '""')

foreach ($tool in @("ar", "ranlib", "cc", "c++")) {

    Write-GeneratedFile (Join-Path $SCRIPT_DIR "zig-$tool.cmd") @"
@echo off
"$zigCmdPath" $tool %*
"@
}


# ------------------------------------------------------------
# External dependencies (pinned + SHA-256 verified)
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Checking external dependencies"
Write-Host "============================================================"

$externDir = Join-Path $SCRIPT_DIR "extern"

New-Item `
    -ItemType Directory `
    -Path $externDir `
    -Force | Out-Null

$sdl2Dir  = Join-Path $externDir "SDL2"
$boostDir = Join-Path $externDir "boost"


# ------------------------------------------------------------
# SDL2 (MinGW development package: headers, import libs, DLL)
# ------------------------------------------------------------

Install-PinnedArchive `
    -Name "SDL2" `
    -Version $SDL2_VERSION `
    -Url $SDL2_URL `
    -Sha256 $SDL2_SHA256 `
    -Destination $sdl2Dir `
    -Extract {
        param($Archive, $Staging)

        Expand-Archive `
            -Path $Archive `
            -DestinationPath $Staging `
            -Force

        return (Join-Path $Staging "SDL2-$SDL2_VERSION")
    }


# ------------------------------------------------------------
# Boost (headers only - only the boost/ folder is extracted)
# ------------------------------------------------------------

Install-PinnedArchive `
    -Name "Boost" `
    -Version $BOOST_VERSION `
    -Url $BOOST_URL `
    -Sha256 $BOOST_SHA256 `
    -Destination $boostDir `
    -Extract {
        param($Archive, $Staging)

        # tar.exe (bsdtar) ships with Windows 10 1803+ and handles .tar.xz.
        $tarExe = Join-Path $env:SystemRoot "System32\tar.exe"

        if (-not (Test-Path $tarExe)) {
            throw "tar.exe was not found at $tarExe (requires Windows 10 1803 or later)."
        }

        & $tarExe -xf $Archive -C $Staging "boost-$BOOST_VERSION/boost"

        if ($LASTEXITCODE -ne 0) {
            throw "Failed to extract Boost (tar exit code $LASTEXITCODE)."
        }

        return (Join-Path $Staging "boost-$BOOST_VERSION")
    }


# ------------------------------------------------------------
# Configure/build directories
# ------------------------------------------------------------

if ([string]::IsNullOrWhiteSpace($BuildFolder)) {
    $BuildFolder = $DEFAULT_BUILD_FOLDER
}

$buildDir = Join-Path $SCRIPT_DIR $BuildFolder

if ($Clean -and (Test-Path $buildDir)) {

    Write-Host
    Write-Host "Cleaning build directory:"
    Write-Host "  $buildDir"

    Remove-Item -Recurse -Force $buildDir
}

New-Item `
    -ItemType Directory `
    -Path $buildDir `
    -Force | Out-Null


# ------------------------------------------------------------
# Configure with CMake
#
# CannonBall's CMakeLists.txt lives in .\cmake and selects a
# platform file with -DTARGET; win64-zig.cmake is the Zig one.
#
# CMAKE_POLICY_VERSION_MINIMUM is required because CMakeLists.txt
# declares cmake_minimum_required(3.3.2), which CMake 4.x rejects.
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Configuring Windows Zig build"
Write-Host "============================================================"
Write-Host

& $cmakeExe `
    -S (Join-Path $SCRIPT_DIR "cmake") `
    -B $buildDir `
    -G Ninja `
    -Wno-dev `
    "-DCMAKE_MAKE_PROGRAM=$(ConvertTo-CMakePath $ninjaExe)" `
    "-DCMAKE_TOOLCHAIN_FILE=$(ConvertTo-CMakePath $toolchainFile)" `
    "-DCMAKE_BUILD_TYPE=$BuildType" `
    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON" `
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" `
    "-DTARGET=win64-zig.cmake" `
    "-DCANNONBALL_SDL2_DIR=$(ConvertTo-CMakePath $sdl2Dir)" `
    "-DCANNONBALL_BOOST_DIR=$(ConvertTo-CMakePath $boostDir)"

if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed. If you changed Zig or the toolchain, rerun with -Clean."
}


# ------------------------------------------------------------
# Build
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Building cannonball.exe"
Write-Host "============================================================"
Write-Host

& $ninjaExe `
    -C $buildDir `
    -v

if ($LASTEXITCODE -ne 0) {
    throw "Ninja build failed."
}


# ------------------------------------------------------------
# Runtime files
#
# CMake already copies config.xml and res\ into the build folder.
# Add SDL2.dll and the ROMs (config.xml expects .\roms\).
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " Copying runtime files"
Write-Host "============================================================"
Write-Host

$sdl2Dll = Join-Path $sdl2Dir "x86_64-w64-mingw32\bin\SDL2.dll"

Copy-Item `
    -Force `
    $sdl2Dll `
    $buildDir

Write-Host "Copied:"
Write-Host "  SDL2.dll"

$romSourceDir = Join-Path $SCRIPT_DIR "roms"
$romDestDir   = Join-Path $buildDir "roms"

New-Item `
    -ItemType Directory `
    -Path $romDestDir `
    -Force | Out-Null

$romFiles = @(
    Get-ChildItem `
        -Path $romSourceDir `
        -File `
        -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -ne "roms.txt" }
)

if ($romFiles.Count -eq 0) {

    Write-Warning "No ROM files were found in $romSourceDir"
    Write-Host
    Write-Host "The game will not start without the OutRun Revision B ROMs."
    Write-Host "Place them (see roms\roms.txt) in either:"
    Write-Host "  $romSourceDir   (then rerun this script)"
    Write-Host "  $romDestDir"
}
else {

    foreach ($rom in $romFiles) {
        Copy-Item -Force $rom.FullName $romDestDir
    }

    Write-Host "Copied $($romFiles.Count) ROM file(s) to:"
    Write-Host "  $romDestDir"
}


# ------------------------------------------------------------
# Final result
# ------------------------------------------------------------

Write-Host
Write-Host "============================================================"
Write-Host " BUILD COMPLETE"
Write-Host "============================================================"
Write-Host

$exe = Join-Path $buildDir "cannonball.exe"

if (Test-Path $exe) {

    Write-Host "Windows executable:"
    Write-Host "  $exe"
    Write-Host
    Write-Host "Run it from the build folder so it finds config.xml, res\ and roms\."

}
else {

    Write-Warning "Build completed but cannonball.exe was not found at:"
    Write-Host "  $exe"
}

Finish-Script 0
