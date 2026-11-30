@echo off
rem Test VM only, first logon (autounattend.xml): VMware Tools for vmrun guest operations,
rem UAC without prompts for the test account (the app's manifest requires administrator),
rem no sleep. %1 = the config CD drive.
set CFG=%1
echo %date% %time% firstlogon >> C:\wintest-setup.log
powercfg /change standby-timeout-ac 0
powercfg /change monitor-timeout-ac 0
reg add HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System /v ConsentPromptBehaviorAdmin /t REG_DWORD /d 0 /f >> C:\wintest-setup.log
reg add HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System /v PromptOnSecureDesktop /t REG_DWORD /d 0 /f >> C:\wintest-setup.log
start /wait %CFG%\tools\setup.exe /S /v "/qn REBOOT=R ADDLOCAL=ALL"
echo %date% %time% tools rc=%errorlevel% >> C:\wintest-setup.log
shutdown /r /t 10 /c "wintest: VMware Tools installed"
