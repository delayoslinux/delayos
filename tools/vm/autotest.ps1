# Drives one DelayOS test VM through the live boot and (optionally) a default installation, headless.
#   autotest.ps1 -Name dd -Port 5924 -Stage mok       first start with Secure Boot on: MokManager > Enroll key from disk
#                                                     (-CerIndex: position of delayos-general-ca.cer in the file list, 0-based: arch/ boot/ delayos/ come first)
#   autotest.ps1 -Name dd -Port 5924 -Stage live      wait for the desktop, start the agent, print facts about the live system
#   autotest.ps1 -Name dd -Port 5924 -Stage install   Calamares with the defaults: erase the disk, user "test", no Windows
#   autotest.ps1 -Name dd -Port 5924 -Stage verify -Firmware efi [-SecureBoot]   boot the installed system without the medium
# The click positions are those of the 1280x800 installer window. Screenshots go to -Shots.
# -TestPass: password of the throwaway user "test" that the installation creates in the test VM (default $env:DELAYOS_TEST_PASS).
param([string]$Name, [int]$Port, [ValidateSet('mok','live','install','verify')][string]$Stage, [int]$CerIndex = 3, [int]$LiveWait = 150,
      [string]$Firmware = 'efi', [switch]$SecureBoot, [int]$MemMB = 6144, [string]$TestPass = $env:DELAYOS_TEST_PASS,
      [string]$Root = "$env:USERPROFILE\BrookOS-vm", [string]$Shots = "$env:TEMP\delayos-shots", [string]$VncPass = $env:DELAYOS_VNC_PASS)
$vnc = "$PSScriptRoot\vnc.exe"; $vmx = "$Root\test\$Name\$Name.vmx"
New-Item -ItemType Directory -Force $Shots | Out-Null
function Shot($n) { & $vnc shot $Port "$Shots\$Name-$n.png" $VncPass | Out-Null; "$Shots\$Name-$n.png" }
# the test VMs are on VMware's NAT network (VMnet8); its subnet is chosen at VMware's install time
$script:net = '192.168.42'
$a = Get-NetIPAddress -AddressFamily IPv4 -ErrorAction SilentlyContinue | Where-Object InterfaceAlias -like '*VMnet8' | Select-Object -First 1
if ($a) { $script:net = ($a.IPAddress -split '\.')[0..2] -join '.' }
function Find-Agent {
  for ($t = 0; $t -lt 20; $t++) {
    foreach ($i in 128..254) {
      try { $r = Invoke-WebRequest "http://$($script:net).$($i):8000/" -Method Post -Body 'cat /sys/class/dmi/id/product_uuid' -UseBasicParsing -TimeoutSec 1
            $u = [Text.Encoding]::UTF8.GetString($r.Content).Split("`n")[0].Trim().ToLower()
            if ($script:uuid -and $u.Replace('-', '') -ne $script:uuid) { continue }
            return "$($script:net).$i" } catch {}
    }
    Start-Sleep 3
  }
  throw 'agent not found'
}
# the VM's BIOS UUID, to tell its agent from those of other running test VMs
$script:uuid = ''
$m = Select-String -Path $vmx -Pattern '^uuid\.bios = "(.+)"' | Select-Object -First 1
if ($m) { $b = ($m.Matches[0].Groups[1].Value -replace '[ -]', '').ToLower()
          # SMBIOS shows the first three fields little-endian
          $script:uuid = ($b.Substring(6,2)+$b.Substring(4,2)+$b.Substring(2,2)+$b.Substring(0,2)+$b.Substring(10,2)+$b.Substring(8,2)+$b.Substring(14,2)+$b.Substring(12,2)+$b.Substring(16)) }
function Sh($ip, $cmd) { & "$PSScriptRoot\vm.ps1" sh -Ip $ip -Cmd $cmd }

