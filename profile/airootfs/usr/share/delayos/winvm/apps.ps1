# Delay Engine Windows VM: the programs of the Start menu (name, .exe, 32 px icon as PNG) as tab-separated lines on
# COM1 between DELAYOS-APPS-BEGIN and -END. DelayOS turns the last list into Start menu entries (delay-winvm sync).
# Windows' own tools (under C:\Windows) and uninstallers are left out.
$ErrorActionPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.Drawing
$sh = New-Object -ComObject WScript.Shell
$roots = @("$env:ProgramData\Microsoft\Windows\Start Menu\Programs")
Get-ChildItem 'C:\Users' -Directory | ForEach-Object { $roots += "$($_.FullName)\AppData\Roaming\Microsoft\Windows\Start Menu\Programs" }
$seen = @{}
$sb = New-Object System.Text.StringBuilder
[void]$sb.Append("DELAYOS-APPS-BEGIN`n")
foreach ($r in $roots) {
  Get-ChildItem -LiteralPath $r -Recurse -Filter *.lnk | ForEach-Object {
    $t = $sh.CreateShortcut($_.FullName).TargetPath
    if (-not $t -or $t -notmatch '\.exe$' -or -not (Test-Path -LiteralPath $t)) { return }
    if ($t -like "$env:windir\*" -or $_.BaseName -match 'uninstall|제거|readme') { return }
    $k = $t.ToLower(); if ($seen[$k]) { return }; $seen[$k] = 1
    $png = ''
    $ico = [System.Drawing.Icon]::ExtractAssociatedIcon($t)
    if ($ico) { $ms = New-Object System.IO.MemoryStream; $ico.ToBitmap().Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $png = [Convert]::ToBase64String($ms.ToArray()) }
    [void]$sb.Append("APP`t$($_.BaseName -replace "`t",' ')`t$t`t$png`n")
  }
}
[void]$sb.Append("DELAYOS-APPS-END`n")
$p = New-Object System.IO.Ports.SerialPort 'COM1', 115200
$p.Encoding = [System.Text.Encoding]::UTF8
$p.Open(); $p.Write($sb.ToString()); $p.Close()
