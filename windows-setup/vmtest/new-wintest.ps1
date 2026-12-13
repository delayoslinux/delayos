# Creates (and installs) the Windows 11 test VM for DelayOS 설치 도우미. docs/ko/windows-setup.md "시험용 VM"
#   new-wintest.ps1 -WinIso C:\Users\asdf\DelayOS-vm\iso\win11-ent-eval-26h2-en-us.iso
# UEFI + Secure Boot, 4 vCPU, 8 GB, 80 GB SATA disk (the same controller as the DelayOS test VMs),
# no vTPM (Workstation only adds one to an encrypted VM; setup skips the check through LabConfig).
# The Windows password is generated once into vm-pass.txt next to the .vmx (tools/vm/guest.ps1
# reads it from there) and only written into the config CD; it is never printed.
# Headless: vmrun -T ws start ... nogui, VNC on 127.0.0.1:<Port> for screenshots and keys.
param([Parameter(Mandatory)][string]$WinIso, [string]$Name = 'wintest', [int]$Port = 5938,
      [string]$Root = "$env:USERPROFILE\DelayOS-vm\test", [int]$MinFreeGB = 8, [switch]$NoStart)
$ErrorActionPreference = 'Stop'
$vmw = 'C:\Program Files (x86)\VMware\VMware Workstation'
$dir = Join-Path $Root $Name; $vmx = Join-Path $dir "$Name.vmx"
if (Test-Path $vmx) { throw "$vmx exists already" }
New-Item -ItemType Directory -Force $dir | Out-Null
$passFile = Join-Path $dir 'vm-pass.txt'
if (-not (Test-Path $passFile)) {
    $chars = [char[]]'abcdefghijkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789'
    $rng = [Security.Cryptography.RandomNumberGenerator]::Create(); $b = New-Object byte[] 16; $rng.GetBytes($b)
    (-join ($b | ForEach-Object { $chars[$_ % $chars.Length] })) | Set-Content -NoNewline -Encoding ascii $passFile
}
$pw = (Get-Content $passFile -Raw).Trim()

# ---- config CD: autounattend.xml, first-logon script, VMware Tools
$cfg = Join-Path $dir 'cfg'; Remove-Item -Recurse -Force $cfg -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$cfg\tools" | Out-Null
(Get-Content -Raw "$PSScriptRoot\autounattend.xml").Replace('@PASSWORD@', [Security.SecurityElement]::Escape($pw)) |
    Set-Content -Encoding utf8 "$cfg\autounattend.xml"
Copy-Item "$PSScriptRoot\wintest-firstlogon.cmd" $cfg
& 'C:\Program Files\7-Zip\7z.exe' x -y "-o$cfg\tools" "$vmw\windows.iso" | Out-Null
if (-not (Test-Path "$cfg\tools\setup.exe")) { throw 'VMware Tools (windows.iso) not extracted' }
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Runtime.InteropServices; using System.Runtime.InteropServices.ComTypes;
public static class IsoWriter {
  public static void Save(object stream, string path) {
    var s = (IStream)stream; var buf = new byte[1 << 20]; IntPtr read = Marshal.AllocHGlobal(4);
    using (var f = File.Create(path)) {
      while (true) { s.Read(buf, buf.Length, read); int n = Marshal.ReadInt32(read); if (n <= 0) break; f.Write(buf, 0, n); }
    }
    Marshal.FreeHGlobal(read);
  }
}
'@
$fs = New-Object -ComObject IMAPI2FS.MsftFileSystemImage
$fs.FileSystemsToCreate = 3   # ISO9660 + Joliet
$fs.VolumeName = 'WINTESTCFG'
$fs.Root.AddTree($cfg, $false)
[IsoWriter]::Save($fs.CreateResultImage().ImageStream, "$dir\cfg.iso")
$fs = $null; [GC]::Collect(); Remove-Item -Recurse -Force $cfg -ErrorAction SilentlyContinue
if ($pw.Length -lt 8) { throw 'bad password file' }

# ---- disk and VM
& "$vmw\vmware-vdiskmanager.exe" -c -s 80GB -a lsilogic -t 0 "$dir\disk.vmdk" | Out-Null
@(
  '.encoding = "UTF-8"', 'config.version = "8"', 'virtualHW.version = "21"', "displayName = `"delayos-$Name`"",
  'guestOS = "windows9-64"', 'firmware = "efi"', 'uefi.secureBoot.enabled = "TRUE"',
  'numvcpus = "4"', 'cpuid.coresPerSocket = "4"', 'memsize = "8192"', 'mainMem.useNamedFile = "TRUE"',
  'sata0.present = "TRUE"', 'sata0:0.present = "TRUE"', 'sata0:0.fileName = "disk.vmdk"', 'sata0:0.virtualSSD = "1"',
  'sata0:1.present = "TRUE"', 'sata0:1.deviceType = "cdrom-image"', "sata0:1.fileName = `"$WinIso`"", 'sata0:1.startConnected = "TRUE"',
  'sata0:2.present = "TRUE"', 'sata0:2.deviceType = "cdrom-image"', "sata0:2.fileName = `"$dir\cfg.iso`"", 'sata0:2.startConnected = "TRUE"',
  'pciBridge0.present = "TRUE"', 'pciBridge4.present = "TRUE"', 'pciBridge4.virtualDev = "pcieRootPort"', 'pciBridge4.functions = "8"',
  'ethernet0.present = "TRUE"', 'ethernet0.connectionType = "nat"', 'ethernet0.virtualDev = "e1000e"', 'ethernet0.addressType = "generated"',
  'usb.present = "TRUE"', 'ehci.present = "TRUE"', 'usb_xhci.present = "TRUE"',
  'svga.autodetect = "FALSE"', 'svga.maxWidth = "1280"', 'svga.maxHeight = "800"', 'svga.vramSize = "16777216"',
  'RemoteDisplay.vnc.enabled = "TRUE"', "RemoteDisplay.vnc.port = `"$Port`"", 'msg.autoAnswer = "TRUE"', 'tools.syncTime = "TRUE"'
) | Set-Content -Encoding UTF8 $vmx
"created $vmx"
if ($NoStart) { return }

$deadline = (Get-Date).AddMinutes(60)
while (([math]::Round((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB, 1)) -le $MinFreeGB) {
    if ((Get-Date) -gt $deadline) { throw "host free RAM stayed under $MinFreeGB GB" }
    Start-Sleep 120
}
& "$vmw\vmrun.exe" -T ws start $vmx nogui
# "Press any key to boot from CD or DVD": keys for the first 40 seconds
$vnc = Join-Path $PSScriptRoot '..\..\tools\vm\vnc.exe'
for ($i = 0; $i -lt 20; $i++) { Start-Sleep 2; & $vnc type $Port '{enter}' '' 2>$null | Out-Null }
"started; Windows setup runs unattended (about 20-40 minutes), VNC 127.0.0.1:$Port"
