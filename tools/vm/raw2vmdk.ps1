# 하는 일: raw 디스크 이미지를 VMware가 붙일 수 있게 .vmdk 설명 파일로 감싸요 (raw2vmdk.ps1).
# 부르는 곳: 개발자가 직접 실행해요 (usbsim.sh 다음, testvm.ps1 -Stick 앞 단계).
# Wraps a raw disk image (a "USB stick" made by usbsim.sh) in a VMware descriptor so that a test VM
# can attach it as a disk: writes <image>.vmdk next to the image (monolithicFlat, nothing is copied).
#   raw2vmdk.ps1 C:\Users\...\test\media\stick-fat32.img     ->  ...\stick-fat32.img.vmdk
param([Parameter(Mandatory)][string]$Image)
$f = Get-Item $Image
if ($f.Length % 512) { throw "$Image is not a multiple of 512 bytes" }
$sectors = $f.Length / 512
$cyl = [Math]::Min(16383, [Math]::Floor($sectors / (255 * 63)))
$out = "$($f.FullName).vmdk"
@"
# Disk DescriptorFile
version=1
CID=fffffffe
parentCID=ffffffff
createType="monolithicFlat"

RW $sectors FLAT "$($f.Name)" 0

ddb.adapterType = "lsilogic"
ddb.geometry.cylinders = "$cyl"
ddb.geometry.heads = "255"
ddb.geometry.sectors = "63"
ddb.virtualHWVersion = "21"
"@ | Set-Content $out -Encoding ASCII
$out
