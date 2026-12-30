#Requires -Version 5.1
<#
.SYNOPSIS
    CannonBall - build for one platform on Windows. Run through build.bat.

.DESCRIPTION
    build.bat [target] [options]

    Targets:
      windows      cannonball.exe for Windows (zig-setup.ps1)
      linux        Linux PC, x86_64 (zig-linux.ps1 -Arch x86_64)
      raspberrypi  Raspberry Pi 4 / 5, 64-bit Raspberry Pi OS (zig-linux.ps1 -Arch arm64)
      android64    Android APK for 64-bit phones and tablets, arm64-v8a
                   (mobile\android\Setup-AndroidEnv.ps1)
      firestick    Android APK for Fire TV Sticks, armeabi-v7a (32-bit Fire OS)
      web          WebAssembly, for web browsers (web-build.ps1)

    Without a target, the one named in the BUILD_TARGET file is built: each
    platform branch (Windows_Build, Linux_Build, ...) sets its own. Any other
    options are passed to the script that does the build, e.g.
      build.bat -Clean                  (windows, linux, raspberrypi, web)
      build.bat raspberrypi -Deb        (also make a .deb package)
      build.bat android64 -InstallMissing
#>

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$targets = 'windows', 'linux', 'raspberrypi', 'android64', 'firestick', 'web'

$rest = @($args)
$target = $null
if ($rest.Count -gt 0 -and $targets -contains $rest[0].ToLower()) {
    $target = $rest[0].ToLower()
    $rest = @($rest | Select-Object -Skip 1)
}
elseif ($rest.Count -gt 0 -and $rest[0] -match '^(-h|-help|--help|/\?|-\?)$') {
    Get-Help $PSCommandPath -Detailed | Out-String | Write-Host
    exit 0
}
if (-not $target) {
    $file = Join-Path $root 'BUILD_TARGET'
    if (Test-Path $file) { $target = (Get-Content $file -Raw).Trim().ToLower() }
}
if (-not $target -or $targets -notcontains $target) {
    Write-Host "Usage: build.bat <target> [options]"
    Write-Host "Targets: $($targets -join ', ')"
    Write-Host '(On a platform branch, BUILD_TARGET names the default target.)'
    exit 1
}

function Has-Option([string]$Name) { return [bool]($rest | Where-Object { $_ -ieq $Name }) }

# Run a PowerShell script as its own process, so its options are parsed as on the command line.
function Invoke-Script([string]$Script, [string[]]$Arguments) {
    Write-Host ">> $Script $($Arguments -join ' ')"
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root $Script) @Arguments
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

# Zig, CMake and Ninja (zig-setup.ps1 installs any that are missing, asking for
# Administrator rights only then), for the builds that use them but not the Windows build.
function Install-Tools { Invoke-Script 'zig-setup.ps1' @('-ToolsOnly', '-NoPause') }

function Invoke-Android([string]$Abis, [string]$Name) {
    # Read by mobile/android/app/build.gradle (Gradle project property cannonballAbis).
    $env:ORG_GRADLE_PROJECT_cannonballAbis = $Abis
    $a = @($rest)
    if (-not (Has-Option '-ApkName'))   { $a += @('-ApkName', $Name) }
    if (-not (Has-Option '-NoRefresh')) { $a += '-NoRefresh' }
    Write-Host "Android ABIs: $Abis"
    Invoke-Script 'mobile\android\Setup-AndroidEnv.ps1' $a
}

Write-Host "CannonBall: building target '$target'"
switch ($target) {
    'windows'     { Invoke-Script 'zig-setup.ps1' $rest }
    'linux'       { Install-Tools; Invoke-Script 'zig-linux.ps1' (@('-Arch', 'x86_64') + $rest) }
    'raspberrypi' {
        Install-Tools
        $a = @('-Arch', 'arm64')
        if (-not (Has-Option '-BuildFolder')) { $a += @('-BuildFolder', 'build-raspberrypi') }
        Invoke-Script 'zig-linux.ps1' ($a + $rest)
    }
    'android64'   { Invoke-Android 'arm64-v8a'   'Cannonball-Android64' }
    'firestick'   { Invoke-Android 'armeabi-v7a' 'Cannonball-FireTV' }
    'web'         { Install-Tools; Invoke-Script 'web-build.ps1' $rest }
}
exit 0
