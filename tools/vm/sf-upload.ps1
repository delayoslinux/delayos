# 하는 일: 빌드 VM에 있는 ISO 두 개(global, ko)와 .sha256 을 SourceForge의 버전 폴더에 올려요.
# 부르는 곳: 손으로 실행 (빌드와 VM 설치 테스트가 끝난 뒤).
# Uploads delayos-<Version>-{global,ko}-x86_64.iso and their .sha256 from the build VM (/mnt/work/out) to
# SourceForge (/home/frs/project/delayos/<Version>/) with the project's SSH key (/mnt/work/sf/delayos-sourceforge,
# on the build VM's work disk). Runs in the background in the VM (unit "sfup"); -Status shows how far it is.
#   sf-upload.ps1 -Version 2026.12.09          start the upload
#   sf-upload.ps1 -Version 2026.12.09 -Status  the log; "rc=0" at the end = done
param([Parameter(Mandatory)][string]$Version, [switch]$Status,
      [string]$Vmx = "$env:USERPROFILE\BrookOS-vm\brookbuild.vmx")
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d{4}\.\d{2}\.\d{2}(\.\d+)?$') { throw "version like 2026.12.09, not '$Version'" }
$guest = "$PSScriptRoot\guest.ps1"
if ($Status) { & $guest sh -Vmx $Vmx -Cmd 'systemctl is-active sfup 2>/dev/null; tail -n 8 /mnt/work/sfup.log 2>/dev/null'; return }
$check = & $guest sh -Vmx $Vmx -Cmd "cd /mnt/work/out && for f in delayos-$Version-global-x86_64.iso delayos-$Version-ko-x86_64.iso; do [ -s `$f ] && [ -s `$f.sha256 ] || echo MISSING `$f; done; [ -s /mnt/work/sf/delayos-sourceforge ] || echo MISSING sourceforge-key"
if (($check -join "`n") -match 'MISSING') { throw "not ready: $($check -join ' ')" }
$d = "/home/frs/project/delayos/$Version"
$script = @"
cd /mnt/work/out
{ printf -- '-mkdir $d\n'
  for f in delayos-$Version-global-x86_64.iso delayos-$Version-ko-x86_64.iso; do printf 'put %s $d/\nput %s.sha256 $d/\n' "`$f" "`$f"; done
  printf 'ls -l $d\n'
} | sftp -i /mnt/work/sf/delayos-sourceforge -o BatchMode=yes -o StrictHostKeyChecking=accept-new -b - delayos@frs.sourceforge.net > /mnt/work/sfup.log 2>&1
echo "rc=`$?" >> /mnt/work/sfup.log
"@
& $guest bg -Vmx $Vmx -Unit sfup -Cmd $script
"upload started; check with: tools\vm\sf-upload.ps1 -Version $Version -Status"
