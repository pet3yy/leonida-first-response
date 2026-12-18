# Copies the built .asi into a layer's mods folder. Layer folders differ (VODKA, VIctory, darner, larp...),
# so the target is always explicit or read from scripts/mods-folder.txt (one path per line, one per layer you test).
param([string]$Asi = "$PSScriptRoot\..\plugin\build\Release\LeonidaFR.asi", [string[]]$ModsFolder)
if (-not $ModsFolder -and (Test-Path "$PSScriptRoot\mods-folder.txt")) { $ModsFolder = Get-Content "$PSScriptRoot\mods-folder.txt" | Where-Object { $_ -and -not $_.StartsWith('#') } }
if (-not $ModsFolder) { throw "Pass -ModsFolder <path> or list paths in scripts/mods-folder.txt" }
if (-not (Test-Path $Asi)) { throw "Missing $Asi - build first" }
foreach ($m in $ModsFolder) { if (-not (Test-Path $m)) { Write-Warning "skip (not found): $m"; continue }; Copy-Item $Asi $m -Force; "deployed -> $m" }
