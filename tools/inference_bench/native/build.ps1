# Builds native_bench against the prebuilt llama.cpp DLLs in third_party\llama.cpp (headers of the same build in
# third_party\llama-api). Import libraries are generated from the DLL exports; no CUDA toolkit is needed.
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\..\..\.."
$ll = "$root\third_party\llama.cpp"
$out = "$root\build\native-bench"
New-Item -ItemType Directory -Force $out | Out-Null
$env:PATH = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;$env:PATH"
$vs = vswhere.exe -latest -prerelease -products * -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2], "Process") } }
foreach ($dll in @("llama", "ggml", "ggml-base")) {
    $names = dumpbin /nologo /exports "$ll\$dll.dll" | ForEach-Object { if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') { $matches[1] } }
    Set-Content -Encoding ascii "$out\$dll.def" (@("LIBRARY $dll", "EXPORTS") + $names)
    lib /nologo /machine:x64 /def:"$out\$dll.def" /out:"$out\$dll.lib" | Out-Null
}
cl /nologo /std:c++latest /O2 /EHsc /MD /W4 /wd4996 /I "$root\third_party\llama-api" "$PSScriptRoot\native_bench.cpp" /Fo"$out\\" /Fe"$out\native_bench.exe" /link /LIBPATH:"$out" llama.lib ggml.lib ggml-base.lib
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "built $out\native_bench.exe (run it with third_party\llama.cpp on PATH)"
