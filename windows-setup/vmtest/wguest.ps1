# Guest operations on the Windows test VM (VMware Tools, account "tester", password from vm-pass.txt
# next to the .vmx; never printed). Guest programs run with the full administrator token.
#   wguest.ps1 ps   -Cmd "Get-Disk"                 PowerShell in the guest, prints its output
#   wguest.ps1 put  -Src C:\host\file -Dst C:\guest\file
#   wguest.ps1 get  -Src C:\guest\file -Dst C:\host\file
#   wguest.ps1 gui  -Cmd "C:\DelayOS\DelayOS-Setup.exe" [-ProgArgs "..."]   start on the desktop, return at once
param([Parameter(Position = 0)][string]$Action, [string]$Cmd, [string]$ProgArgs = '', [string]$Src, [string]$Dst,
      [string]$Vmx = "$env:USERPROFILE\BrookOS-vm\test\wintest\wintest.vmx", [int]$TimeoutSec = 900)
$ErrorActionPreference = 'Stop'
$vmrun = 'C:\Program Files (x86)\VMware\VMware Workstation\vmrun.exe'
$pw = (Get-Content -Raw (Join-Path (Split-Path $Vmx) 'vm-pass.txt')).Trim()
function Invoke-Vmrun([string[]]$a) {
    $all = @('-T', 'ws', '-gu', 'tester', '-gp', $pw) + $a
    $line = ($all | ForEach-Object { if ($_ -match '\s' -or $_ -eq '') { '"' + $_ + '"' } else { $_ } }) -join ' '
    $p = Start-Process -FilePath $vmrun -ArgumentList $line -NoNewWindow -PassThru
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutSec * 1000)) { $p.Kill(); throw "vmrun timed out after $TimeoutSec s" }
    return $p.ExitCode
}
switch ($Action) {
    'ps' {
        $id = [guid]::NewGuid().ToString('N').Substring(0, 10)
        $hs = Join-Path $env:TEMP "wg-$id.ps1"; $ho = Join-Path $env:TEMP "wg-$id.out"
        $g = "C:\Users\Public\wg-$id"
        "`$ProgressPreference='SilentlyContinue'; & { $Cmd } *>&1 | Out-String -Width 220 | Set-Content -Encoding utf8 $g.out" | Set-Content -Encoding utf8 $hs
        $null = Invoke-Vmrun @('copyFileFromHostToGuest', $Vmx, $hs, "$g.ps1")
        $rc = Invoke-Vmrun @('runProgramInGuest', $Vmx, 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe',
                             '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$g.ps1")
        $null = Invoke-Vmrun @('copyFileFromGuestToHost', $Vmx, "$g.out", $ho)
        if (Test-Path $ho) { Get-Content -Raw -Encoding utf8 $ho; Remove-Item $ho }
        $null = Invoke-Vmrun @('deleteFileInGuest', $Vmx, "$g.ps1")
        $null = Invoke-Vmrun @('deleteFileInGuest', $Vmx, "$g.out")
        Remove-Item $hs; "[rc=$rc]"
    }
    'put' { "put rc=" + (Invoke-Vmrun @('copyFileFromHostToGuest', $Vmx, $Src, $Dst)) }
    'get' { "get rc=" + (Invoke-Vmrun @('copyFileFromGuestToHost', $Vmx, $Src, $Dst)) }
    'gui' {
        $a = @('runProgramInGuest', $Vmx, '-noWait', '-interactive', '-activeWindow', $Cmd)
        if ($ProgArgs) { $a += $ProgArgs }
        "gui rc=" + (Invoke-Vmrun $a)
    }
    default { throw 'action: ps | put | get | gui' }
}
