#Requires -Version 5.1
<#
.SYNOPSIS
    CannonBall - build the web (WebAssembly) version on Windows, with Emscripten.

.DESCRIPTION
    Builds CannonBall to run in a web browser: WebGL graphics, Web Audio sound,
    keyboard and gamepads (the browser's Gamepad API). The ROMs from .\roms are
    embedded, so the page needs nothing else.

    Zig can compile to WebAssembly too, but has no browser SDL2 (graphics, sound,
    input); Emscripten, the standard WebAssembly toolchain, provides it. The
    script installs a pinned Emscripten into .\extern\emsdk on first run (about
    1 GB). It also needs CMake and Ninja (zig-setup.ps1 installs them), Git and
    Python.

    Output: <BuildFolder>\site\ with index.html (the launcher page, from
    web\index.html), cannonball.js, cannonball.wasm and cannonball.data. Serve
    that folder from any web server; opening index.html from disk doesn't work.

    Anyone who can open the page can download cannonball.data, which contains
    the ROMs: keep it on your own network.

.PARAMETER BuildType
    Release (default), Debug, RelWithDebInfo or MinSizeRel.
.PARAMETER BuildFolder
    Build folder (default: build\web).
.PARAMETER Clean
    Delete the build folder first.
.PARAMETER Deploy
    Copy the site to a Linux web server over SSH, e.g. -Deploy user@192.168.2.20.
    Files go straight into -DeployPath if that user can write to it; to allow
    that, run once on the server:
        sudo install -d -o <user> -g <user> /var/www/html/cannonball
    Otherwise they're installed with sudo (you'll be asked for your password).
.PARAMETER DeployPath
    Folder on the server (default: /var/www/html/cannonball, which nginx's
    default site serves as http://<server>/cannonball/).
.PARAMETER NoPause
    Don't wait for ENTER at the end.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File web-build.ps1
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File web-build.ps1 -Deploy user@192.168.2.20
#>
param(
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$BuildType = 'Release',
    [string]$BuildFolder = 'build\web',
    [switch]$Clean,
    [string]$Deploy,
    [string]$DeployPath = '/var/www/html/cannonball',
    [switch]$NoPause
)

$ErrorActionPreference = 'Stop'
$ProgressPreference    = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol =
    [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$SCRIPT_DIR = $PSScriptRoot

# ------------------------------------------------------------
# Pinned versions
# ------------------------------------------------------------

$EMSDK_VERSION = '6.0.13'
$EMSDK_REPO    = 'https://github.com/emscripten-core/emsdk.git'

$BOOST_VERSION = '1.88.0'
$BOOST_URL     = "https://github.com/boostorg/boost/releases/download/boost-$BOOST_VERSION/boost-$BOOST_VERSION-b2-nodocs.tar.xz"
$BOOST_SHA256  = 'ad9ce2c91bc0977a7adc92d51558f3b9c53596bb88246a280175ebb475da1762'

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

function ConvertTo-CMakePath([string]$Path) { return ($Path -replace '\\', '/') }

function Find-Tool([string]$Name, [string[]]$Fallbacks) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd) { return $cmd.Source }
    foreach ($f in $Fallbacks) {
        $hit = Get-ChildItem -Path $f -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($hit) { return $hit.FullName }
    }
    return $null
}

function Invoke-Checked([string]$What, [scriptblock]$Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed (exit code $LASTEXITCODE)." }
}

# ------------------------------------------------------------
# Tools
# ------------------------------------------------------------

Write-Section 'CannonBall - web build (Emscripten / WebAssembly)'

$cmakeExe  = Find-Tool 'cmake'  @("$env:ProgramFiles\CMake\bin\cmake.exe")
$ninjaExe  = Find-Tool 'ninja'  @(
    "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Ninja-build.Ninja*\ninja.exe",
    "$env:LOCALAPPDATA\Microsoft\WinGet\Links\ninja.exe")
$gitExe    = Find-Tool 'git'    @("$env:ProgramFiles\Git\cmd\git.exe")
$pythonExe = Find-Tool 'python' @()
$tarExe    = Join-Path $env:SystemRoot 'System32\tar.exe'

$missing = @()
if (-not $cmakeExe)  { $missing += 'CMake (run zig-setup.ps1 once)' }
if (-not $ninjaExe)  { $missing += 'Ninja (run zig-setup.ps1 once)' }
if (-not $gitExe)    { $missing += 'Git' }
if (-not $pythonExe) { $missing += 'Python 3' }
if ($missing) {
    Write-Warning "Not found: $($missing -join ', ')"
    Finish-Script 1
}

$externDir = Join-Path $SCRIPT_DIR 'extern'
New-Item -ItemType Directory -Path $externDir -Force | Out-Null

# ------------------------------------------------------------
# Emscripten SDK
# ------------------------------------------------------------

