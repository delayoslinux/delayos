# Guest operations on a headless VMware VM through vmrun (VMware Tools / open-vm-tools in the guest).
# No window is opened on the host. Used for the build VM and for DelayOS test VMs (live or installed).
#
#   guest.ps1 sh   -Cmd "uname -r"                    run a bash script as the guest user, print its output
#   guest.ps1 sh   -File C:\path\script.sh            the same, script taken from a file
#   guest.ps1 bg   -Cmd "bash /root/x.sh" -Unit build start it as a transient systemd unit and return at once
#   guest.ps1 put  -Src C:\file -Dst /root/file
#   guest.ps1 get  -Src /root/file -Dst C:\file       copied to <Dst>.part first, renamed when complete
#   guest.ps1 shot -Dst C:\x.png                      screenshot of the guest screen (works headless)
#   guest.ps1 wait                                    wait until guest operations answer
#
# -Vmx: the VM (default: the build VM). -User/-Pass: guest account; the password comes from the
# parameter, else $env:DELAYOS_VM_PASS, else the file vm-pass.txt next to the .vmx (never in the repository).
param([Parameter(Position = 0)][string]$Action, [string]$Vmx = "$env:USERPROFILE\BrookOS-vm\brookbuild.vmx",
      [string]$Cmd, [string]$File, [string]$Src, [string]$Dst, [string]$Unit = 'job',
      [string]$User = 'root', [string]$Pass, [int]$TimeoutSec = 600)
# 하는 일: vmrun으로 VM 안에서 명령 실행, 파일 넣기·꺼내기를 해요 (guest.ps1). 사용법 출력(-TotalCount 14) 줄 범위 밖이라 여기 있어요 (usage).
# 부르는 곳: tools/vm/build-vm.ps1, tools/vm/autotest.ps1, windows-setup/vmtest (*.ps1).
$vmrun = 'C:\Program Files (x86)\VMware\VMware Workstation\vmrun.exe'
if (-not $Pass) { $Pass = $env:DELAYOS_VM_PASS }
if (-not $Pass) { $pf = Join-Path (Split-Path $Vmx) 'vm-pass.txt'; if (Test-Path $pf) { $Pass = (Get-Content $pf -TotalCount 1).Trim() } }
if (-not $Pass) { throw "no guest password: -Pass, `$env:DELAYOS_VM_PASS or vm-pass.txt next to the .vmx" }
$auth = @('-T', 'ws', '-gu', $User, '-gp', $Pass)
$tmp = Join-Path $env:TEMP ("guest-" + [guid]::NewGuid().ToString('N'))
$home_ = if ($User -eq 'root') { '/root' } else { "/home/$User" }
# per-call file names in the guest: two calls at the same time must not overwrite each other's script or output
$gid = [guid]::NewGuid().ToString('N').Substring(0, 12)
$gsh = "$home_/.guest-cmd-$gid.sh"; $gout = "$home_/.guest-cmd-$gid.out"

function Send-Script([string]$text) {
  [IO.File]::WriteAllText("$tmp.sh", ($text -replace "`r", '') + "`n", (New-Object Text.UTF8Encoding $false))
  & $vmrun @auth CopyFileFromHostToGuest $Vmx "$tmp.sh" "$gsh" | Out-Null
  Remove-Item "$tmp.sh" -Force
  if ($LASTEXITCODE -ne 0) { throw "cannot copy the script into the guest (rc=$LASTEXITCODE)" }
}

switch ($Action) {
  'wait' {
    $end = (Get-Date).AddSeconds($TimeoutSec)
    while ((Get-Date) -lt $end) {
      & $vmrun @auth runProgramInGuest $Vmx /bin/true 2>$null | Out-Null
      if ($LASTEXITCODE -eq 0) { 'guest ready'; exit 0 }
      Start-Sleep 5
    }
    'guest did not answer'; exit 1
  }
  'sh' {
    if ($File) { $Cmd = [IO.File]::ReadAllText($File) }
    Send-Script $Cmd
    & $vmrun @auth runProgramInGuest $Vmx /bin/bash -c "bash $gsh > $gout 2>&1; echo `"[rc=`$?]`" >> $gout" | Out-Null
    & $vmrun @auth CopyFileFromGuestToHost $Vmx "$gout" "$tmp.out" | Out-Null
    & $vmrun @auth runProgramInGuest $Vmx /bin/rm -f $gsh $gout 2>$null | Out-Null
    if (Test-Path "$tmp.out") { [IO.File]::ReadAllText("$tmp.out", [Text.Encoding]::UTF8); Remove-Item "$tmp.out" -Force } else { '[no output file]' }
  }
  'bg' {
    if ($File) { $Cmd = [IO.File]::ReadAllText($File) }
    Send-Script $Cmd
    & $vmrun @auth runProgramInGuest $Vmx /bin/bash -c "mv $gsh $home_/.guest-$Unit.sh; systemctl reset-failed $Unit 2>/dev/null; systemd-run --unit=$Unit --collect bash $home_/.guest-$Unit.sh"
    "started unit $Unit rc=$LASTEXITCODE"
  }
  'put' {
    & $vmrun @auth CopyFileFromHostToGuest $Vmx $Src $Dst
    "put $Dst rc=$LASTEXITCODE"
  }
  'get' {
    # vmrun leaves a broken file behind when the copy fails: never write over an existing file directly
    Remove-Item "$Dst.part" -Force -ErrorAction SilentlyContinue
    & $vmrun @auth CopyFileFromGuestToHost $Vmx $Src "$Dst.part"
    if ($LASTEXITCODE -eq 0 -and (Test-Path "$Dst.part")) { Move-Item "$Dst.part" $Dst -Force; "got $Dst ($((Get-Item $Dst).Length) bytes)" }
    else { Remove-Item "$Dst.part" -Force -ErrorAction SilentlyContinue; "get FAILED rc=$LASTEXITCODE"; exit 1 }
  }
  'shot' {
    & $vmrun @auth captureScreen $Vmx $Dst
    "shot $Dst rc=$LASTEXITCODE"
  }
  default { Get-Content $PSCommandPath -TotalCount 14 }
}
