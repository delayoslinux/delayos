# 하는 일: 서명 키 파일을 빌드 VM의 /root/delayos-keys 에 넣어요. 빌드 VM은 끄면 /root 가 지워져서, 켤 때마다 한 번 실행해요.
# 부르는 곳: 손으로 실행 (build-vm.ps1 start 다음, build 전).
# Copies the Secure Boot signing keys into the build VM (/root/delayos-keys; the VM's /root is RAM, so after every
# power-off). Only the key files build.sh uses go in; tokens and repository keys stay on this PC. Nothing is printed
# from the files.
#   put-keys.ps1 [-Keys C:\path\to\delayos-keys]
param([string]$Keys = "$env:USERPROFILE\Documents\delayos-keys\delayos-keys",
      [string]$Vmx = "$env:USERPROFILE\DelayOS-vm\brookbuild.vmx")
$ErrorActionPreference = 'Stop'
$names = 'delayos-general-signing.key', 'delayos-general-signing.crt', 'delayos-general-ca.crt', 'delayos-general-ca.cer',
         'delayos-sb-signing.key', 'delayos-sb-signing.crt', 'delayos-sb-ca.crt', 'delayos-sb-ca.cer'
$miss = @($names | Where-Object { -not (Test-Path (Join-Path $Keys $_)) })
if ($miss.Count) { throw "missing in ${Keys}: $($miss -join ', ')" }
$guest = "$PSScriptRoot\guest.ps1"
& $guest sh -Vmx $Vmx -Cmd 'install -d -m700 /root/delayos-keys' | Out-Null
foreach ($n in $names) { & $guest put -Vmx $Vmx -Src (Join-Path $Keys $n) -Dst "/root/delayos-keys/$n" | Out-Null }
$r = & $guest sh -Vmx $Vmx -Cmd 'chmod 600 /root/delayos-keys/*; ls /root/delayos-keys | wc -l'
if (($r -join ' ') -notmatch '\b8\b') { throw "the keys did not all arrive: $r" }
"keys in the build VM: 8 files"
