# The DelayOS build VM on a Windows host: a headless VMware Workstation VM that boots the Arch Linux
# live ISO, is set up by a cloud-init seed ISO and keeps everything on a 150 GB work disk.
# No window is ever opened on the host (vmrun ... nogui).
#
#   build-vm.ps1 create                 download + verify the Arch ISO, make seed ISO, work disk, .vmx
#   build-vm.ps1 start | stop           power on (waits until guest commands work) / shut down
#   build-vm.ps1 build [-Env "A=1 B=2"] tar the repository, copy it in, start build.sh (unit "build")
#   build-vm.ps1 status                 last lines of the build log
#   build-vm.ps1 wait                   wait for the build to end, print its exit code
#   build-vm.ps1 fetch                  copy the ISO + .sha256 to <Dir>\out, verify sha256
#
# -Dir   where the VM lives (default %USERPROFILE%\DelayOS-vm; this script's seed\ folder is copied there)
# -Repo  the DelayOS checkout (default: two folders above this script)
# The guest root password is only for vmrun guest operations inside this NAT-only VM. It is read
# from <Dir>\vm-pass.txt (created with a random value by "create"), never stored in the repository.
#
# Layout in the guest: /mnt/work (work disk: swapfile 16 GB, home/ and pkgcache/ bound to /home and the
# pacman cache, w/ = WORK, out/ = OUT, delayos-repo/ = DELAYOS_REPO_STATE, build.log).
# The host has 32 GB RAM and no page file: 12 GB / 16 vCPU for this VM, mainMem.useNamedFile.
param([Parameter(Position = 0)][string]$Action, [string]$Dir = "$env:USERPROFILE\DelayOS-vm",
      [string]$Repo = (Resolve-Path "$PSScriptRoot\..\..").Path, [string]$Env = '', [int]$MemMB = 12288, [int]$Cpus = 16, [int]$DiskGB = 150,
      [string]$ArchVersion = '2026.11.01', [string]$Mirror = 'https://geo.mirror.pkgbuild.com')
# 하는 일: Windows에서 빌드용 VMware VM을 만들고 켜고, 그 안에서 build.sh를 돌려요 (build-vm.ps1). 사용법 출력(-TotalCount 21) 줄 범위 밖이라 여기 있어요 (usage).
# 부르는 곳: 개발자가 Windows에서 직접 실행해요 (docs/en/developer-guide.md).
$ErrorActionPreference = 'Stop'
$vmw = 'C:\Program Files (x86)\VMware\VMware Workstation'
$vmx = "$Dir\brookbuild.vmx"
$guest = "$PSScriptRoot\guest.ps1"
$seedSrc = if (Test-Path "$PSScriptRoot\seed") { "$PSScriptRoot\seed" } else { "$Dir\seed" }
function G { & $guest @args -Vmx $vmx }
function Put-Seed([string]$name) { G put -Src "$seedSrc\$name" -Dst "/root/$name" | Out-Null }

