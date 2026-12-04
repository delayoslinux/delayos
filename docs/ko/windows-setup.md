# DelayOS 설치 도우미 (Windows용 `DelayOS-Setup.exe`)

Windows에서 실행해 **몇 번만 누르면** DelayOS를 Windows 옆에 설치하는 앱입니다. USB 설치 디스크 만들기, ISO 내려받기도 됩니다.
소스는 [`windows-setup/`](../../windows-setup), 설치 USB 쪽 자동 설치는 `profile/airootfs/usr/local/bin/delay-autoinstall`입니다.

## 쓰는 사람을 위해

### 무엇을 하나

1. **시작**: "이 PC에 DelayOS 설치" / "USB 설치 디스크 만들기" / "ISO 파일만 내려받기"
2. **설치 방식**: 전체(추천) 또는 최소. 설치 USB의 설치 프로그램에서 고르는 것과 같은 결과입니다(`DELAYOS_SOFTWARE=minimal`).
3. **설치 위치**
   - **Windows 옆에**: 슬라이더로 DelayOS 크기를 정합니다. 최소 20 GB(최소 설치 15 GB), 기본 80 GB(최소 설치 40 GB).
     최대는 Windows가 허락하는 만큼(`Get-PartitionSupportedSize`) − 1 GB, 그리고 C:에 빈 공간이 20 GB 또는 C: 크기의 10 % 이상 남는 만큼입니다.
   - **다른 드라이브**: Windows가 없는 디스크의 빈(할당되지 않은) 공간이나 초기화되지 않은 빈 디스크. Windows 디스크, USB 장치,
     MBR 디스크, Windows 파티션(복구 파티션 포함)이 있는 디스크는 목록에 나오지만 고를 수 없습니다. **기존 파티션은 지우지 않습니다.**
4. **확인**: 할 일을 순서대로 보여 줍니다. BitLocker, 빠른 시작, Secure Boot 안내와 "백업했습니다" 확인이 있습니다.
5. **준비**: ISO 내려받기(이어받기, sha256 확인) → C: 줄이기 → 설치 파일 파티션 → 파일 복사와 확인 → 부팅 항목.
6. **다시 시작**: 그다음은 저절로 진행됩니다. 설치 화면에서 사용자 이름과 암호를 정하면, 끝난 뒤 DelayOS로 다시 시작하고 환영 앱이 열립니다.

20~40분쯤 걸립니다(대부분 다시 시작한 뒤의 복사와 앱 설치).

### SmartScreen 경고

`DelayOS-Setup.exe`는 아직 코드 서명이 없습니다. 처음 실행하면 "Windows의 PC 보호" 창이 나옵니다:
**추가 정보 → 실행**을 누르세요. 공식 배포 파일인지는 함께 게시된 `DelayOS-Setup.exe.sha256`과 비교해 확인합니다
(PowerShell: `Get-FileHash .\DelayOS-Setup.exe`). 관리자 권한을 묻는 창(UAC)도 나옵니다. 파티션과 부팅 항목을 바꾸기 때문입니다.

### BitLocker

C:에 BitLocker가 켜져 있으면(WMI `Win32_EncryptableVolume`, 없으면 `manage-bde -status`로 확인) 확인 화면에서 고릅니다.

- **일시 중지(기본, 권장)**: `manage-bde -protectors -disable C: -RebootCount 3`. Windows가 세 번 시작하면 저절로 다시 켜집니다.
  디스크는 계속 암호화되어 있습니다. DelayOS는 C:를 읽거나 쓰지 않습니다.
- 일시 중지하지 않으려면 **복구 키 보기**로 48자리 복구 키를 보고 적어 둔 뒤 "적어 두었습니다"를 체크해야 진행됩니다.
  복구 키는 기록 파일에 남기지 않습니다.

### 빠른 시작

Windows의 "빠른 시작"이 켜져 있으면 끄기를 권합니다(기본 체크). 끄면 `HiberbootEnabled=0`이 되고, 되돌리기를 하면 원래 값으로 돌아갑니다.

### Secure Boot

끄지 않아도 됩니다. ISO의 서명된 shim과 GRUB으로 시작합니다([secure-boot.md](secure-boot.md)).
그 PC에서 처음이라면 다시 시작한 직후 파란 화면이 한 번 나옵니다:
**Enter → 아무 키 → Enroll key from disk → DELAYSETUP → `delayos-general-ca.cer` → Continue → Yes → Reboot.**
Secure Boot가 켜진 PC에서는 이 재시작 뒤에도 설치가 이어지도록 'DelayOS 설치' 항목을 부팅 순서 맨 앞에 둡니다(설치가 끝나거나 실패하면 DelayOS 쪽에서 지움).

