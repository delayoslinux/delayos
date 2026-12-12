# 하는 일: 창 없는 DelayOS 테스트 VM을 만들고 켜요 (testvm.ps1).
# 부르는 곳: tools/vm/autotest.ps1, 개발자가 직접 (docs/en/developer-guide.md).
# Create/start a headless DelayOS test VM (VMware Workstation, never a window on the host).
#   testvm.ps1 -Name uefi -Firmware efi  -Iso C:\...\delayos.iso                     boot the ISO as a DVD
#   testvm.ps1 -Name sb   -Firmware efi  -SecureBoot -Iso C:\...\delayos.iso         the same with UEFI Secure Boot on
#   testvm.ps1 -Name usb  -Firmware efi  -SecureBoot -Stick C:\...\stick.img.vmdk    boot a "USB stick" image (usbsim.sh + raw2vmdk.ps1)
#   testvm.ps1 -Name bios -Firmware bios -Stick C:\...\stick.img.vmdk
#   testvm.ps1 -Name usb  -Firmware efi  -SecureBoot -Stick C:\...\stick.img.vmdk -Usb   the stick as a USB device (default: SATA disk)
#   testvm.ps1 -Name usb  ... -NoMedia                                               start again without ISO/stick (installed system)
# Screen and keyboard: VMware's built-in VNC server on 127.0.0.1:<Port> (tools\vnc.exe, source vnc.cs):
#   vnc.exe shot <port> out.png <password> ; vnc.exe type <port> "text{enter}" <password>
# -VncPass sets its password (default: $env:DELAYOS_VNC_PASS, else none).
# The disks are virtual SATA SSDs: VMware's virtual NVMe controller loses completion interrupts with
# this kernel (I/O stalls of up to 30 s). -Fresh deletes the VM and its disk first.
# The host has no page file: mainMem.useNamedFile keeps the guest memory in a file instead.
param([string]$Name = 'uefi', [ValidateSet('efi','bios')][string]$Firmware = 'efi', [int]$MemMB = 8192, [int]$Cpus = 4,
      [int]$Port = 5911, [string]$Iso, [string]$Stick, [switch]$Usb, [switch]$SecureBoot, [switch]$NoMedia, [switch]$No3D, [switch]$Fresh,
      [int]$DiskGB = 60, [string]$VncPass = $env:DELAYOS_VNC_PASS, [string]$Root = "$env:USERPROFILE\DelayOS-vm\test")
$vmw = 'C:\Program Files (x86)\VMware\VMware Workstation'
$dir = Join-Path $Root $Name
$vmx = "$dir\$Name.vmx"
if (Test-Path $vmx) { & "$vmw\vmrun.exe" -T ws stop $vmx hard 2>$null | Out-Null }
if ($Fresh -and (Test-Path $dir)) { Start-Sleep 2; Remove-Item $dir -Recurse -Force }
New-Item -ItemType Directory -Force $dir | Out-Null
if (-not (Test-Path "$dir\disk.vmdk")) { & "$vmw\vmware-vdiskmanager.exe" -c -s "${DiskGB}GB" -a lsilogic -t 0 "$dir\disk.vmdk" | Out-Null }
$accel = if ($No3D) { 'FALSE' } else { 'TRUE' }
$sb = if ($SecureBoot) { 'TRUE' } else { 'FALSE' }
$l = @(
  '.encoding = "UTF-8"', 'config.version = "8"', 'virtualHW.version = "21"', "displayName = `"delayos-test-$Name`"",
  'guestOS = "other6xlinux-64"', "firmware = `"$Firmware`"", "uefi.secureBoot.enabled = `"$sb`"",
  "numvcpus = `"$Cpus`"", "cpuid.coresPerSocket = `"$Cpus`"", "memsize = `"$MemMB`"", 'mainMem.useNamedFile = "TRUE"',
  'sata0.present = "TRUE"', 'sata0:0.present = "TRUE"', 'sata0:0.fileName = "disk.vmdk"', 'sata0:0.virtualSSD = "1"')
if (-not $NoMedia) {
  if ($Stick) {
    # the "USB stick": a second SATA disk; the empty first disk is skipped by the firmware
    if ($Usb) {
      # a real USB mass-storage device on the virtual EHCI controller (removable, usb-storage in the guest)
      $l += 'ehci:0.present = "TRUE"', 'ehci:0.deviceType = "disk"', "ehci:0.fileName = `"$Stick`"", 'ehci:0.readonly = "FALSE"'
    } else {
      $l += 'sata0:1.present = "TRUE"', "sata0:1.fileName = `"$Stick`""
      if ($Firmware -eq 'bios') { $l += 'bios.hddOrder = "sata0:1"', 'bios.bootOrder = "hdd"' }
    }
  } elseif ($Iso) {
    $l += 'sata0:1.present = "TRUE"', 'sata0:1.deviceType = "cdrom-image"', "sata0:1.fileName = `"$Iso`"", 'sata0:1.startConnected = "TRUE"'
  }
}
$l += @(
  'pciBridge0.present = "TRUE"', 'pciBridge4.present = "TRUE"', 'pciBridge4.virtualDev = "pcieRootPort"', 'pciBridge4.functions = "8"',
  'pciBridge5.present = "TRUE"', 'pciBridge5.virtualDev = "pcieRootPort"', 'pciBridge5.functions = "8"',
  'ethernet0.present = "TRUE"', 'ethernet0.connectionType = "nat"', 'ethernet0.virtualDev = "vmxnet3"', 'ethernet0.addressType = "generated"',
  'usb.present = "TRUE"', 'ehci.present = "TRUE"', 'usb_xhci.present = "TRUE"',
  "mks.enable3d = `"$accel`"", 'svga.graphicsMemoryKB = "1048576"', 'svga.autodetect = "FALSE"', 'svga.maxWidth = "1920"', 'svga.maxHeight = "1080"',
  'svga.vramSize = "16777216"', 'sound.present = "TRUE"', 'sound.virtualDev = "hdaudio"', 'sound.autoDetect = "TRUE"',
  'RemoteDisplay.vnc.enabled = "TRUE"', "RemoteDisplay.vnc.port = `"$Port`"", 'msg.autoAnswer = "TRUE"', 'tools.syncTime = "TRUE"')
if ($VncPass) { $l += "RemoteDisplay.vnc.password = `"$VncPass`"" }
# keep what VMware added to an existing VM (UUID, MAC address; the EFI variables live in the .nvram file)
$keep = @()
if (Test-Path $vmx) { $keep = Get-Content $vmx | Where-Object { $_ -match '^(uuid\.|ethernet0\.generatedAddress|nvram|extendedConfigFile|vmxstats)' } }
($l + $keep) | Set-Content $vmx -Encoding UTF8
& "$vmw\vmrun.exe" -T ws start $vmx nogui
"start rc=$LASTEXITCODE  vmx=$vmx  vnc=127.0.0.1:$Port  secureboot=$sb"
