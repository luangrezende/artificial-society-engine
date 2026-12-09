# Runs experiment configs over several seeds; results land in <RunsDir>/<experiment>/seed-<n>.
# A seed whose summary.json exists is skipped, so an interrupted suite can be resumed by running it again.
param(
    [int[]]$Seeds = @(1, 2, 3),
    [string]$Filter = "*",
    [int]$Days = 0,
    [string]$RunsDir = "runs",
    [string]$Mode = "",
    [string]$Exe = "$PSScriptRoot\..\build\msvc-release\apps\ase\ase.exe"
)
# ase reports progress on stdout and failures through its exit code.
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
$configs = Get-ChildItem "$root\experiments\*.json" | Where-Object { $_.BaseName -like $Filter } | Sort-Object Name
if (-not $configs) { Write-Warning "no experiment matches '$Filter'"; exit 1 }
Push-Location $root
try {
    foreach ($cfg in $configs) {
        foreach ($seed in $Seeds) {
            $out = "$RunsDir/$($cfg.BaseName)/seed-$seed"
            if (Test-Path "$out/summary.json") { Write-Host "== $($cfg.BaseName) seed $seed already done"; continue }
            $extra = @()
            if ($Days -gt 0) { $extra += @("--days", $Days) }
            if ($Mode) { $extra += @("--mode", $Mode) }
            Write-Host "== $($cfg.BaseName) seed $seed $(Get-Date -Format s)"
            & $Exe run --config $cfg.FullName --seed $seed --out $out --quiet @extra
            if ($LASTEXITCODE -ne 0) { Write-Warning "$($cfg.BaseName) seed $seed exited with $LASTEXITCODE" }
        }
    }
} finally {
    Pop-Location
}