### 설치 전에 Windows가 다시 열렸다면

로그인하면 설치 도우미가 저절로 열립니다(작업 스케줄러 `DelayOS-Setup`, 로그온 시 관리자 권한). 설치 USB 쪽이 남긴 보고(`delayos-autoinstall-result.txt`)를 보여 주고,
**다시 시작해서 설치**(같은 한 번 부팅 항목) 또는 **모두 되돌리기**를 고를 수 있습니다.
PC가 그 항목을 건너뛰고 Windows로 바로 시작한다면 펌웨어 부팅 메뉴(F12/F11/F8/Esc)에서 **DelayOS 설치**를 고르세요.

### 제거 (DelayOS를 지우고 공간을 Windows로 돌려주기)

자동으로 하지 않습니다. 파티션을 지우는 일은 되돌릴 수 없어서, 사용자가 디스크 관리에서 크기와 위치를 보고 직접 합니다.
설치 도우미 첫 화면의 "DelayOS를 지우고 공간을 Windows로 되돌리려면"에도 같은 안내가 있습니다.

1. DelayOS의 필요한 파일을 USB나 클라우드로 옮깁니다(Windows는 DelayOS의 btrfs를 읽지 못합니다).
2. `diskmgmt.msc` → C: **바로 뒤**의 DelayOS 파티션(파일 시스템 표시 없음)과, 있으면 그 뒤의 2 GB 복구 파티션(DELAYOS-RE)을 **볼륨 삭제**.
   설치 도우미로 설치했다면 EFI 파티션의 `EFI\DelayOS\installed-by-setup.txt`에 DelayOS 파티션의 PARTUUID가 적혀 있습니다
   (`Get-Partition | Select DiskNumber,PartitionNumber,Guid,Size`와 비교).
3. C: → **볼륨 확장**으로 빈 공간을 합칩니다.
4. 관리자 명령 프롬프트: `mountvol S: /s` → `rmdir /s /q S:\EFI\DelayOS` → `mountvol S: /d`
5. `bcdedit /enum firmware`에서 설명이 `DelayOS`, `DelayOS Recovery`인 항목의 `{GUID}`로 `bcdedit /delete {GUID}`.

Windows의 부트 관리자는 DelayOS를 거치지 않으므로 이 과정에서 Windows 시작은 바뀌지 않습니다.
'다른 드라이브'에 설치했다면 그 디스크의 DelayOS 파티션(과 설치 도우미가 만든 EFI 파티션)만 지우면 됩니다.

### 기록

모든 동작은 `%ProgramData%\DelayOS-Setup\log.txt`에 남습니다(실행한 명령, 출력, 종료 코드).
같은 폴더에 `state.json`(되돌리기용 작업 기록), `bcd-backup-*`(바꾸기 전 부팅 설정 전체, `bcdedit /import`로 복원 가능)이 있습니다.
설치 USB 쪽 기록은 설치된 DelayOS의 `/var/log/delay-autoinstall.log`(실패하면 DELAYSETUP의 `delayos-autoinstall-result.txt`와 `/run/delay-autoinstall/log.txt`)입니다.

## 어떻게 동작하나

```
Windows (DelayOS-Setup.exe, 관리자)                     다시 시작                    설치 USB 이미지 (DELAYSETUP에서 부팅)
──────────────────────────────────────                 ─────────                    ─────────────────────────────────────────
Probe: Get-Disk/Get-Partition,                                                       펌웨어 BootNext ─► shim ─► 서명된 GRUB
       Get-PartitionSupportedSize, ESP,                                              ─► EFI\DelayOS\grub.cfg (delay.autoinstall=1 …)
       BitLocker(WMI+manage-bde), 빠른 시작,                                          ─► archiso 라이브 시스템 (copytoram=n)
       UEFI/Secure Boot                                                              delay-autoinstall.service  (root, 검사·설치)
Planner (순수 함수, 단위 테스트)                                                      delay-autoinstall-ui      (전체 화면, 계정 입력)
ISO 내려받기 + sha256                                                                  └ delay-deploy apply airootfs.sfs (기존 도구)
Resize-Partition C:  ─┐                                                                  └ delay-postinstall (DELAYOS_SOFTWARE)
New-Partition DELAYSETUP (FAT32) ─┤ state.json에 단계마다 기록                         └ 로캘/시간대/계정, delay-winsetup sb-install,
ISO 파일 복사 + airootfs.sha512 확인                                                       delay-snapshot factory, 첫 부팅 정리 예약
grub.cfg 패치 + delayos-autoinstall.conf                                             ─► 다시 시작 ─► DelayOS
bcdedit /copy {bootmgr} → path \EFI\BOOT\BOOTX64.EFI                                     delay-autoinstall-finalize.service:
       → {fwbootmgr} displayorder, bootsequence                                         DELAYSETUP 삭제, DelayOS 파티션·btrfs 확장,
schtasks DelayOS-Setup (Windows가 먼저 열렸을 때)                                         복구 파티션(delay-deploy recovery create)
```

