# SPDX-License-Identifier: GPL-3.0-only
# Run in PowerShell 7 from the unpacked Windows folder. No elevation needed.
#Requires -Version 7.0
[CmdletBinding()]
param([ValidatePattern('^[a-zA-Z0-9._-]+$')][string] $Distro = 'archlinux',
      [ValidateSet('ko','en')][string] $Language = 'ko')

$ErrorActionPreference = 'Stop'
$wsl = Join-Path $env:SystemRoot 'System32\wsl.exe'
$wslg = Join-Path $env:ProgramFiles 'WSL\wslg.exe'
if (-not (Test-Path -LiteralPath $wslg -PathType Leaf)) { throw 'WSLg is required.' }
$app = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'DelayOS\Valorant'
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) 'DelayOS'
$gui = Join-Path $menu $(if ($Language -eq 'ko') {'DelayOS 게임.lnk'} else {'DelayOS Games.lnk'})
$play = Join-Path $menu $(if ($Language -eq 'ko') {'DelayOS 발로란트 바로 실행.lnk'} else {'DelayOS VALORANT.lnk'})
foreach ($path in @($app, $gui, $play)) {
    if (Test-Path -LiteralPath $path) { throw "Already exists. No files were changed. $path" }
}
$payload = 'delay-valorant','riot-host.exe','assets\delayos.ico','assets\delayos.png',
           'assets\orbit.png','assets\game.css'
foreach ($item in $payload) {
    if (-not (Test-Path -LiteralPath (Join-Path $PSScriptRoot $item) -PathType Leaf)) {
        throw "Missing $item"
    }
}
function ConvertTo-WslPath([string] $Path) {
    $value = & $wsl -d $Distro --exec /usr/bin/wslpath -a $Path
    if ($LASTEXITCODE -ne 0 -or -not $value -or -not $value.StartsWith('/mnt/')) {
        throw "No WSL path for $Path"
    }
    return $value
}
$binary = ConvertTo-WslPath (Join-Path $PSScriptRoot 'delay-valorant')
& $wsl -d $Distro --exec $binary --check
if ($LASTEXITCODE -ne 0) { throw "Riot preflight failed ($LASTEXITCODE)." }
New-Item -ItemType Directory -Path (Join-Path $app 'assets') -Force | Out-Null
foreach ($item in $payload) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $item) -Destination (Join-Path $app $item)
}
$binary = ConvertTo-WslPath (Join-Path $app 'delay-valorant')
& $wsl -d $Distro --exec $binary --check
if ($LASTEXITCODE -ne 0) { throw "Installed check failed ($LASTEXITCODE)." }
New-Item -ItemType Directory -Path $menu -Force | Out-Null
$shell = New-Object -ComObject WScript.Shell
$icon = Join-Path $app 'assets\delayos.ico'
$gameIcon = Join-Path $env:ProgramData 'Riot Games\Metadata\valorant.live\valorant.live.ico'
if (-not (Test-Path -LiteralPath $gameIcon)) { $gameIcon = $icon }
function New-DelayShortcut([string] $Path, [string] $Mode, [string] $Artwork) {
    $lnk = $shell.CreateShortcut($Path)
    $lnk.TargetPath = $wslg
    $lnk.WorkingDirectory = $app
    $lnk.Arguments = '-d ' + $Distro + ' -- /usr/bin/env LANGUAGE=' + $Language + ' "' + $binary + '" ' + $Mode
    $lnk.IconLocation = $Artwork + ',0'
    $lnk.Save()
    Write-Output $Path
}
New-DelayShortcut $gui "--$Language" $icon
New-DelayShortcut $play '--play' $gameIcon