switch ($Stage) {
  'mok' {
    $downs = '{down}{wait250}' * $CerIndex
    & $vnc type $Port "{enter}{wait1500}{enter}{wait2500}{down}{wait300}{enter}{wait2000}{enter}{wait2000}$downs{enter}{wait2000}{down}{wait300}{enter}{wait2000}{down}{wait300}{enter}{wait2500}" $VncPass
    Shot 'mok-before-reboot'
    & $vnc type $Port '{enter}' $VncPass
  }
  'live' {
    # The agent is typed into a terminal of the live desktop: give the live system time to reach it (-LiveWait s,
    # from the start of this stage). Typed earlier, the keys went to the GRUB menu ("e" opened its editor) and the
    # boot never went on. (vmrun checkToolsState is no help: it does not report "running" for the live system.)
    Start-Sleep $LiveWait; Shot 'live-before-agent'
    & "$PSScriptRoot\vm.ps1" boot -Port $Port -VncPass $VncPass
    Start-Sleep 5
    $ip = Find-Agent; "agent: $ip"
    Sh $ip 'cat /proc/cmdline | cut -c1-170; [ -d /sys/firmware/efi ] && mokutil --sb-state || echo BIOS; findmnt -no SOURCE,FSTYPE /run/archiso/bootmnt; lsblk -o NAME,SIZE,TYPE,RM,TRAN,FSTYPE,LABEL | grep -v "loop\|zram\|fd0"; ls /run/archiso/bootmnt/delayos/pkgs | wc -l; ls /usr/share/delayos/recovery/image/delayos-re/x86_64/; ls /run/archiso/bootmnt/windows 2>/dev/null'
    Shot 'live'
  }
  'install' {
    $ip = Find-Agent
    & "$PSScriptRoot\vm.ps1" put -Ip $ip -Src "$PSScriptRoot\asuser" -Dst /usr/local/bin/asuser | Out-Null
    Sh $ip 'sed -i "s/\r$//" /usr/local/bin/asuser; chmod +x /usr/local/bin/asuser; pkill konsole; asuser "$(grep -m1 ^Exec= /usr/local/share/applications/calamares.desktop | cut -d= -f2-) >/tmp/cala.out 2>&1 &"; sleep 12; pgrep calamares' | Out-Null
    & $vnc click $Port 640 493 $VncPass; Start-Sleep 7
    & $vnc click $Port 140 191 $VncPass; Start-Sleep 3; Shot 'inst-disk'
    & $vnc click $Port 1082 735 $VncPass; Start-Sleep 4
    & $vnc click $Port 230 173 $VncPass
    & $vnc type $Port "test{wait800}{tab}{wait300}{tab}{wait300}{tab}{wait300}$TestPass{tab}{wait300}$TestPass{wait800}" $VncPass
    foreach ($i in 1..4) { & $vnc click $Port 1082 735 $VncPass; Start-Sleep 4 }
    Shot 'inst-summary'
    & $vnc click $Port 1067 735 $VncPass
    for ($t = 0; $t -lt 120; $t++) {
      Start-Sleep 15
      $l = Sh $ip 'tail -n 3 /root/.cache/calamares/session.log | cut -c1-120'
      if ($l -match 'Sleep was never inhibited|uninhibitSleep') { break }
    }
    Shot 'inst-done'
    Sh $ip 'grep -a "delay-medium\|sb-install" /root/.cache/calamares/session.log /var/log/delayos-winsetup.log | cut -c1-200 | tail -4; grep -aci "installation failed" /root/.cache/calamares/session.log; sync; systemctl poweroff'
  }
  'verify' {
    Start-Sleep 12
    & "$PSScriptRoot\testvm.ps1" -Name $Name -Firmware $Firmware -SecureBoot:$SecureBoot -NoMedia -Port $Port -MemMB $MemMB -VncPass $VncPass
    # Type the password only into the SDDM greeter: wait until it runs and no session of "test" exists.
    # Typed blind into a desktop, it would land in whatever has the focus (the Start search sent it to the web once).
    $ready = $false
    for ($i = 0; $i -lt 40 -and -not $ready; $i++) {
      Start-Sleep 5
      $st = & "$PSScriptRoot\guest.ps1" sh -Vmx $vmx -User test -Pass $TestPass -Cmd 'pgrep -x sddm-greeter >/dev/null && echo G; pgrep -u test -x plasmashell >/dev/null && echo S' 2>$null
      $ready = ($st -match 'G') -and -not ($st -match 'S')
    }
    Shot 'installed-login'
    if (-not $ready) { throw 'verify: no SDDM greeter without a session after 200 s: the password is not typed' }
    & $vnc type $Port "$TestPass{enter}" $VncPass; Start-Sleep 25; Shot 'installed-desktop'
    & "$PSScriptRoot\guest.ps1" sh -Vmx $vmx -User test -Pass $TestPass -Cmd '[ -d /sys/firmware/efi ] && mokutil --sb-state || echo BIOS; uname -r; pacman -Q wine-staging proton-delayos steam distrobox; cat /var/lib/delay/edition 2>&1 | tr "\n" ";"; echo; ls /usr/share/delayos/recovery/image/delayos-re/x86_64/ 2>&1; lsblk -o NAME,SIZE,FSTYPE,LABEL | grep -v "fd0\|zram"; ls /var/lib/delay | tr "\n" " "; systemctl --failed --no-pager | tail -2'
  }
}
