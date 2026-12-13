# 하는 일: 테스트 VM에 HTTP 에이전트(agent.py)를 심고 명령 실행·파일 전송을 해요 (vm.ps1).
# 부르는 곳: tools/vm/autotest.ps1, 개발자가 직접 (docs/en/developer-guide.md).
# Helper for DelayOS test VMs (live session or installed system) on the VMware NAT network.
# The live session has no password, so vmrun guest operations do not work there: a tiny HTTP agent
# (agent.py, root, port 8000) is typed into a terminal through VNC once, then commands go over HTTP.
#   vm.ps1 boot   -Port 5911                      type the agent into a Konsole on the desktop (VNC)
#   vm.ps1 ip     -Vmx C:\...\test\uefi\uefi.vmx  the guest's IP address (VMware Tools)
#   vm.ps1 sh     -Ip 192.168.x.y -Cmd "uname -r"
#   vm.ps1 put    -Ip ... -Src C:\file -Dst /tmp/file
#   vm.ps1 get    -Ip ... -Src /tmp/file -Dst C:\file
#   vm.ps1 shot   -Port 5911 -Dst C:\x.png
#   vm.ps1 type   -Port 5911 -Cmd "text{enter}"   keys: {enter} {tab} {esc} {up} {down} {f2} {ctrl+alt+t} {wait500}
# In the guest, "asuser <command>" (tools/vm/asuser, put it in /usr/local/bin) runs a command in the
# desktop user's Plasma session. -VncPass: the VNC password given to testvm.ps1 (default $env:DELAYOS_VNC_PASS).
param([string]$Action, [string]$Ip, [int]$Port = 5911, [string]$Cmd, [string]$Src, [string]$Dst, [string]$Vmx,
      [string]$VncPass = $env:DELAYOS_VNC_PASS)
$vnc = Join-Path $PSScriptRoot 'vnc.exe'      # build it once: csc.exe /nologo /out:vnc.exe vnc.cs  (.NET Framework 4)
switch ($Action) {
  'boot' {
    $py = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'agent.py')) -replace "`r", ''
    $typed = "cat > /tmp/agent.py <<'EOF'{enter}" + (($py.TrimEnd("`n") -split "`n" | ForEach-Object { $_ + '{enter}' }) -join '') + "EOF{enter}" +
             "sudo -b python3 /tmp/agent.py >/dev/null 2>&1; ip -4 -br a | grep -v lo{enter}"
    & $vnc type $Port "{esc}{wait300}{ctrl+alt+t}{wait3500}" $VncPass
    & $vnc type $Port $typed $VncPass
  }
  'ip'   { & 'C:\Program Files (x86)\VMware\VMware Workstation\vmrun.exe' -T ws getGuestIPAddress $Vmx }
  'sh'   { $r = Invoke-WebRequest "http://$($Ip):8000/" -Method Post -Body ([Text.Encoding]::UTF8.GetBytes($Cmd)) -UseBasicParsing -TimeoutSec 1900
           if ($r.Content -is [byte[]]) { [Text.Encoding]::UTF8.GetString($r.Content) } else { $r.Content } }
  'put'  { Invoke-WebRequest "http://$($Ip):8000$Dst" -Method Put -InFile $Src -UseBasicParsing -TimeoutSec 600 | Out-Null; "put $Dst" }
  'get'  { Invoke-WebRequest "http://$($Ip):8000$Src" -OutFile $Dst -UseBasicParsing -TimeoutSec 600; "got $Dst" }
  'shot' { & $vnc shot $Port $Dst $VncPass }
  'type' { & $vnc type $Port $Cmd $VncPass }
}