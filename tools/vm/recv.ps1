# 하는 일: 테스트 VM이 curl로 올리는 파일을 받는 작은 수신기예요 (recv.ps1).
# 부르는 곳: 부르는 곳을 찾지 못함 (개발자가 직접 실행하는 도구, run by hand).
# Tiny upload receiver for test VMs on the VMware NAT network.
#   In the VM:  curl -T file http://<host address on the NAT network>:8765/name
# -Listen: the host's address on the VMware NAT network (ipconfig, adapter VMnet8).
param([Parameter(Mandatory)][string]$Listen, [int]$Port = 8765, [string]$Out = "$env:USERPROFILE\DelayOS-vm\test\inbox")
New-Item -ItemType Directory -Force $Out | Out-Null
$l = [System.Net.Sockets.TcpListener]::new([System.Net.IPAddress]::Parse($Listen), $Port)
$l.Start(); Write-Output "listening"
while ($true) {
    $c = $l.AcceptTcpClient()
    try {
        $s = $c.GetStream(); $ms = New-Object IO.MemoryStream; $last = 0
        while ($true) { $b = $s.ReadByte(); if ($b -lt 0) { break }; $ms.WriteByte([byte]$b); $last = (($last -shl 8) -bor $b) -band 0xFFFFFFFF; if ($last -eq 0x0D0A0D0A) { break } }
        $lines = [Text.Encoding]::ASCII.GetString($ms.ToArray()) -split "`r`n"
        $method, $path, $null = $lines[0] -split ' '
        $len = 0L; $expect = $false
        foreach ($ln in $lines) { if ($ln -match '^Content-Length:\s*(\d+)') { $len = [long]$Matches[1] }; if ($ln -match '^Expect:\s*100-continue') { $expect = $true } }
        if ($expect) { $h = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 100 Continue`r`n`r`n"); $s.Write($h, 0, $h.Length) }
        $name = [IO.Path]::GetFileName($path); if (-not $name) { $name = 'upload.bin' }
        $fs = [IO.File]::Create((Join-Path $Out $name)); $buf = New-Object byte[] 1MB; $left = $len
        while ($left -gt 0) { $n = $s.Read($buf, 0, [Math]::Min($buf.Length, $left)); if ($n -le 0) { break }; $fs.Write($buf, 0, $n); $left -= $n }
        $fs.Close()
        $ok = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 201 Created`r`nContent-Length: 2`r`nConnection: close`r`n`r`nok")
        $s.Write($ok, 0, $ok.Length)
        Write-Output "$(Get-Date -f HH:mm:ss) got $name ($len bytes)"
    } catch { Write-Output "err $_" } finally { $c.Close() }
}
