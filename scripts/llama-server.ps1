# Starts llama.cpp's server with N parallel slots sharing one copy of the weights.
param(
    [Parameter(Mandatory = $true)][string]$Model,
    [int]$Slots = 16,
    [int]$CtxPerSlot = 2048,
    [int]$Port = 8090,
    [string]$Exe = "$PSScriptRoot\..\third_party\llama.cpp\llama-server.exe"
)
if (-not (Test-Path $Exe)) { throw "llama-server not found at $Exe (see docs/adr/0003-inference-backend.md)" }
# A single KV buffer for all slots is the only server setting that raised decisions/s with more slots
# (docs/reports/inference-benchmark.md, PEND-002).
& $Exe -m $Model --host 127.0.0.1 --port $Port -np $Slots -c ($Slots * $CtxPerSlot) -ngl 999 -fa on --cont-batching --metrics --kv-unified
