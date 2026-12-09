# Same jobs, same grammar, same samplers: llama-server (--kv-unified) against native_bench, serial and parallel
# sampling. Results in docs\reports\data\pend004\.
param(
    [string[]]$Models = @("Qwen3.5-0.8B-Q4_K_M", "Qwen3.5-4B-Q4_K_M", "gemma-4-E2B-it-Q4_K_M"),
    [int[]]$Slots = @(16),
    [int]$Port = 8093
)
$ErrorActionPreference = "Continue"
$root = Resolve-Path "$PSScriptRoot\..\..\.."
$ll = "$root\third_party\llama.cpp"
$out = "$root\docs\reports\data\pend004"
$exe = "$root\build\native-bench\native_bench.exe"
New-Item -ItemType Directory -Force $out | Out-Null
$py = "$PSScriptRoot\compare.py"

foreach ($name in $Models) {
    $model = "$root\models\$name.gguf"
    foreach ($np in $Slots) {
        $jobs = "$out\$name-jobs.jsonl"
        $srvArgs = @("-m", $model, "--host", "127.0.0.1", "--port", $Port, "-np", $np, "-c", ($np * 2048), "-ngl", "999", "-fa", "on", "--cont-batching", "--no-webui", "--kv-unified")
        $p = Start-Process -FilePath "$ll\llama-server.exe" -ArgumentList $srvArgs -PassThru -WindowStyle Hidden -RedirectStandardError "$out\$name-np$np.server.log"
        try {
            $ready = $false
            for ($i = 0; $i -lt 240 -and -not $ready; $i++) {
                Start-Sleep -Milliseconds 500
                try { $ready = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:$Port/health" -TimeoutSec 2).StatusCode -eq 200 } catch { }
            }
            if (-not $ready) { Write-Host "!! $name server not ready"; continue }
            if (-not (Test-Path "$jobs.bin")) { python -I $py prep --url "http://127.0.0.1:$Port" --jobs $jobs }
            python -I $py server --url "http://127.0.0.1:$Port" --jobs $jobs --concurrency $np --out "$out\$name-np$np-server.json" --label "server kv-unified" | Out-Null
        } finally {
            if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
            $p.WaitForExit()
        }
        Push-Location $ll
        foreach ($mode in @(@(0, 0), @(1, 0), @(1, 1))) {
            $tag = "native-par$($mode[0])-topk$($mode[1])"
            $raw = "$out\$name-np$np-$tag.raw.json"
            & $exe $model "$jobs.bin" $np $raw $mode[0] $mode[1]
            python -I $py score --jobs $jobs --native $raw --out "$out\$name-np$np-$tag.json" --label "native parallel_sampling=$($mode[0]) grammar_on_top_k=$($mode[1])" | Out-Null
        }
        Pop-Location
        foreach ($f in @("server", "native-par0-topk0", "native-par1-topk0", "native-par1-topk1")) {
            $r = Get-Content "$out\$name-np$np-$f.json" -Raw | ConvertFrom-Json
            "{0,-22} np={1,-3} {2,-18} valid={3} dec/s={4} gen_tok/s={5} prompt_tok/s={6}" -f $name, $np, $f, $r.valid_rate, $r.decisions_per_s, $r.aggregate_gen_tok_s, $r.aggregate_prompt_tok_s
        }
    }
}
