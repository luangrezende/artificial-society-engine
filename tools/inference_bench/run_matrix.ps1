# Benchmarks each GGUF under llama-server at several slot counts and writes one JSON per (model, slots).
# Starts and stops only the llama-server it launches.
param(
    [string[]]$Models = (Get-ChildItem "$PSScriptRoot\..\..\models\*.gguf" | ForEach-Object FullName),
    [int[]]$Slots = @(4, 16),
    [int]$Requests = 96,
    [int]$Port = 8091,
    [string]$Out = "$PSScriptRoot\..\..\docs\reports\data\matrix"
)
# Native tools write to stderr; failures are detected through exit codes and explicit checks instead.
$ErrorActionPreference = "Continue"
$exe = "$PSScriptRoot\..\..\third_party\llama.cpp\llama-server.exe"
if (-not (Test-Path $exe)) { throw "llama-server not found at $exe" }
New-Item -ItemType Directory -Force $Out | Out-Null
$bench = "$PSScriptRoot\bench.py"
$build = (cmd /c "`"$exe`" --version 2>&1" | Select-Object -First 1) -as [string]

foreach ($m in $Models) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    foreach ($np in $Slots) {
        $log = Join-Path $Out "$name-np$np.server.log"
        $baseline = (nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits) -as [int]
        $serverArgs = @("-m", $m, "--host", "127.0.0.1", "--port", $Port, "-np", $np, "-c", ($np * 2048), "-ngl", "999",
                  "-fa", "on", "--cont-batching", "--no-webui")
        $p = Start-Process -FilePath $exe -ArgumentList $serverArgs -PassThru -WindowStyle Hidden -RedirectStandardError $log
        try {
            $ready = $false
            for ($i = 0; $i -lt 240 -and -not $ready; $i++) {
                Start-Sleep -Milliseconds 500
                try { $ready = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$Port/health" -TimeoutSec 2).StatusCode -eq 200 } catch { }
                if ($p.HasExited) { throw "llama-server exited while loading $name (see $log)" }
            }
            if (-not $ready) { throw "llama-server did not become ready for $name" }
            $vram = (nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits) -as [int]
            $json = Join-Path $Out "$name-np$np.json"
            python -I $bench --backend llama-server --url "http://127.0.0.1:$Port" --model $name `
                --requests $Requests --concurrency $np --out $json | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "bench failed for $name np=$np" }
            $r = Get-Content $json -Raw | ConvertFrom-Json
            $r | Add-Member -NotePropertyName device_vram_used_mb_before_load -NotePropertyValue $baseline
            $r | Add-Member -NotePropertyName device_vram_used_mb_after_load -NotePropertyValue $vram
            $r | Add-Member -NotePropertyName server_build -NotePropertyValue $build
            $r | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 $json
            "{0,-28} np={1,-3} valid={2,-5} coherent={7,-5} infeasible={8,-5} dec/s={3,-6} p50={4,-6} p95={5,-6} vram={6}MB" -f $name, $np, $r.valid_rate,
                $r.decisions_per_s, $r.latency_ms.p50, $r.latency_ms.p95, $vram, $r.pressing_need.coherent_rate, $r.pressing_need.infeasible_rate
        } finally {
            if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
            $p.WaitForExit()
        }
    }
}
