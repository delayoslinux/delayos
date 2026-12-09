# 하는 일: ISO와 .sha256 을 dl.delayos.org (Cloudflare R2 버킷 delayos-dl)의 버전 폴더에 올려요.
# 부르는 곳: 손으로 실행 (VM 설치 테스트가 끝난 뒤, sf-upload.ps1 과 같이).
# Uploads delayos-<Version>-<Flavor>-x86_64.iso and its .sha256 from this PC (C:\Users\...\BrookOS-vm\out) to R2 with
# the S3 keys in r2-token.txt (fields access_key_id, secret_access_key, endpoint); curl signs the requests (SigV4).
# Nothing is printed from the key file. One PUT per file (R2 takes up to 5 GB in one PUT; an ISO is about 2.7 GB).
#   r2-upload.ps1 -Version 2026.12.09 -Flavor global
#   r2-upload.ps1 -Version 2026.12.09 -Flavor ko
param([Parameter(Mandatory)][string]$Version, [Parameter(Mandatory)][ValidateSet('global','ko')][string]$Flavor,
      [string]$Out = "$env:USERPROFILE\BrookOS-vm\out", [string]$Bucket = 'delayos-dl',
      [string]$Token = "$env:USERPROFILE\Documents\delayos-keys\delayos-keys\r2-token.txt")
$ErrorActionPreference = 'Stop'
$t = @{}
Get-Content $Token | ForEach-Object { if ($_ -match '^\s*([^=:]+?)\s*[=:]\s*(.+)$') { $t[$Matches[1]] = $Matches[2].Trim() } }
foreach ($k in 'access_key_id', 'secret_access_key', 'endpoint') { if (-not $t[$k]) { throw "r2-token.txt has no $k" } }
$ep = $t['endpoint'].TrimEnd('/'); $auth = "$($t['access_key_id']):$($t['secret_access_key'])"
$iso = "delayos-$Version-$Flavor-x86_64.iso"
foreach ($f in $iso, "$iso.sha256") { if (-not (Test-Path "$Out\$f")) { throw "missing: $Out\$f" } }
# the copy here must be the tested one: its hash against its .sha256
$want = ((Get-Content "$Out\$iso.sha256" -TotalCount 1) -split '\s+')[0]
if ((Get-FileHash "$Out\$iso" -Algorithm SHA256).Hash.ToLower() -ne $want) { throw "$iso does not match its .sha256" }
foreach ($f in $iso, "$iso.sha256") {
  $code = curl.exe -s -o NUL -w "%{http_code}" --aws-sigv4 "aws:amz:auto:s3" --user $auth -T "$Out\$f" "$ep/$Bucket/$Version/$f"
  if ($code -ne '200') { throw "upload of $f failed: HTTP $code" }
  "uploaded $f"
}
# check what the public address serves
$pub = curl.exe -s -m 30 "https://dl.delayos.org/$Version/$iso.sha256"
if (($pub -split '\s+')[0] -ne $want) { throw "https://dl.delayos.org/$Version/$iso.sha256 does not serve the new hash yet" }
"https://dl.delayos.org/$Version/$iso  ok"
