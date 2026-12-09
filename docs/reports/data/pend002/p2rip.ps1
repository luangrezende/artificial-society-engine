# PEND-002: sample CPU stacks of llama-server under decision load, attribute samples to modules.
param([string]$Model = "Qwen3.5-0.8B-Q4_K_M", [int]$Np = 16, [string]$Tag = "default", [string[]]$Extra = @())
$ErrorActionPreference = "Continue"
$root = "C:\Users\Administrator\Desktop\personal-ecosystem\artificial-society-engine"
$ll = "$root\third_party\llama.cpp"
$work = "C:\Users\ADMINI~1\AppData\Local\Temp\claude\s\860641359504\scratchpad\wpr"
New-Item -ItemType Directory -Force $work | Out-Null
$port = 8093
$args0 = @("-m", "$root\models\$Model.gguf", "--host", "127.0.0.1", "--port", $port, "-np", $Np, "-c", ($Np * 2048), "-ngl", "999", "-fa", "on", "--cont-batching", "--no-webui") + $Extra
$p = Start-Process -FilePath "$ll\llama-server.exe" -ArgumentList $args0 -PassThru -WindowStyle Hidden -RedirectStandardError "$work\$Tag.server.log"
try {
    $ready = $false
    for ($i = 0; $i -lt 240 -and -not $ready; $i++) {
        Start-Sleep -Milliseconds 500
        try { $ready = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$port/health" -TimeoutSec 2).StatusCode -eq 200 } catch { }
    }
    if (-not $ready) { Write-Host "!! not ready"; return }
    $b = Start-Process -FilePath "python" -ArgumentList @("-I", "$root\tools\inference_bench\bench.py", "--backend", "llama-server", "--url", "http://127.0.0.1:$port", "--model", $Model, "--requests", "96", "--concurrency", $Np, "--out", "$work\$Tag.json") -PassThru -WindowStyle Hidden
    Start-Sleep -Seconds 10
    python -I "C:\Users\ADMINI~1\AppData\Local\Temp\claude\s\860641359504\scratchpad\ripsample.py" $p.Id 15 "$work\$Tag.rip.json"
    "server pid $($p.Id)"
    $b.WaitForExit()
} finally {
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    $p.WaitForExit()
}