디스크 배치("Windows 옆에"). C:가 줄어든 자리만 씁니다. C: 뒤의 Windows 복구 파티션은 그대로입니다.

```
설치 전:   | EFI | MSR | C: ................................................ | WinRE |
준비 후:   | EFI | MSR | C: .................... | (빈 공간: DelayOS) | DELAYSETUP | WinRE |
설치 후:   | EFI | MSR | C: .................... | DelayOS (btrfs)    | DELAYSETUP | WinRE |
첫 부팅 후: | EFI | MSR | C: .................... | DelayOS ........................| DELAYOS-RE | WinRE |
```

### Windows 쪽 (`windows-setup/`)

| 파일 | 내용 |
|---|---|
| `DelayOS.Setup/Core/Planner.cs` | 크기 계산, 디스크 고르기, 배치 불변식(`Validate`). Windows API 없음 → 단위 테스트 |
| `DelayOS.Setup/Core/BootFiles.cs` | 커널 인수, `grub.cfg`/systemd-boot 항목 패치, 계획 파일 형식, 체크섬 파일 읽기 |
| `DelayOS.Setup/Platform/Probe.cs` | PC 정보 (PowerShell 저장소 cmdlet → JSON) |
| `DelayOS.Setup/Platform/Preparer.cs` | 준비 단계와 되돌리기. 단계마다 `Journal`(`state.json`)에 먼저 기록 |
| `DelayOS.Setup/Platform/Downloader.cs` | HTTP Range 이어받기(`*.part`), sha256 |
| `DelayOS.Setup/Platform/UsbWriter.cs` | USB에 이미지 쓰기(볼륨 잠금·분리, 쓰기, 다시 읽어 sha256 비교) |
| `DelayOS.Setup/UI/*` | WPF 마법사(코드로 만든 화면, 둥근 유리 스타일, 강조색 #4D6BFE) |
| `DelayOS.Setup.Tests/` | 계획 로직 테스트(패키지 의존성 없음, 오프라인) |

준비 단계에서 지키는 것:

- 바꾸는 기존 파티션은 **C: 하나**, 방법은 Windows의 `Resize-Partition`뿐입니다. 바로 전에 `Get-PartitionSupportedSize`를 다시 묻고,
  C:의 위치·크기가 계획을 세울 때와 같은지 확인합니다. 다른 파티션은 읽기만 합니다.
- 새 파티션은 계획한 오프셋·크기와 정확히 같은지 확인하고, 되돌릴 때도 **이 앱이 만든 GUID + 같은 위치·크기**인 파티션만 지웁니다.
- 실패하거나 취소하면 기록한 단계를 거꾸로 되돌립니다: 예약 작업 → 한 번 부팅 → 부팅 항목 → 빠른 시작 → BitLocker → DELAYSETUP → C: 크기.
  되돌리지 못한 것이 있으면 이름을 알려 주고 기록 파일 위치를 보여 줍니다. 앱이 죽어도 `state.json`이 남아 다음 실행 때 되돌릴 수 있습니다.
- 부팅 항목은 `bcdedit /copy {bootmgr}`로 만든 펌웨어 항목입니다. Windows 부트 관리자 자체(`{bootmgr}`)와 기존 순서는 바꾸지 않고(Secure Boot가 켜진 PC만 새 항목을 맨 앞에),
  바꾸기 전에 `bcdedit /export`로 전체를 백업합니다. 같은 방식을 Windows 전환 도우미(`winboot/windows/agent.ps1`)도 씁니다.
- "다른 드라이브"에서 디스크가 초기화되지 않은(RAW) 경우에만 `Initialize-Disk -PartitionStyle GPT`를 하고, 그 뒤의 실제 파티션 표로 계획을 다시 세웁니다.
- USB 만들기는 BusType이 USB/SD/MMC이고 Windows가 없는 2 TB 이하 장치만 보여 주고, 쓰기 직전에 같은 장치(UniqueId, 크기)인지 다시 확인합니다.

### 설치 USB 쪽 (`delay-autoinstall`)

커널 인수: `delay.autoinstall=1 delay.autoinstall.mode=full|minimal delay.autoinstall.target=beside-windows|other-disk delay.autoinstall.lang=ko_KR.UTF-8 systemd.wants=delay-autoinstall.service`
(설치 도우미가 DELAYSETUP의 `EFI\DelayOS\grub.cfg`에서 라이브 시스템을 시작하는 `linux` 줄 끝에 붙임).

계획 파일 `DELAYSETUP:\delayos-autoinstall.conf` (KEY=VALUE, ASCII):

| 키 | 뜻 |
|---|---|
| `DELAYOS_AUTOINSTALL` | `1` |
| `MODE`, `TARGET` | 커널 인수와 같아야 함 |
| `STAGING_PARTUUID`, `STAGING_OFFSET`, `STAGING_SIZE` | DELAYSETUP 파티션(GPT 파티션 GUID, 바이트) |
| `DISK_GUID`, `DISK_SIZE` | 디스크의 GPT GUID |
| `ROOT_START`, `ROOT_END`, `ROOT_MIN_BYTES` | DelayOS에 줄 빈 공간(바이트). `ROOT_END` = `STAGING_OFFSET` |
| `LANG`, `TIMEZONE`, `HOSTNAME` | `ko_KR.UTF-8`, `Asia/Seoul`, `delayos-pc` (Calamares 설정과 같음) |

`delay-autoinstall run`이 **아무것도 쓰지 않고 거부**하는 경우(한국어 오류를 화면에 표시하고 DELAYSETUP에 결과 파일을 남김):
UEFI가 아님 / 부팅한 볼륨이 계획의 PARTUUID·레이블 `DELAYSETUP`·FAT가 아님 / 디스크가 GPT가 아니거나 GUID가 다름 /
DELAYSETUP의 위치가 계획과 다름 / DELAYSETUP **바로 앞의 빈 공간**이 `ROOT_END`에서 끝나지 않거나 `ROOT_START`보다 1 MiB 넘게 늦게 시작하거나
최소 크기(전체 20 GB, 최소 15 GB)보다 작음 / Windows 옆 설치인데 그 디스크에 EFI 파티션이 없거나 빈 공간이 24 MB 미만.
즉 설치하는 곳은 **설치 도우미가 표시한(DELAYSETUP 바로 앞) 빈 공간 하나뿐**입니다.

설치 순서: (EFI 파티션이 없는 다른 디스크면 512 MB EFI 파티션) → 빈 공간 전체에 파티션 `DelayOS` → btrfs →
`DELAYOS_SOFTWARE=<mode> delay-deploy --force apply /run/archiso/bootmnt/arch/x86_64/airootfs.sfs <파티션> --esp <EFI>`
(라이브 이미지 적용 + `delay-postinstall` + 부트로더) → 로캘·시간대·PC 이름 → 계정(화면에서 받은 이름과 SHA-512 crypt 암호, 그룹은 Calamares `users.conf`와 같음, `%wheel` sudo)
→ `delay-winsetup sb-install`(Secure Boot) → `delay-snapshot factory --refresh`(이 PC 초기화용 사본) → `/etc/delayos/autoinstall.conf`와 첫 부팅 정리 예약
→ 'DelayOS 설치' 펌웨어 항목 삭제 → 10초 뒤 다시 시작. `--force`는 DELAYSETUP(실행 중인 매체)과 같은 디스크라서 필요합니다.
도중에 실패하면 만든 파티션, EFI 파티션에 새로 생긴 `EFI\DelayOS`, 새 펌웨어 항목을 지우고 'DelayOS 설치'를 부팅 순서에서 빼서 다음 시작이 Windows가 되게 합니다.

첫 부팅(`delay-autoinstall finalize`): DELAYSETUP이 계획의 PARTUUID·레이블·계획 파일을 가지고 있고 DelayOS 파티션 **바로 뒤**에 있을 때만 지우고,
DelayOS 파티션을 그 끝까지 늘린 뒤 `btrfs filesystem resize max /`, 이어서 `delay-deploy recovery create /`(2 GB 복구 파티션)와 `recovery loader`.
조건이 하나라도 다르면 아무것도 지우지 않고 기록만 남깁니다.

연결 지점(다른 부분은 바꾸지 않음):

- `profile/airootfs/usr/local/bin/delay-deploy`: `delay-postinstall`에 넘기는 `DELAYOS_SOFTWARE`를 호출한 쪽 값으로(기본 `recommended`, 한 줄).
- 서비스 켜기: 이미지에서는 켜지 않고, 설치 도우미가 붙이는 커널 인수 `systemd.wants=delay-autoinstall.service`가 그 한 번의 부팅에서만 시작합니다(`build.sh`는 바꾸지 않음). 서비스에도 `ConditionKernelCommandLine=delay.autoinstall=1`이 있습니다.
- `packages/delayos-live-only.list`: 새 파일 목록. 서비스 파일은 실행 비트가 없어도 되도록 `python3 …`으로 실행합니다(`profiledef.sh`는 바꾸지 않음).
- 새 파일: `usr/local/bin/delay-autoinstall`, `usr/lib/delayos/autoinstall/{delay-autoinstall-ui,autoinstall.qml}`,
  `etc/systemd/system/delay-autoinstall{,-finalize}.service`, `etc/xdg/autostart/org.delayos.AutoInstall.desktop`.

## ISO는 어디서 받나

아직 **공개된 ISO 내려받기 주소가 없습니다**(`[delayos]` 패키지 저장소만 GitHub 릴리스 `repo-delayos`에 게시, [packaging.md](packaging.md)).
그래서 주소는 설정 값입니다. 기본값은 GitHub "최신 릴리스"의 다음 두 파일입니다.

```
https://github.com/robiox-ui/delayos/releases/latest/download/delayos-x86_64.iso
https://github.com/robiox-ui/delayos/releases/latest/download/delayos-x86_64.iso.sha256
```

릴리스를 만들 때 `build.sh`가 만든 `delayos-YYYY.MM.DD-x86_64.iso`와 `.sha256`을 위 이름으로 올리면 됩니다
(체크섬 파일에 항목이 하나뿐이면 파일 이름이 달라도 그 값을 씁니다). 다른 곳을 쓰려면 실행 파일 옆이나 `%ProgramData%\DelayOS-Setup\`에
`DelayOS-Setup.json`을 둡니다(https만 허용):

```json
{ "IsoUrl": "https://example.org/delayos.iso", "Sha256Url": "https://example.org/delayos.iso.sha256", "AllowUnverifiedLocalIso": true }
```

또는 `DelayOS-Setup.exe --iso-url URL --sha256-url URL`. 가지고 있는 ISO도 쓸 수 있습니다: 같은 폴더의 `<ISO 이름>.sha256`이나 `sha256sums.txt`와 비교하고,
없으면 "확인하지 않은 ISO를 쓰겠습니다"를 체크해야 합니다(sha256은 기록에 남음). 설치 전에 ISO 안에 DelayOS 라이브 파일, UEFI 부팅 설정,
(Secure Boot가 켜진 PC라면) `delayos-general-ca.cer`와 MokManager가 있는지, 4 GB 이상인 파일이 없는지 확인합니다.

## 만들기

```powershell
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1                    # 테스트 + 자체 포함 exe (약 63 MB, .NET 설치 필요 없음)
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1 -Variant small     # 약 0.5 MB, .NET 8 Desktop Runtime 필요
powershell -ExecutionPolicy Bypass -File windows-setup\build.ps1 -Screenshots       # + 데모 화면 PNG
```

- .NET 8 SDK가 필요합니다(`windows-setup/global.json`). 스크립트는 아무것도 설치하지 않습니다. 첫 빌드 때 NuGet이 .NET 런타임 팩을 받습니다.
- **재현 가능한 빌드**: `Deterministic`, `ContinuousIntegrationBuild`, `PathMap`, 매번 `bin/obj`를 지우고 빌드합니다. 같은 SDK로 두 번 깨끗하게 빌드한 exe는 바이트 단위로 같았습니다.
- 출력 폴더 경로를 짧게 두세요. 경로가 260자를 넘는 곳의 exe는 Windows가 실행하지 못합니다(WPF 네이티브 DLL을 불러오지 못하고 종료).
- CI: `.github/workflows/windows-setup.yml` (windows-latest, 테스트, exe, 화면, 아티팩트).
- 화면만 보기: `DelayOS-Setup.exe --demo`(가상의 PC, 아무것도 바꾸지 않음), `--screenshots <폴더>`.

### 코드 서명 (나중에)

저장소에는 키가 없습니다. `build.ps1`이 빌드 뒤 다음 중 하나가 있으면 서명합니다:
`DELAYOS_SIGN_CERT_THUMBPRINT`(인증서 저장소), `DELAYOS_SIGN_PFX` + `DELAYOS_SIGN_PFX_PASSWORD`, `DELAYOS_SIGN_COMMAND`(`{file}` 자리에 exe 경로; Azure Trusted Signing 등),
`DELAYOS_SIGN_TIMESTAMP_URL`(기본 DigiCert). CI에서는 저장소 비밀 `DELAYOS_SIGN_PFX_BASE64`, `DELAYOS_SIGN_PFX_PASSWORD`를 설정하면 그 작업에서만 임시 파일로 씁니다.
EV 인증서가 아니면 SmartScreen 평판이 쌓일 때까지 경고가 계속될 수 있습니다.

## 시험한 것과 하지 못한 것

- 계획 로직: `DelayOS.Setup.Tests` (크기 계산, 디스크 고르기, 배치 불변식, 계획 이후 바뀐 디스크 감지, 2026.11.30 ISO의 실제 `grub.cfg` 패치, 계획 파일, 체크섬 형식, USB 규칙).
- 화면: `--screenshots`로 모든 페이지를 데모 데이터로 그려 확인.
- 설치 USB 쪽(2026.11.30 ISO, VMware UEFI 가상 머신, Secure Boot 끔, 2026-11-30): `windows-setup/linux-test/prepare-disk.sh`로
  설치 도우미가 남기는 디스크를 흉내 냄(ESP · MSR · NTFS "C:" 30 GB · 빈 공간 26 GB · DELAYSETUP 6 GB(ISO 파일, 패치한 grub.cfg, 계획 파일) · WinRE).
  - `region-checks.sh`: 실제 디스크는 OK(26.00 GiB), 디스크 GUID·PARTUUID·DELAYSETUP 위치·빈 공간 안의 파티션·C:가 커진 경우·MBR·크기 부족·끝 위치 불일치는 모두 거부.
  - `efibootmgr`로 DELAYSETUP(EFI 파티션 아님)의 `\EFI\BOOT\BOOTX64.EFI`를 가리키는 한 번 부팅 항목 → 펌웨어가 그 파티션에서 시작, GRUB이 패치한 `grub.cfg`를 읽고
    커널 인수가 그대로 전달됨, archiso가 DELAYSETUP을 `/run/archiso/bootmnt`로 마운트함.
  - 그 라이브 세션에서 `delay-autoinstall.service`(이 ISO에는 아직 없어서 파일을 넣고 시작)와 진행 화면 실행 → 계정 입력(화면 → sudo → `set-account`, SHA-512 해시)
    → 빈 공간에만 `sda6`(DelayOS, 26 GB) 생성, 설치 약 3분, 'DelayOS 설치' 항목 삭제, 다시 시작 → 로그인 화면(Tester) → 환영 앱.
    언어 ko_KR.UTF-8, 시간대 Asia/Seoul, PC 이름 delayos-pc, 그룹 wheel 등. ESP의 Windows 파일(`EFI/Microsoft`, `EFI/Boot/bootx64.efi`)은 그대로.
  - `delay-autoinstall finalize`(이 ISO에는 유닛이 없어 넣고 실행): DELAYSETUP 삭제 → DelayOS 26 → 32 GB → 복구 파티션 2 GB(DELAYOS-RE) → 30 GB, WinRE·NTFS는 그대로, 다시 시작해도 정상 부팅.
  - 이 시험에서 고친 것: `/var/log/delay-autoinstall.log`가 `@log` 하위 볼륨 아래로 가려지던 문제(이제 `@log`를 마운트하고 복사).
- **실제 Windows 11에서 끝까지(2026-11-30)**: Windows 11 Enterprise 평가판 26H2(공식 ISO, sha256 확인), VMware UEFI + **Secure Boot 켬**, 80 GB 디스크
  (EFI 260 MB · MSR · C: 78.7 GB · WinRE 1 GB), DelayOS 2026.11.30 ISO(가지고 있는 파일 + .sha256). 마법사는 VNC로 눌러 진행.
  - 첫 실행에서 ISO를 거부함 → 원인: Windows의 CDFS에는 DelayOS ISO의 진짜 파일 이름이 보이지 않음(Joliet 없음, `VMLINUZ_LINUX_DELAYOS`). → ISO를 직접 읽도록 고침(`Core/IsoImage.cs`, Rock Ridge).
  - 준비: C: 78.7 → 53.5 GB(`Resize-Partition`), DELAYSETUP 5.2 GB, 파일 272개 복사와 airootfs sha512 확인, `bcdedit` 항목 "DelayOS 설치"(Secure Boot라 맨 앞 + bootsequence),
    빠른 시작 끔, 예약 작업. 약 3분. 화면 중간의 "설치하지 않고 모두 되돌리기", 복사 중 "취소" 둘 다 C: 크기·파티션·부팅 항목·빠른 시작·예약 작업을 원래대로 돌려 놓음.
  - 다시 시작 → 펌웨어가 DELAYSETUP의 shim 실행 → `Verification failed` → MokManager: Enroll key from disk → **DELAYSETUP** → `delayos-general-ca.cer` → Yes → Reboot
    → 'DelayOS 설치'가 맨 앞이라 다시 DELAYSETUP으로 시작 → 라이브 세션(Secure Boot 켬), 커널 인수 그대로.
  - 무인 설치 1회차는 **실패**(grub-mkconfig: os-prober가 Windows를 찾자 GRUB의 한국어 번역 `%2$s에서 %1$s 발견`을 bash printf가 거부). 실패 처리는 그대로 동작:
    만든 파티션, ESP의 `EFI/DelayOS`, 새 펌웨어 항목을 지우고 Windows를 부팅 순서 맨 앞으로, DELAYSETUP에 결과 파일. → `delay-grub-ko`가 `LC_MESSAGES=C.UTF-8`을 내보내도록 고침
    (Calamares의 한국어 이중 부팅 설치도 같은 원인으로 실패했을 것).
  - 2회차(고친 파일은 `DELAY_AUTOINSTALL_OVERLAY`로 얹음) 성공: 20 GB 빈 공간에만 설치, 계정은 진행 화면에서, Secure Boot 체인 설치(`SB_MOK=enrolled`), GRUB 메뉴에 Windows 항목,
    다시 시작 → DelayOS(Secure Boot 켬) 로그인 → 환영 앱. 첫 부팅 정리: DELAYSETUP 삭제, DelayOS 20 → 25.2 GB(복구 파티션은 30 GB 미만이라 만들지 않음).
  - Windows로 다시 시작(BootNext) → 예약 작업이 도우미를 열어 "DelayOS가 설치되었습니다" → 확인으로 BCD 항목과 예약 작업 정리.
    미리 만든 파일 50 MB와 `ntoskrnl.exe`, `winload.efi`의 sha256이 그대로이고 `Repair-Volume -Scan`은 오류 없음. WinRE 파티션도 그대로.
  - USB 만들기: 가상 USB 디스크(16 GB)만 후보로 나옴(내장 디스크 두 개는 안 나옴) → 확인 창 → 쓰기 후 다시 읽은 sha256이 ISO와 같음. 이 시험에서 쓰기·읽기 중 창이 멈추던 문제를 고침.
  - BitLocker(TPM 없는 VM이라 암호 보호기 + 복구 키로 켬): 감지, "복구 키 보기"(기록 파일에는 남지 않음 확인), "다른 드라이브"(RAW 40 GB → GPT 초기화, Windows가 만든 MSR 뒤로 다시 계획)
    준비에서 `Protection Off (3 reboots left)`, 되돌리기에서 `Protection On`으로 돌아옴. C:가 줄어든 뒤에는 "Windows 옆에"가 공간 부족으로 막히고 이유를 보여 줌.
  - 80 GB 디스크에서 "전체"의 최소 30 GB가 맞지 않아 최소 크기를 20 GB(전체)/15 GB(최소)로 낮춤(설치 직후 실제 사용량 8.5/6.5 GiB).
- **2026.12.01 ISO로 다시, 손으로 넣은 것 없이 끝까지(2026-12-01)**: 새로 설치한 Windows 11 Enterprise 평가판 26H2 VM(UEFI, Secure Boot 켬, 80 GB), 이 저장소에서 새로 빌드한 `DelayOS-Setup.exe`,
  "최소" 구성, "Windows 옆에" 21 GB.
  - 다시 시작 → MokManager(DELAYSETUP → `delayos-general-ca.cer`) → 라이브 세션이 열리자 **`systemd.wants=delay-autoinstall.service`가 서비스와 진행 화면을 저절로 시작함**
    (아무것도 손으로 넣지 않음). 진행 화면에서 계정을 넣자 설치가 끝났고, 다시 시작하면 DelayOS(Secure Boot 켬, `SB_MOK=enrolled`)로 로그인됨.
  - "최소" 구성의 결과: `/var/lib/delay/edition` = `minimal`, `/etc/delay/mode.conf` = `MODE=minimal`, `delay-perfmode get` = minimal, 실패한 유닛 0개.
  - `grub-mkconfig`(os-prober가 Windows를 찾는 경우, `delay-grub-ko`의 `LC_MESSAGES=C.UTF-8`)가 한국어 환경에서 성공하고 GRUB 메뉴에 Windows 항목이 있음.
    Calamares의 한국어 이중 부팅 설치(같은 Windows VM, "함께 설치")도 성공하고 GRUB 메뉴에 DelayOS와 Windows가 함께 나오며 둘 다 부팅됨.
  - Windows로 다시 시작하면 도우미가 "DelayOS가 설치되었습니다"를 보여 주고, 확인 뒤 BCD 항목과 예약 작업이 사라짐. 미리 만든 파일 50 MB, `ntoskrnl.exe`, `winload.efi`의
    sha256이 그대로이고 `Repair-Volume -Scan`은 오류 없음. Calamares 쪽(NTFS를 줄인 뒤)도 같은 sha256.
  - 시험하면서 본 것: 스냅숏(메모리 포함)으로 되돌린 Windows가 첫 종료에서 "Updates are underway"로 약 85분 걸림(Windows 쪽 문제, DelayOS와 무관). 시험용 VM은 꺼진 상태에서 스냅숏을 찍는 것이 낫습니다.
- 확인하지 못한 것:
  - "다른 드라이브"의 리눅스 쪽(그 디스크에 EFI 파티션을 새로 만드는 경로), 실제 PC 펌웨어, TPM이 있는 BitLocker(이 VM은 vTPM이 없음), 만든 USB로 실제 부팅.

## 시험용 Windows VM

`C:\Users\asdf\BrookOS-vm\test\wintest\wintest.vmx` (꺼 둔 상태로 보관). 만들기: `windows-setup\vmtest\new-wintest.ps1 -WinIso <Windows 11 평가판 ISO>`.
UEFI + Secure Boot, 4 vCPU, 8 GB, SATA 80 GB(+ 빈 SATA 40 GB `otherdisk.vmdk`, USB 16 GB `usbstick.vmdk`), vTPM 없음(Workstation은 암호화한 VM에만 붙임; 설치는 LabConfig로 TPM 검사를 건너뜀),
VMware Tools, 계정 `tester`(관리자, UAC 확인 없음, 자동 로그인), VNC 127.0.0.1:5938. 암호는 `.vmx` 옆의 `vm-pass.txt`(저장소에는 없음). 공유 폴더 `iso`(호스트 `BrookOS-vm\iso`).
게스트 명령: `windows-setup\vmtest\wguest.ps1 ps -Cmd "..."` / `put` / `get` / `gui`. 마법사는 `gui -Cmd C:\Windows\explorer.exe -ProgArgs C:\DelayOS\DelayOS-Setup.exe`로 엽니다
(관리자 manifest 때문에 직접 실행은 안 됨).
현재 상태: Windows 옆에 DelayOS(20 GB → 25.2 GB, Secure Boot 체인, DelayOS 키 MOK 등록됨)가 설치되어 있고 펌웨어 부팅 순서는 DelayOS가 먼저입니다. Windows로 시작하려면 DelayOS에서
`sudo efibootmgr -n <Windows Boot Manager 번호>` 후 다시 시작하거나, 펌웨어 부팅 메뉴를 씁니다. BitLocker는 시험 뒤 끔(시험에 쓴 BitLocker 암호는 `.vmx` 옆 `bitlocker-pass.txt`). 처음부터 다시 시험하려면 VM을 새로 만드는 것이 가장 깨끗합니다.
