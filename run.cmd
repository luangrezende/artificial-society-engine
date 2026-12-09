@echo off
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1 -Preset msvc-release
if errorlevel 1 echo Build failed - opening the previous build.
if /i "%~1"=="--repl" goto repl
if not exist build\msvc-release\apps\viewer\ase-viewer.exe (
  echo No viewer build yet. Fix the build above, a running ase.exe locks it, or run scripts\setup.ps1.
  exit /b 1
)
start "" build\msvc-release\apps\viewer\ase-viewer.exe --config config\default.json %*
exit /b 0
:repl
if not exist build\msvc-release\apps\ase\ase.exe (
  echo No build exists. Run scripts\setup.ps1.
  exit /b 1
)
shift
build\msvc-release\apps\ase\ase.exe repl --config config\default.json %1 %2 %3 %4 %5 %6 %7 %8 %9