Write-Section "Emscripten $EMSDK_VERSION"

$emsdkDir    = Join-Path $externDir 'emsdk'
$emsdkMarker = Join-Path $emsdkDir '.cannonball-version'

if (-not ((Test-Path $emsdkMarker) -and ((Get-Content $emsdkMarker -Raw).Trim() -eq $EMSDK_VERSION))) {
    if (-not (Test-Path (Join-Path $emsdkDir 'emsdk.py'))) {
        Write-Host "Cloning emsdk into $emsdkDir"
        Invoke-Checked 'git clone emsdk' { & $gitExe clone --quiet $EMSDK_REPO $emsdkDir }
    }
    Invoke-Checked 'git fetch emsdk' { & $gitExe -C $emsdkDir fetch --quiet --tags }
    Invoke-Checked 'git checkout emsdk' { & $gitExe -C $emsdkDir checkout --quiet $EMSDK_VERSION }

    Write-Host "Installing Emscripten $EMSDK_VERSION (first time only; about 1 GB)..."
    Invoke-Checked 'emsdk install'  { & $pythonExe (Join-Path $emsdkDir 'emsdk.py') install  $EMSDK_VERSION }
    Invoke-Checked 'emsdk activate' { & $pythonExe (Join-Path $emsdkDir 'emsdk.py') activate $EMSDK_VERSION }
    Set-Content -Path $emsdkMarker -Value $EMSDK_VERSION -Encoding ASCII
}
else {
    Write-Host "Already installed in $emsdkDir"
}

# Emscripten's environment (PATH, EMSDK, EM_CONFIG) for this session only.
. (Join-Path $emsdkDir 'emsdk_env.ps1') | Out-Null
# Newer Emscripten ships emcmake.exe, older ones emcmake.bat.
$emcmake = @('emcmake.exe', 'emcmake.bat') |
    ForEach-Object { Join-Path $emsdkDir "upstream\emscripten\$_" } |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $emcmake) { throw "emcmake not found at $emcmake. Delete $emsdkDir and run again." }

# ------------------------------------------------------------
# Boost headers (shared with the other build scripts)
# ------------------------------------------------------------

$boostDir    = Join-Path $externDir 'boost'
$boostMarker = Join-Path $boostDir '.cannonball-version'
if (-not ((Test-Path $boostMarker) -and ((Get-Content $boostMarker -Raw).Trim() -eq $BOOST_VERSION))) {
    Write-Host "Boost ${BOOST_VERSION}:"
    $downloads = Join-Path $externDir '_downloads'
    New-Item -ItemType Directory -Path $downloads -Force | Out-Null
    $archive = Join-Path $downloads ([IO.Path]::GetFileName($BOOST_URL))
    if (-not ((Test-Path $archive) -and ((Get-FileHash -Algorithm SHA256 $archive).Hash -ieq $BOOST_SHA256))) {
        Invoke-WebRequest -Uri $BOOST_URL -OutFile $archive -UseBasicParsing
        if ((Get-FileHash -Algorithm SHA256 $archive).Hash -ine $BOOST_SHA256) {
            Remove-Item -Force $archive
            throw 'Boost download failed SHA-256 verification.'
        }
    }
    $staging = Join-Path $externDir '_staging_Boost'
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    Invoke-Checked 'Extracting Boost' { & $tarExe -xf $archive -C $staging "boost-$BOOST_VERSION/boost" }
    if (Test-Path $boostDir) { Remove-Item -Recurse -Force $boostDir }
    Move-Item -LiteralPath (Join-Path $staging "boost-$BOOST_VERSION") -Destination $boostDir
    Set-Content -Path $boostMarker -Value $BOOST_VERSION -Encoding ASCII
    Remove-Item -Recurse -Force $staging
}

# ------------------------------------------------------------
# Build folder and ROMs (packed into cannonball.data at link time)
# ------------------------------------------------------------

$buildDir = Join-Path $SCRIPT_DIR $BuildFolder
if ($Clean -and (Test-Path $buildDir)) {
    Write-Host "Cleaning $buildDir"
    Remove-Item -Recurse -Force $buildDir
}
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null

$roms = @(Get-ChildItem -Path (Join-Path $SCRIPT_DIR 'roms') -File -ErrorAction SilentlyContinue |
          Where-Object { $_.Name -ne 'roms.txt' })
if (-not $roms) {
    Write-Warning 'No ROMs in .\roms. The web version embeds them, so add the OutRun Revision B ROMs (see roms\roms.txt) and run again.'
    Finish-Script 1
}
$romDest = Join-Path $buildDir 'roms'
if (Test-Path $romDest) { Remove-Item -Recurse -Force $romDest }
New-Item -ItemType Directory -Path $romDest -Force | Out-Null
foreach ($f in $roms) { Copy-Item -Force $f.FullName $romDest }
Write-Host "Embedding $($roms.Count) ROM file(s)"

