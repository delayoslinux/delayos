# Build the ISO from Windows in Arch Linux on WSL2.
#   powershell -ExecutionPolicy Bypass -File .\build-windows.ps1 -Unsigned -Flavor ko
[CmdletBinding()]
param(
    [ValidateSet('global', 'ko')][string]$Flavor = 'global',
    [switch]$Unsigned
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot

function Invoke-DelayBuildWsl {
    param([string[]]$Arguments)
    & wsl.exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "WSL failed with exit code $LASTEXITCODE. No new ISO was confirmed."
    }
}

$distros = (Invoke-DelayBuildWsl -Arguments @('--list', '--quiet')) -replace "`0", '' |
    ForEach-Object { $_.Trim() }
if ($distros -notcontains 'archlinux') {
    Write-Host '==> Installing Arch Linux for WSL (one time)...'
    Invoke-DelayBuildWsl -Arguments @('--install', 'archlinux', '--no-launch')
}

$arch = @('-d', 'archlinux', '-u', 'root', '--exec')
$src = (Invoke-DelayBuildWsl -Arguments ($arch + @('/usr/bin/wslpath', '-a', $here))).Trim()
if (-not $src.StartsWith('/')) { throw 'Could not resolve the source directory in WSL.' }

$buildArgs = @('/usr/bin/bash', "$src/tools/build-wsl.sh", $src, '--flavor', $Flavor.ToLowerInvariant())
if ($Unsigned) { $buildArgs += '--unsigned' }
Invoke-DelayBuildWsl -Arguments ($arch + $buildArgs)
Write-Host "==> Verified the new ISO and checksum in $(Join-Path $here 'out')"
