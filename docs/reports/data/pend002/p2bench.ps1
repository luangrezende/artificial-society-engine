# PEND-002/004: llama-server sampler/KV/batch settings vs the native batched decoder, same models and prompts.
$ErrorActionPreference = "Continue"
$root = "C:\Users\Administrator\Desktop\personal-ecosystem\artificial-society-engine"
Set-Location $root
$Out = "$root\docs\reports\data\pend002"
New-Item -ItemType Directory -Force $Out | Out-Null
$ll = "$root\third_party\llama.cpp"
$models = @("$root\models\Qwen3.5-0.8B-Q4_K_M.gguf", "$root\models\Qwen3.5-4B-Q4_K_M.gguf")
foreach ($m in $models) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    Write-Host "== batched-bench $name $(Get-Date -Format s)"
    & "$ll\llama-batched-bench.exe" -m $m -c 32768 -ngl 999 -fa on -npp 320 -ntg 64 -npl "1,4,8,16" --output-format jsonl 2> "$Out\$name-batched.log" | Out-File -Encoding utf8 "$Out\$name-batched.jsonl"
}
$variants = [ordered]@{
    "default"  = @()
    "topk1"    = @("--top-k", "1")
    "samplers" = @("--samplers", "top_k;temperature")
    "kvu"      = @("--kv-unified")
    "ub2048"   = @("-ub", "2048", "-b", "4096")
}
$port = 8093
foreach ($m in $models) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    foreach ($np in @(4, 16)) {
        foreach ($v in $variants.Keys) {
            $log = "$Out\$name-np$np-$v.server.log"
            $args0 = @("-m", $m, "--host", "127.0.0.1", "--port", $port, "-np", $np, "-c", ($np * 2048), "-ngl", "999", "-fa", "on", "--cont-batching", "--no-webui") + $variants[$v]
            $p = Start-Process -FilePath "$ll\llama-server.exe" -ArgumentList $args0 -PassThru -WindowStyle Hidden -RedirectStandardError $log
            try {
                $ready = $false
                for ($i = 0; $i -lt 240 -and -not $ready; $i++) {
                    Start-Sleep -Milliseconds 500
                    try { $ready = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$port/health" -TimeoutSec 2).StatusCode -eq 200 } catch { }
                    if ($p.HasExited) { break }
                }
                if (-not $ready) { Write-Host "!! $name np=$np $v not ready"; continue }
                $json = "$Out\$name-np$np-$v.json"
                python -I "$root\tools\inference_bench\bench.py" --backend llama-server --url "http://127.0.0.1:$port" --model $name --requests 96 --concurrency $np --out $json | Out-Null
                $r = Get-Content $json -Raw | ConvertFrom-Json
                "{0,-22} np={1,-3} {2,-9} valid={3} dec/s={4} p50={5}" -f $name, $np, $v, $r.valid_rate, $r.decisions_per_s, $r.latency_ms.p50
            } finally {
                if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
                $p.WaitForExit()
            }
        }
    }
}
Write-Host "== p2bench done $(Get-Date -Format s)"
