param(
    [string]$Preset = "msvc-release",
    [switch]$Test
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

# Load the MSVC x64 environment (cl, link, Windows SDK) plus the CMake/Ninja bundled with Visual Studio.
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw "Visual Studio Installer not found. See README > Requirements." }
    $vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "MSVC C++ toolset not installed. Run scripts\setup.ps1 for the exact component list." }
    $vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
    cmd /c "`"$vcvars`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process") }
    }
    $bundled = Join-Path $vs "Common7\IDE\CommonExtensions\Microsoft\CMake"
    if (Test-Path $bundled) { $env:PATH = "$bundled\CMake\bin;$bundled\Ninja;$env:PATH" }
}
foreach ($tool in "cl", "cmake", "ninja") {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool not found after loading the MSVC environment." }
}

Push-Location $root
# Native tools write progress to stderr; under "Stop" Windows PowerShell would abort on the first line.
$ErrorActionPreference = "Continue"
try {
    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "configure failed" }
    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
    if ($Test) {
        ctest --preset $Preset --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw "tests failed" }
    }
} finally {
    Pop-Location
}
