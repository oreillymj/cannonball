@echo off
rem CannonBall - build on Windows.  build.bat [target] [options]
rem Targets: windows, linux, raspberrypi, android64, firestick, web.
rem Without a target, builds the one named in BUILD_TARGET (set by each platform branch).
rem See tools\build.ps1 for details, or run: build.bat -help
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\build.ps1" %*
exit /b %ERRORLEVEL%