switch ($Action) {
  'create' {
    New-Item -ItemType Directory -Force $Dir, "$Dir\dl\arch", "$Dir\seed-iso", "$Dir\out" | Out-Null
    # ---- Arch live ISO: sha256 from archlinux.org, file from a mirror
    $iso = "archlinux-$ArchVersion-x86_64.iso"
    if (-not (Test-Path "$Dir\dl\arch\$iso")) {
      curl.exe -fsSL -o "$Dir\dl\arch\sha256sums.txt" "https://archlinux.org/iso/$ArchVersion/sha256sums.txt"
      curl.exe -fsSL -o "$Dir\dl\arch\$iso.sig" "https://archlinux.org/iso/$ArchVersion/$iso.sig"
      # -sS: no progress meter. Windows PowerShell 5.1 turns curl's progress lines on stderr into an error
      # record, and with ErrorActionPreference Stop the download ended at its first line.
      curl.exe -fsSL --retry 5 -C - -o "$Dir\dl\arch\$iso.part" "$Mirror/iso/$ArchVersion/$iso"
      $want = ((Get-Content "$Dir\dl\arch\sha256sums.txt" | Where-Object { $_ -match "\s$([regex]::Escape($iso))$" }) -split '\s+')[0]
      $have = (Get-FileHash "$Dir\dl\arch\$iso.part" -Algorithm SHA256).Hash.ToLower()
      if (-not $want -or $want -ne $have) { throw "sha256 of $iso is wrong (archlinux.org: $want, file: $have)" }
      Move-Item "$Dir\dl\arch\$iso.part" "$Dir\dl\arch\$iso"
      "Arch ISO verified (sha256 $have). PGP check in the guest: gpg --homedir /etc/pacman.d/gnupg --verify $iso.sig"
    }
    Copy-Item "$Dir\dl\arch\$iso" "$Dir\arch.iso" -Force
    # ---- seed ISO (cloud-init NoCloud, volume label CIDATA)
    if (-not (Test-Path "$Dir\vm-pass.txt")) {
      -join ((1..20) | ForEach-Object { 'abcdefghijkmnpqrstuvwxyz23456789'[(Get-Random -Maximum 32)] }) | Set-Content "$Dir\vm-pass.txt" -Encoding ASCII
    }
    $pass = (Get-Content "$Dir\vm-pass.txt" -TotalCount 1).Trim()
    $utf8 = New-Object Text.UTF8Encoding $false
    $ud = ([IO.File]::ReadAllText("$seedSrc\user-data.template") -replace "`r", '').Replace('@ROOT_PASSWORD@', $pass)
    [IO.File]::WriteAllText("$Dir\seed-iso\user-data", $ud, $utf8)
    foreach ($f in 'meta-data', 'setup.sh') { [IO.File]::WriteAllText("$Dir\seed-iso\$f", ([IO.File]::ReadAllText("$seedSrc\$f") -replace "`r", ''), $utf8) }
    Push-Location "$Dir\seed-iso"; & "$vmw\mkisofs.exe" -quiet -o "$Dir\seed.iso" -V CIDATA -J -r .; Pop-Location
    if ($LASTEXITCODE) { throw 'mkisofs failed' }
    # ---- work disk + VM
    if (-not (Test-Path "$Dir\work.vmdk")) { & "$vmw\vmware-vdiskmanager.exe" -c -s "${DiskGB}GB" -a lsilogic -t 0 "$Dir\work.vmdk" | Out-Null }
    @(
      '.encoding = "UTF-8"', 'config.version = "8"', 'virtualHW.version = "21"', 'displayName = "delayos-build"',
      'guestOS = "other6xlinux-64"', 'firmware = "bios"', 'bios.bootOrder = "cdrom,hdd"',
      "numvcpus = `"$Cpus`"", "cpuid.coresPerSocket = `"$Cpus`"", "memsize = `"$MemMB`"", 'mainMem.useNamedFile = "TRUE"',
      'scsi0.present = "TRUE"', 'scsi0.virtualDev = "lsilogic"', 'scsi0:0.present = "TRUE"', 'scsi0:0.fileName = "work.vmdk"',
      'sata0.present = "TRUE"', 'sata0:0.present = "TRUE"', 'sata0:0.deviceType = "cdrom-image"', 'sata0:0.fileName = "arch.iso"',
      'sata0:1.present = "TRUE"', 'sata0:1.deviceType = "cdrom-image"', 'sata0:1.fileName = "seed.iso"',
      'pciBridge0.present = "TRUE"', 'pciBridge4.present = "TRUE"', 'pciBridge4.virtualDev = "pcieRootPort"', 'pciBridge4.functions = "8"',
      'ethernet0.present = "TRUE"', 'ethernet0.connectionType = "nat"', 'ethernet0.virtualDev = "vmxnet3"', 'ethernet0.addressType = "generated"',
      'serial0.present = "TRUE"', 'serial0.fileType = "file"', 'serial0.fileName = "serial.log"',
      'usb.present = "FALSE"', 'sound.present = "FALSE"', 'floppy0.present = "FALSE"',
      'tools.syncTime = "TRUE"', 'msg.autoAnswer = "TRUE"', 'mks.enable3d = "FALSE"'
    ) | Set-Content $vmx -Encoding UTF8
    "created $vmx  (start it with: build-vm.ps1 start)"
  }
  'start' {
    & "$vmw\vmrun.exe" -T ws start $vmx nogui
    G wait -TimeoutSec 300
    # setup.sh (seed) ends with /run/brook-ready
    for ($i = 0; $i -lt 60; $i++) { if ((G sh -Cmd 'ls /run/brook-ready 2>/dev/null') -match 'brook-ready') { break }; Start-Sleep 5 }
    G sh -Cmd 'tail -n 6 /root/setup.log'
  }
  'stop' {
    G sh -Cmd 'sync;  systemctl is-active build 2>/dev/null' | Out-Null
    & "$vmw\vmrun.exe" -T ws stop $vmx soft
  }
  'build' {
    # Release ISOs are signed: /root of this live VM is RAM, so the keys are gone after every power-off.
    # Checked here first (names and sizes only, never the contents) so no build starts without them;
    # build.sh checks again. -Env "DELAYOS_UNSIGNED=1" for a test ISO named UNSIGNED.
    if ($Env -notmatch '(^|\s)DELAYOS_UNSIGNED=1(\s|$)') {
      $k = G sh -Cmd 'd=${DELAYOS_KEYS:-/root/delayos-keys}; for f in delayos-general-signing.key delayos-general-signing.crt delayos-general-ca.crt; do [ -s "$d/$f" ] || echo "MISSING $f"; done'
      $miss = @(($k -join "`n") -split "`r?`n" | Where-Object { $_ -match '^MISSING ' } | ForEach-Object { $_.Substring(8) })
      if ($miss.Count) { throw "build VM has no Secure Boot keys in /root/delayos-keys (missing: $($miss -join ', ')): copy them in first, or -Env 'DELAYOS_UNSIGNED=1' for a test ISO" }
    }
    $tar = "$Dir\temuos_linux.tar"
    Remove-Item $tar -Force -ErrorAction SilentlyContinue
    # the guest scripts expect the folder name temuos_linux; outputs, git data and internal notes stay out
    # (assets-src goes in: build.sh makes the Delay Cursor theme from assets-src/cursors)
    $parent = Split-Path $Repo; $leaf = Split-Path $Repo -Leaf
    # Windows' tar.exe (bsdtar 3.x) has no -s: a checkout with another folder name (a git worktree) is packed
    # through a junction named temuos_linux (bsdtar follows it)
    if ($leaf -ne 'temuos_linux') {
        $parent = "$Dir\tarroot"; New-Item -ItemType Directory -Force $parent | Out-Null
        if (Test-Path "$parent\temuos_linux") { cmd /c rmdir "$parent\temuos_linux" | Out-Null }
        cmd /c mklink /J "$parent\temuos_linux" $Repo | Out-Null
        if ($LASTEXITCODE) { throw "junction $parent\temuos_linux failed" }
        $leaf = 'temuos_linux'
    }
    tar.exe -cf $tar --exclude=.git --exclude=out --exclude=out-personal --exclude=docs/reports --exclude=docs/video-analysis -C $parent $leaf
    if ($LASTEXITCODE) { throw 'tar failed' }
    G put -Src $tar -Dst /root/temuos_linux.tar
    Put-Seed 'iso-build.sh'
    [IO.File]::WriteAllText("$Dir\build.env", (($Env -split '\s+' | Where-Object { $_ }) -join "`n") + "`n")
    G put -Src "$Dir\build.env" -Dst /root/build.env | Out-Null
    # the last build's exit code goes first: "wait" right after this must not report the previous build as ended
    G sh -Cmd 'rm -f /mnt/work/DONE' | Out-Null
    G bg -Unit build -Cmd 'bash /root/iso-build.sh'
  }
  'status' { G sh -Cmd ' systemctl is-active build 2>/dev/null; cat /mnt/work/DONE 2>/dev/null; tail -n 15 /mnt/work/build.log | cut -c1-300' }
  'wait' {
    while ($true) {
      # ended = unit stopped AND exit code written (a unit that is still starting has neither)
      $r = G sh -Cmd 'systemctl is-active build >/dev/null 2>&1 && echo RUNNING || { [ -s /mnt/work/DONE ] && { echo ENDED; cat /mnt/work/DONE; } || echo STARTING; }'
      if ($r -match 'ENDED') { $r; break }
      Start-Sleep 60
    }
  }
  'fetch' {
    # Over HTTP on the NAT network (a few seconds per GB; vmrun's file copy needs many minutes per GB).
    # Always to a temporary name first, renamed after the sha256 matches: a failed copy never
    # destroys an ISO that is already there.
    $sub = 'out'
    New-Item -ItemType Directory -Force "$Dir\$sub" | Out-Null
    # right after "start" the guest has no address yet: up to a minute
    for ($i = 0; $i -lt 12; $i++) { $ip = (& "$vmw\vmrun.exe" -T ws getGuestIPAddress $vmx).Trim(); if ($ip -match '^\d+\.\d+\.\d+\.\d+$') { break }; Start-Sleep 5 }
    if ($ip -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw "no guest IP address: $ip" }
    G sh -Cmd 'systemctl is-active -q filesrv || systemd-run --unit=filesrv --collect --working-directory=/mnt/work python3 -m http.server 8080' | Out-Null
    # wait until the file server answers (2 s were not always enough: the .sha256 download failed first and "fetch" left only a .iso.new)
    for ($i = 0; $i -lt 30; $i++) { curl.exe -fsI "http://${ip}:8080/$sub/" -o NUL 2>$null; if ($LASTEXITCODE -eq 0) { break }; Start-Sleep 1 }
    # every ISO whose copy here is missing or differs (a global and a ko build in a row: both), not only the newest
    $list = (G sh -Cmd "cd /mnt/work/$sub && cat delayos-*.iso.sha256 2>/dev/null") -split "`n" | Where-Object { $_ -match '^[0-9a-f]{64}\s+\S+\.iso\s*$' }
    $names = foreach ($l in $list) {
      $h, $f = $l.Trim() -split '\s+'
      $local = "$Dir\$sub\$f.sha256"
      if (-not (Test-Path "$Dir\$sub\$f") -or -not (Test-Path $local) -or ((Get-Content $local -TotalCount 1) -split '\s+')[0] -ne $h) { $f }
    }
    if (-not $names) { "every ISO of the build VM is here already" }
    foreach ($n in $names) {
      $n = $n.Trim()
      curl.exe -fsS -o "$Dir\$sub\$n.sha256.new" "http://${ip}:8080/$sub/$n.sha256"
      if ($LASTEXITCODE) { Remove-Item "$Dir\$sub\$n.sha256.new" -Force -ErrorAction SilentlyContinue; throw "download of the .sha256 failed: $n" }
      curl.exe -fsS -o "$Dir\$sub\$n.new" "http://${ip}:8080/$sub/$n"
      if ($LASTEXITCODE) { Remove-Item "$Dir\$sub\$n.new", "$Dir\$sub\$n.sha256.new" -Force -ErrorAction SilentlyContinue; throw "download failed: $n" }
      $want = ((Get-Content "$Dir\$sub\$n.sha256.new" -TotalCount 1) -split '\s+')[0]
      $have = (Get-FileHash "$Dir\$sub\$n.new" -Algorithm SHA256).Hash.ToLower()
      if ($want -ne $have) { Remove-Item "$Dir\$sub\$n.new", "$Dir\$sub\$n.sha256.new" -Force; throw "sha256 of the copy is wrong: $n" }
      Move-Item "$Dir\$sub\$n.new" "$Dir\$sub\$n" -Force
      Move-Item "$Dir\$sub\$n.sha256.new" "$Dir\$sub\$n.sha256" -Force
      "$Dir\$sub\$n  sha256 $have"
    }
    G sh -Cmd 'systemctl stop filesrv' | Out-Null
  }
  default { Get-Content $PSCommandPath -TotalCount 21 }
}
