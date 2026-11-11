<#
.SYNOPSIS
    CannonBall - build in Docker (Windows; PowerShell counterpart of docker-build.sh).

.DESCRIPTION
    Builds with docker\Dockerfile, so nothing but Docker Desktop (with buildx) is
    needed on this machine. The results are written to .\dist:

      dist\linux\     cannonball (a Linux executable), config.xml, res\, roms\
                      (dist\linux\linux_amd64\ etc. when several platforms are built)
      dist\android\   Cannonball.apk

.PARAMETER Target
    linux (default), android or all.
.PARAMETER Platform
    Linux target platform(s), comma separated, e.g. linux/amd64,linux/arm64.
    Default: this machine's. Docker Desktop can build the other architectures.
.PARAMETER NoRoms
    Leave the ROMs in .\roms out of the output and the APK.
.PARAMETER ApkName
    APK file name without .apk (default: Cannonball).
.PARAMETER Output
    Output folder (default: dist).
.PARAMETER NoCache
    Rebuild every image layer.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File docker-build.ps1 android
.EXAMPLE
    .\docker-build.ps1 linux -Platform linux/amd64,linux/arm64
#>
param(
    [ValidateSet('linux', 'android', 'all')]
    [string]$Target = 'linux',
    [string]$Platform = '',
    [switch]$NoRoms,
    [string]$ApkName = 'Cannonball',
    [string]$Output = 'dist',
    [switch]$NoCache
)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

docker buildx version *> $null
if ($LASTEXITCODE -ne 0) {
    throw 'Docker with the buildx plugin is required (docker buildx version failed).'
}

function Invoke-DockerBuild([string]$Name, [string[]]$Extra) {
    $dest = Join-Path $Output $Name
    Write-Host ''
    Write-Host "=== Building $Name -> $dest ===" -ForegroundColor Cyan
    if (Test-Path -LiteralPath $dest) { Remove-Item -LiteralPath $dest -Recurse -Force }

    $buildArgs = @(
        'buildx', 'build',
        '-f', 'docker/Dockerfile',
        '--target', $Name,
        '--build-arg', "INCLUDE_ROMS=$(if ($NoRoms) { 0 } else { 1 })",
        '--build-arg', "APK_NAME=$ApkName",
        '--output', "type=local,dest=$dest"
    )
    if ($NoCache) { $buildArgs += '--no-cache' }
    if ($Extra)   { $buildArgs += $Extra }
    $buildArgs += '.'

    & docker @buildArgs
    if ($LASTEXITCODE -ne 0) { throw "docker buildx build --target $Name failed (exit code $LASTEXITCODE)" }

    Write-Host 'Output:'
    Get-ChildItem -LiteralPath $dest -Recurse -File -Depth 1 |
        Where-Object { $_.DirectoryName -notmatch '[\\/](res|roms)$' } |
        ForEach-Object { Write-Host "  $($_.FullName)" }
}

if ($Target -in 'linux', 'all') {
    if ($Platform) { Invoke-DockerBuild 'linux' @('--platform', $Platform) }
    else           { Invoke-DockerBuild 'linux' @() }
}
if ($Target -in 'android', 'all') {
    Invoke-DockerBuild 'android' @()
}
