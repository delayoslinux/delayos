# 하는 일: 빌드 VM이 만든 [delayos] 패키지를 서명해서 GitHub의 pacman 저장소에 올려요. ISO를 올리기 전에 해요.
# 부르는 곳: 손으로 실행 (빌드가 끝난 뒤).
# Publishes the package pool of the last build (/mnt/work/delayos-repo in the build VM) with tools/repo-publish.sh.
# The repository key and the GitHub token are copied into the VM's RAM (/root) only for this run and deleted at the
# end, also from the GnuPG keyring; nothing is printed from them. Runs in the background (unit "repopub").
#   repo-publish.ps1            start
#   repo-publish.ps1 -Status    the log; "rc=0" at the end = done
param([switch]$Status, [string]$Keys = "$env:USERPROFILE\Documents\delayos-keys\delayos-keys",
      [string]$Vmx = "$env:USERPROFILE\BrookOS-vm\brookbuild.vmx")
$ErrorActionPreference = 'Stop'
$guest = "$PSScriptRoot\guest.ps1"
if ($Status) { & $guest sh -Vmx $Vmx -Cmd 'systemctl is-active repopub 2>/dev/null; tail -n 12 /mnt/work/repopub.log 2>/dev/null'; return }
$key = Join-Path $Keys 'repo\delayos-repo-signing.asc'; $tok = Join-Path $Keys 'github-token.txt'
foreach ($f in $key, $tok) { if (-not (Test-Path $f)) { throw "missing: $f" } }
& $guest sh -Vmx $Vmx -Cmd 'test -d /mnt/work/build/temuos_linux/tools && install -d -m700 /root/pubkeys && echo ok' | Out-Null
& $guest put -Vmx $Vmx -Src $key -Dst /root/pubkeys/repo.asc | Out-Null
& $guest put -Vmx $Vmx -Src $tok -Dst /root/pubkeys/token | Out-Null
$script = @'
chmod 600 /root/pubkeys/*
cd /mnt/work/build/temuos_linux
DELAYOS_REPO_STATE=/mnt/work/delayos-repo DELAYOS_REPO_KEY=/root/pubkeys/repo.asc GITHUB_TOKEN="$(tr -d '\r\n' < /root/pubkeys/token)" \
  bash tools/repo-publish.sh > /mnt/work/repopub.log 2>&1
rc=$?
shred -u /root/pubkeys/* 2>/dev/null; rm -rf /root/pubkeys
echo "rc=$rc" >> /mnt/work/repopub.log
'@
& $guest bg -Vmx $Vmx -Unit repopub -Cmd $script
"publish started; check with: tools\vm\repo-publish.ps1 -Status"
