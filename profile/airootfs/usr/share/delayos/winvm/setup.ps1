# Delay Engine Windows VM: runs once at the first sign-in (autounattend.xml FirstLogonCommands), from the setup stick.
# Allows RemoteApp for any program, keeps the VM awake, installs the app-list task, then tells DelayOS it is ready
# (a line on COM1, which QEMU writes to ~/.local/share/delay/winvm/serial.log).
param([string]$Src = "$PSScriptRoot")
$ErrorActionPreference = 'SilentlyContinue'
$ts = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Terminal Server\TSAppAllowList'
New-Item -Path $ts -Force | Out-Null
Set-ItemProperty -Path $ts -Name fDisabledAllowList -Type DWord -Value 1
$pol = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows NT\Terminal Services'
New-Item -Path $pol -Force | Out-Null
Set-ItemProperty -Path $pol -Name fAllowUnlistedRemotePrograms -Type DWord -Value 1
Set-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' -Name fDenyTSConnections -Type DWord -Value 0
Enable-NetFirewallRule -DisplayGroup '@FirewallAPI.dll,-28752'
Set-LocalUser -Name delay -PasswordNeverExpires $true
# no sleep, no hibernation file, no screen saver lock inside the VM (DelayOS pauses the whole VM instead)
powercfg /change standby-timeout-ac 0; powercfg /change monitor-timeout-ac 0; powercfg /hibernate off
Set-ItemProperty -Path 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon' -Name EnableFirstLogonAnimation -Type DWord -Value 0
$dst = "$env:ProgramData\DelayOS"
New-Item -ItemType Directory -Path $dst -Force | Out-Null
Copy-Item "$Src\apps.ps1" "$dst\apps.ps1" -Force
$act = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$dst\apps.ps1`""
$trg = @((New-ScheduledTaskTrigger -AtStartup), (New-ScheduledTaskTrigger -Once -At (Get-Date) -RepetitionInterval (New-TimeSpan -Minutes 15)))
Register-ScheduledTask -TaskName 'DelayOS app list' -Action $act -Trigger $trg -User 'SYSTEM' -RunLevel Highest -Force | Out-Null
& "$dst\apps.ps1"
$p = New-Object System.IO.Ports.SerialPort 'COM1', 115200
$p.Open(); $p.Write("DELAYOS-WINVM-READY`n"); $p.Close()
