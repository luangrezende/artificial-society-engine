# Checks the toolchain and inference prerequisites. Changes nothing on the machine.
$ok = $true
function Check($name, $cond, $hint) {
    if ($cond) { Write-Host "[ok]      $name" } else { Write-Host "[missing] $name -> $hint"; $script:ok = $false }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = if (Test-Path $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath } else { $null }
Check "Visual Studio C++ toolset (MSVC x64)" $vs "Visual Studio Installer > Modify > 'Desktop development with C++' (MSVC, Windows SDK, CMake tools)"
$sdk = Test-Path "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
Check "Windows 10/11 SDK" $sdk "included in the 'Desktop development with C++' workload"
if ($vs) {
    Check "CMake (bundled with VS)" (Test-Path "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe") "component Microsoft.VisualStudio.Component.VC.CMake.Project"
}
$nvml = Test-Path "$env:WINDIR\System32\nvml.dll"
Check "NVIDIA driver (NVML for VRAM metrics)" $nvml "install the NVIDIA driver"
try { $v = Invoke-RestMethod -TimeoutSec 3 http://127.0.0.1:11434/api/version; Write-Host "[ok]      Ollama $($v.version) at 127.0.0.1:11434" } catch { Write-Host "[info]    Ollama not reachable at 127.0.0.1:11434" }
try { Invoke-RestMethod -TimeoutSec 3 http://127.0.0.1:8090/health | Out-Null; Write-Host "[ok]      llama-server at 127.0.0.1:8090" } catch { Write-Host "[info]    llama-server not running at 127.0.0.1:8090 (scripts\llama-server.ps1)" }
if ($ok) { Write-Host "`nReady: run.cmd builds and opens the engine." } else { Write-Host "`nInstall the missing items, then run this script again."; exit 1 }