# ------------------------------------------------------------
# Configure and build
# ------------------------------------------------------------

Write-Section 'Configuring'

Invoke-Checked 'CMake configuration' {
    & $emcmake $cmakeExe `
        -S (Join-Path $SCRIPT_DIR 'cmake') `
        -B $buildDir `
        -G Ninja `
        -Wno-dev `
        "-DCMAKE_MAKE_PROGRAM=$(ConvertTo-CMakePath $ninjaExe)" `
        "-DCMAKE_BUILD_TYPE=$BuildType" `
        '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
        '-DTARGET=emscripten.cmake' `
        "-DCANNONBALL_BOOST_DIR=$(ConvertTo-CMakePath $boostDir)"
}

Write-Section 'Building (the first build also downloads and builds SDL2 for the web)'

# Fetch and build Emscripten's SDL2 port first, on its own: otherwise every compile job
# starts fetching it at once and they trip over each other.
$embuilder = @('embuilder.exe', 'embuilder.bat') |
    ForEach-Object { Join-Path $emsdkDir "upstream\emscripten\$_" } |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if ($embuilder) { Invoke-Checked 'embuilder (SDL2)' { & $embuilder build sdl2 } }

# The ROMs are only read at link time: relink if they changed.
Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $buildDir 'cannonball.js')
Invoke-Checked 'Ninja build' { & $ninjaExe -C $buildDir }

# ------------------------------------------------------------
# Site folder: the launcher page plus the build output
# ------------------------------------------------------------

$site = Join-Path $buildDir 'site'
if (Test-Path $site) { Remove-Item -Recurse -Force $site }
New-Item -ItemType Directory -Path $site -Force | Out-Null
Copy-Item -Force (Join-Path $SCRIPT_DIR 'web\index.html') $site
foreach ($f in 'cannonball.js', 'cannonball.wasm', 'cannonball.data') {
    $src = Join-Path $buildDir $f
    if (-not (Test-Path $src)) { throw "Build finished but $src was not found." }
    Copy-Item -Force $src $site
}

Write-Section 'BUILD COMPLETE'
Get-ChildItem $site | ForEach-Object { Write-Host ('  {0,-18} {1,10:N0} bytes' -f $_.Name, $_.Length) }
Write-Host
Write-Host "Web site folder: $site"
Write-Host 'Serve it from a web server (opening index.html from disk does not work), e.g. to test locally:'
Write-Host "  python -m http.server 8000 --directory `"$site`"     then open http://localhost:8000/"

# ------------------------------------------------------------
# Deploy (-Deploy user@host)
# ------------------------------------------------------------

if ($Deploy) {
    Write-Section "Deploying to ${Deploy}:$DeployPath"
    $sshExe = Find-Tool 'ssh' @("$env:SystemRoot\System32\OpenSSH\ssh.exe")
    $scpExe = Find-Tool 'scp' @("$env:SystemRoot\System32\OpenSSH\scp.exe")
    if (-not $sshExe -or -not $scpExe) { throw 'ssh / scp not found (Windows OpenSSH client).' }

    $files = Get-ChildItem $site | ForEach-Object { $_.FullName }

    # If you own the folder (e.g. once: sudo install -d -o $USER -g $USER /var/www/html/cannonball),
    # copy straight in. Otherwise copy to your home folder and install with sudo.
    & $sshExe $Deploy "test -d '$DeployPath' && test -w '$DeployPath'"
    if ($LASTEXITCODE -eq 0) {
        Invoke-Checked 'scp' { & $scpExe -q @files "${Deploy}:$DeployPath/" }
        Invoke-Checked 'ssh (permissions)' { & $sshExe $Deploy "chmod 644 '$DeployPath'/*" }
    }
    else {
        $stagingRemote = 'cannonball-web-upload'
        Invoke-Checked 'ssh (prepare)' { & $sshExe $Deploy "rm -rf ~/$stagingRemote && mkdir -p ~/$stagingRemote" }
        Invoke-Checked 'scp' { & $scpExe -q @files "${Deploy}:$stagingRemote/" }
        # -t so sudo can ask for the password.
        Invoke-Checked 'ssh (install)' {
            & $sshExe -t $Deploy "sudo mkdir -p '$DeployPath' && sudo cp ~/$stagingRemote/* '$DeployPath/' && sudo chmod 755 '$DeployPath' && sudo chmod 644 '$DeployPath'/* && rm -rf ~/$stagingRemote"
        }
    }
    $hostName = ($Deploy -split '@')[-1]
    Write-Host
    Write-Host 'Deployed. If the server is nginx with its default site, open:'
    Write-Host "  http://$hostName/$(Split-Path $DeployPath -Leaf)/"
}

Finish-Script 0
