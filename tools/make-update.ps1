# Writes update\update.txt and its signature for a release: what plugin\Src\Updater.h reads from the
# main branch. Push it only once the release v<version> has these files as assets.
#   tools\make-update.ps1 -Files <folder with HitmanCoop.dll and .sym> -Notes <text file> [-Base <url>] [-Out <folder>]
param([Parameter(Mandatory)][string]$Files, [Parameter(Mandatory)][string]$Notes, [string]$Base = "",
    [string]$Out = (Join-Path $PSScriptRoot "..\update"))

$ErrorActionPreference = "Stop"
$Text = Get-Content (Join-Path $PSScriptRoot "..\plugin\Src\CoopText.h") -Raw
$Version = [regex]::Match($Text, 'c_ModVersion = "([^"]+)"').Groups[1].Value
if (-not $Version) { throw "No c_ModVersion in plugin\Src\CoopText.h." }
$Dll = Join-Path $Files "HitmanCoop.dll"
if (-not [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($Dll)).Contains($Version)) { throw "$Dll isn't version $Version." }
if (-not $Base) { $Base = "https://github.com/skbenni/Co_op-for-HITMAN/releases/download/v$Version/" }

$Lines = @("version $Version", "base $Base")
foreach ($Name in "HitmanCoop.dll", "HitmanCoop.sym") {
    $File = Get-Item (Join-Path $Files $Name)
    $Lines += "file mods/$Name $($File.Length) $((Get-FileHash $File -Algorithm SHA256).Hash.ToLower())"
}
$Lines += "notes"
$Lines += (Get-Content $Notes -Raw).Trim() -replace "`r", ""

New-Item -ItemType Directory -Force $Out | Out-Null
$Manifest = Join-Path (Resolve-Path $Out).Path "update.txt"
[IO.File]::WriteAllText($Manifest, ($Lines -join "`n") + "`n", (New-Object Text.UTF8Encoding $false))
& (Join-Path $PSScriptRoot "update-key.ps1") -Sign $Manifest
& (Join-Path $PSScriptRoot "update-key.ps1") -Verify $Manifest
