# The v0.1 validation suite: experiments 01–10 over three seeds plus the 1,000-agent run.
# One simulated day per run (two for the memory experiments, which need a nightly consolidation) keeps the whole
# suite near three hours on one RTX 4090; pass -Days to override everything.
param([int]$Days = 0)
$run = "$PSScriptRoot\run_experiments.ps1"
$seeds = @(1, 2, 3)
function Get-Days([int]$default) { if ($Days -gt 0) { $Days } else { $default } }
& $run -Seeds $seeds -Filter "0[12]-*" -Days (Get-Days 1)
& $run -Seeds $seeds -Filter "0[34]-*" -Days (Get-Days 2)
& $run -Seeds $seeds -Filter "0[5-9]*" -Days (Get-Days 1)
& $run -Seeds $seeds -Filter "10-*" -Days (Get-Days 1)
& $run -Seeds @(1) -Filter "the-thousand" -Days (Get-Days 1)
Write-Host "== suite finished $(Get-Date -Format s)"
