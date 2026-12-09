# PEND-002 control: a non-recurrent model (Gemma-4-E2B, attention only) on the same server settings and natively.
$ErrorActionPreference = "Continue"
$root = "C:\Users\Administrator\Desktop\personal-ecosystem\artificial-society-engine"
Set-Location $root
$Out = "$root\docs\reports\data\pend002"
$ll = "$root\third_party\llama.cpp"
$models = @("$root\models\gemma-4-E2B-it-Q4_K_M.gguf")
foreach ($m in $models) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    Write-Host "== batched-bench $name $(Get-Date -Format s)"
    & "$ll\llama-batched-bench.exe" -m $m -c 32768 -ngl 999 -fa on -npp 320 -ntg 64 -npl "1,4,8,16" --output-format jsonl 2> "$Out\$name-batched.log" | Out-File -Encoding utf8 "$Out\$name-batched.jsonl"
}
$variants = [ordered]@{
    "default"  = @{ srv = @(); bench = @() }
    "noschema" = @{ srv = @(); bench = @("--no-schema") }
    "kvu"      = @{ srv = @("--kv-unified"); bench = @() }
}
$port = 8093
foreach ($m in $models) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    foreach ($np in @(4, 16)) {
        foreach ($v in $variants.Keys) {
            $log = "$Out\$name-np$np-$v.server.log"
            $args0 = @("-m", $m, "--host", "127.0.0.1", "--port", $port, "-np", $np, "-c", ($np * 2048), "-ngl", "999", "-fa", "on", "--cont-batching", "--no-webui") + $variants[$v].srv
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
                $bargs = @("-I", "$root\tools\inference_bench\bench.py", "--backend", "llama-server", "--url", "http://127.0.0.1:$port", "--model", $name, "--requests", "96", "--concurrency", $np, "--out", $json) + $variants[$v].bench
                $b = Start-Process -FilePath "python" -ArgumentList $bargs -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Out\$name-np$np-$v.bench.out"
                Start-Sleep -Seconds 12
                $p.Refresh()
                $t0 = @{}; foreach ($th in $p.Threads) { $t0[$th.Id] = $th.TotalProcessorTime.TotalMilliseconds }
                $c0 = $p.TotalProcessorTime.TotalMilliseconds
                Start-Sleep -Seconds 10
                $p.Refresh()
                $c1 = $p.TotalProcessorTime.TotalMilliseconds
                $top = ($p.Threads | ForEach-Object { $_.TotalProcessorTime.TotalMilliseconds - $t0[$_.Id] } | Measure-Object -Maximum).Maximum
                $b.WaitForExit()
                $r = Get-Content $json -Raw | ConvertFrom-Json
                $line = "{0,-22} np={1,-3} {2,-13} valid={3} dec/s={4} gen_tok/s={5} p50={6} busiest_thread={7:P0} process_cores={8:N2}" -f $name, $np, $v, $r.valid_rate, $r.decisions_per_s, $r.aggregate_gen_tok_s, $r.latency_ms.p50, ($top / 10000), (($c1 - $c0) / 10000)
                $line
                Add-Content -Encoding utf8 "$Out\extra-summary.txt" $line
            } finally {
                if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
                $p.WaitForExit()
            }
        }
    }
}
Write-Host "== p2gemma done $(Get-Date -Format s)"
