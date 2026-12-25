<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/banner-light.png">
    <img alt="DelayOS: Arch 기반 게이밍 데스크톱" src="docs/assets/banner-dark.png" width="100%">
  </picture>
</p>

**[English](README.md)** | **한국어**

# DelayOS: Arch 기반 게이밍 데스크톱

DelayOS는 Arch Linux와 KDE Plasma 6(Wayland) 위에 만든 게이밍 중심 배포판입니다. 아래쪽 작업 표시줄(상단 바+독도 선택 가능), 영어 기본 설정(한국어판 ISO 또는 부팅 메뉴의 "Start DelayOS in Korean"으로 완전한 한국어 환경), 자체 앱(메모장, 계산기, 작업 관리자, 캡처 도구, 파일 탐색기, 설정, 스토어 등), DelayOS 커널 `linux-delayos`(kernel.org 리눅스 7.4 + BORE 등 패치)를 기본으로 제공합니다.

## Linux 7.4 게이밍 베타

이 저장소의 일반 커널과 안티치트용 커널은 `7.4.0-1`입니다.

- 전체판에는 Steam, Wine, Proton, GameMode, Gamescope, MangoHud가 포함됩니다. Windows 게임은 별도의 Windows 설치 없이 Wine과 Proton으로 실행합니다.
- 정식 이미지 빌드 시 복구 환경, 오프라인 패키지, 게임 실행 도구를 검사합니다. ISO 한 개의 상한은 2,000,000,000바이트입니다. [검증 현황](PROGRESS.md)에서 남은 테스트를 확인할 수 있습니다.
- [한국어판과 글로벌판 7.4 이미지](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.26-beta)는 각각 1,972,305,920바이트입니다. 오프라인 게임 패키지와 별도 복구 환경을 포함합니다. 새 복구 화면에서 F8을 누르면 문자 메뉴로 전환됩니다. 기본 커널은 7.4이며 선택 사항인 오프라인 안티치트 커널은 7.3.9입니다. [압축 ISO 제작과 검증](tools/compact/README.md)에서 빌드 방법을 확인할 수 있습니다.

## 받기 (빌드 없이 설치)

> 지금은 **베타**입니다. 실제 하드웨어에서 확인하지 못한 기능은 문서에 그렇게 적어 두었습니다.

**[2026.12.26 베타 릴리스 안내](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.26-beta)** · [홈페이지](https://delayos.org/ko/) · [Discord](https://discord.gg/pzfYzCfx6d)

두 ISO는 각각 1,972,305,920바이트이며 Linux 7.4와 [오프라인 복구 환경](docs/ko/recovery.md)을 포함합니다. 설치 전 중요한 파일을 백업하세요. 12월 26일 이미지는 12월 25일 이미지를 대체합니다. VLC가 일반 동영상 파일을 재생하고, GTK 앱의 상단 아이콘이 보이며, 로그인 후 메모리 사용량이 줄었습니다. 이미 DelayOS를 설치했다면 `sudo pacman -Syu`로 같은 패키지가 적용됩니다.

| ISO | 시작 언어 | SHA-256 |
|---|---|---|
| [delayos-2026.12.26-ko-7.4-gaming-x86_64.iso](https://github.com/delayoslinux/delayos/releases/download/v2026.12.26-beta/delayos-2026.12.26-ko-7.4-gaming-x86_64.iso) | 한국어 (한글 입력기, 한글 글꼴, Asia/Seoul) | [`57e08f096b34e6e512e1f562968c286b978555e67c62768f28b101dbbe57b03b`](https://github.com/delayoslinux/delayos/releases/download/v2026.12.26-beta/delayos-2026.12.26-ko-7.4-gaming-x86_64.iso.sha256) |
| [delayos-2026.12.26-global-7.4-gaming-x86_64.iso](https://github.com/delayoslinux/delayos/releases/download/v2026.12.26-beta/delayos-2026.12.26-global-7.4-gaming-x86_64.iso) | 영어 (한국어와 일부 번역된 18개 언어는 시스템 언어를 따름) | [`cefa138f7eb0df3ccb8aa8b1891ad610176c280375953c0aa34b0c27099f1169`](https://github.com/delayoslinux/delayos/releases/download/v2026.12.26-beta/delayos-2026.12.26-global-7.4-gaming-x86_64.iso.sha256) |

1. ISO와 같은 이름의 SHA-256 파일을 받고 `sha256sum -c delayos-*.iso.sha256`으로 확인합니다. Windows에서는 `Get-FileHash` 결과를 위 표와 비교하세요.
2. Rufus(ISO 모드 또는 DD 모드), balenaEtcher, `dd`로 USB에 굽습니다.
3. USB로 부팅해서(Secure Boot는 켠 채로 됩니다, 아래 참고) "DelayOS 설치"를 실행합니다. 설치하지 않고 라이브로 먼저 써 봐도 됩니다.
4. 설치는 테스트 VM에서 약 7.5분 걸리고 인터넷 없이도 됩니다. 처음 로그인하면 "앱 지원" 창에서 Windows, Android, Linux, Mac 앱 중 쓸 것을 고릅니다. 웹 브라우저와 다른 앱은 딜레이스토어에서 설치합니다.

인터넷이 필요한 것: 웹 브라우저, NVIDIA 드라이버(NVIDIA GPU가 있는 PC에서 `delay-gpu-setup`이 설치 중 또는 인터넷이 연결된 첫 시작 때 `[delayos]`에서 설치), Android 앱 지원(약 1 GB 다운로드), LibreOffice·GIMP 같은 스토어 앱.

**에디션은 하나입니다** (2026.12.09부터): Windows 앱과 게임(Wine + Proton), Steam, Linux 앱 지원(Distrobox + Podman), 스토어, KDE 부가 앱이 함께 설치됩니다. 처음 로그인할 때 "앱 지원" 창에서 고르지 않은 것(Windows, Android, Linux, Mac 앱 지원)은 지워지고, 스토어와 시작 메뉴에서도 빠집니다. 시작 메뉴의 "앱 지원"에서 언제든 바꿀 수 있습니다. 2026.12.06.1을 새로 설치해 잰 값: 디스크 4.7 GB(Global, Korean은 5.0 GB), 패키지 1168개.

자세한 내용: [docs/ko/install-edition.md](docs/ko/install-edition.md).

**Windows에서 오셨나요?** 부팅 메뉴 키, Rufus 설정, Secure Boot까지 단계별 안내: [DelayOS 설치 방법](https://delayos.org/ko/install/).

## 요구 사양

- 64비트 x86 PC. 기본 커널과 Proton 빌드는 모든 x86-64 CPU에서 돕니다. x86-64-v3, x86-64-v4, Zen 4, Zen 5용 커널 빌드가 따로 있습니다(커널 참고).
- 두 판 모두 QEMU에서 UEFI 오프라인 설치를 마쳤습니다. 글로벌판은 구형 BIOS 안전 그래픽으로 설치 화면까지, 한국어판은 프로젝트 인증서 등록 후 Secure Boot로 라이브 화면까지 확인했습니다.
- 부팅할 때 [하드웨어 등급](docs/ko/hw-tier.md)을 선택합니다. 데스크톱 설치 시험에는 메모리 4,200MiB와 빈 80GiB 디스크를 사용했습니다. 최소 사양은 기기에 따라 달라질 수 있습니다.
- 모두 VM 결과입니다. 실제 하드웨어 확인(절전·복귀, 실제 GPU, 노트북)은 아직 남아 있습니다.

## 소스 기준 커널

| 패키지 | 대상 | 버전 |
|---|---|---|
| `linux-delayos` | 모든 x86-64 CPU (기본 설치) | 7.4.0-1 |
| `linux-delayos-v3`, `-v4`, `-znver4`, `-znver5` | 같은 커널을 그 CPU 수준으로 컴파일한 것. `delay-cpu-opt kernel install`이 PC에 맞는 것을 고릅니다 | 7.4.0-1 |
| `linux-delayos-eac` | 안티치트 모드(Easy Anti-Cheat Linux v2): DelayOS 키로 서명, Secure Boot에서만 부팅, 커널 lockdown 켬 | 7.4.0-1 |
| `linux-lts` | 부팅 메뉴의 대체 커널 | Arch |

`linux-delayos`는 kernel.org 리눅스 7.4에 BORE 스케줄러, BBRv3, Clang full LTO, -O3, 1000 Hz, 완전 선점, sched-ext를 넣은 커널입니다. NVIDIA, xpadneo, v4l2loopback 모듈을 커널마다 같이 빌드하므로 PC에 DKMS나 컴파일러가 필요 없습니다. 안티치트 모드는 `delay-eac setup` 뒤 부팅 항목 "DelayOS (안티치트 모드)"로 들어갑니다. DelayOS 키는 Epic의 승인을 기다리는 중이라 EAC 게임은 아직 시작되지 않습니다([docs/ko/eac-linux-v2.md](docs/ko/eac-linux-v2.md)).

## Proton

`proton-delayos` 11.0.20261015-2는 Valve의 Proton 소스(태그 proton-11.0-3)를 `-O3`로 직접 빌드한 것으로, 모든 64비트 CPU에서 돕니다. VM에서 첫 `-O2` 빌드와 비교해 잰 값(10회 중앙값, 낮을수록 좋음): 문자열 −13.2 %, 힙 −6.6 %, WaitForMultipleObjects −3.3 %, C 런타임 −1.5 %. 프로세스 시작, 레지스트리, GDI, .NET, D3D11 프레임은 ±2 % 안(잡음)입니다. VM에 GPU가 없어서 CPU 쪽 수치이고 프레임률이 아닙니다. ntsync가 기본값이며, Zen 5 빌드와 D3D 계층 LTO는 측정한 뒤 넣지 않았습니다. 방법, 전체 표, 이유: [docs/ko/gaming-performance.md](docs/ko/gaming-performance.md).

## 한국어 사용자를 위한 기본 설정

한국어판 ISO로 부팅하거나 부팅 메뉴에서 "Start DelayOS in Korean"을 고르거나 설치 프로그램의 지역 화면에서 한국어를 고르면 바로 한국어로 쓰도록 맞춰집니다(기본 언어는 영어): 한글 입력(fcitx5), 한국어 글꼴, 한국어 로케일/시간대, 한국어 설치 화면과 자체 앱(설정·스토어 등). Windows에서 오는 사용자를 위해 터미널 없이 설정 앱과 DelayShell만으로 드라이버, 게이밍 모드, 안티치트 모드 전환을 할 수 있게 만드는 것이 목표입니다. 아직 안 되는 것(예: 포트나이트 실행 검증)은 아래 표와 [docs/ko/eac-linux-v2.md](docs/ko/eac-linux-v2.md)에 그대로 적었습니다.

## English summary

DelayOS is an Arch-based gaming desktop (KDE Plasma 6 on Wayland, custom `linux-delayos` kernel with BBRv3, sched-ext LAVD "gaming mode", Korean-first defaults, Windows-style shell). Build instructions are below; prebuilt ISOs: https://delayos.org/download/ (SourceForge). Status: beta; anti-cheat (EAC Linux v2) support runs on DelayOS's own signed anti-cheat kernel, not verified on real hardware yet.
## 빌드 방법

**Windows (WSL2에서 빌드합니다. 창은 뜨지 않습니다):**
```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1 -Unsigned
```
**Arch Linux:**
```bash
sudo ./build.sh --unsigned
```
위 명령은 서명하지 않은 테스트 전용 이미지를 `out/`에 만듭니다. 서명 키를 갖춘 배포용 빌드의 결과물은 `out/delayos-YYYY.MM.DD-global-x86_64.iso`입니다(`DELAYOS_FLAVOR=ko`는 한국어 ISO). 릴리스 ISO는 Secure Boot용으로 서명하며, 키가 없으면 `DELAYOS_UNSIGNED=1`로 테스트 ISO를 만듭니다. USB에는 Rufus(ISO 모드와 DD 모드 모두 됩니다), balenaEtcher, `dd`로 굽습니다([docs/ko/secure-boot.md](docs/ko/secure-boot.md)의 "USB 만들기"). 빌드할 때 약 4GB를 받고, 1~2시간 걸립니다.

## Secure Boot

DelayOS 설치 USB와 설치된 DelayOS는 **Secure Boot를 켠 채로 부팅됩니다.** BIOS에서 Secure Boot를 껐다 켤 필요가 없습니다.
PC마다 처음 한 번만, USB로 부팅했을 때 나오는 파란 화면에서 DelayOS 키를 등록합니다(약 1분, 암호 없음):

1. `Verification failed: (0x1A) Security Violation` → **Enter**
2. `Shim UEFI key management` → 10초 안에 **아무 키**
3. **`Enroll key from disk`** 선택
4. DelayOS USB(`ARCHISO_EFI`, Rufus ISO 모드로 만든 USB는 `DELAYOS_…`) → **`delayos-general-ca.cer`** 선택
5. **`Continue` → `Yes` → `Reboot`**

다시 시작하면 DelayOS가 부팅되고, 이 USB로 설치한 DelayOS도 같은 키로 Secure Boot에서 부팅됩니다(다시 묻지 않음).
화면 사진과 문제 해결, 동작 원리는 [docs/ko/secure-boot.md](docs/ko/secure-boot.md)에 있습니다.

<p>
  <img alt="Enroll key from disk" src="docs/assets/secure-boot/03-enroll-key-from-disk.png" width="49%">
  <img alt="delayos-general-ca.cer 선택" src="docs/assets/secure-boot/05-select-cer.png" width="49%">
</p>

## 주요 기능

| 기능 | 구현 |
|---|---|
| 반투명 글래스 UI, 파란 강조색(#4D6BFE) | KWin 블러, `DelayDark`/`DelayLight` 색 구성, DelayOS 데스크톱 테마·창 장식 |
| 아래쪽 작업 표시줄(기본) / 상단 바+독 | `org.delayos.topbar`, `org.delayos.dock`, `delay-shell-layout` |
| 시작 메뉴, 명령 바(Win+S), 제어 센터(Win+A), 달력, 클립보드(Win+V), Win+X 메뉴 | `org.delayos.*` 위젯과 `DelayShell` QML 모듈 |
| 게임 모드 (제어 센터, Win+G) | `delay-gamemode` (sched-ext LAVD 성능 모드) |
| Windows 11 키보드 단축키 (Win = Windows 키) | KDE 전역 단축키, KWin 스크립트 `delayos_windowkeys`, fcitx5 ([docs/ko/keyboard-shortcuts.md](docs/ko/keyboard-shortcuts.md)) |
| 자체 앱 | 메모장, 계산기, 작업 관리자, 캡처 도구, 파일 탐색기, 터미널, 설정, 스토어, 시작하기, 드라이버 |
| .exe/.msi 실행 | 딜레이엔진(Wine/Proton, DXVK) |
| Android 앱 | Waydroid 기반 Android 앱, 게임 키 조작 오버레이. F-Droid나 .apk 파일로 설치(처음 쓸 때 약 1 GB 다운로드) |
| 앱 스토어 | 딜레이스토어: Flathub, `[delayos]` 저장소, 제작사 공식 설치 파일 |
| 시스템 정보 | `delayfetch` (fastfetch, DelayOS 로고) |
| 저사양 PC | RAM이 적으면 경량 세션과 zram 자동 설정 |
| 안티치트(EAC Linux v2) | `delay-eac setup`: DelayOS가 직접 서명한 EAC 커널로 부팅 항목 구성(DelayOS 키는 Epic 승인 대기, 실제 PC 검증 전), `delay-eac launcher`: 에픽게임즈 런처(Preview) 설치 ([docs/ko/eac-linux-v2.md](docs/ko/eac-linux-v2.md)) |
| 설치 | Calamares (Windows 옆 설치, LUKS2 암호화) |
| 텔레메트리 없음 | KDE 사용자 피드백 끔 |

## 성능 최적화

- **커널:** [커널](#커널) 참고. 패치 목록과 출처는 [docs/ko/packaging.md](docs/ko/packaging.md).
- **스케줄러:** sched-ext `scx_lavd`, ananicy-cpp(DelayOS 자체 규칙), irqbalance, GameMode.
- **메모리:** zram(zstd), MGLRU, `vm.max_map_count` 최대.
- **I/O:** HDD는 BFQ, SATA SSD는 mq-deadline, NVMe는 kyber 자동 선택.
- **GPU:** 셰이더 캐시 확대, ntsync, 전체 화면 게임 컴포지터 우회.
- **네트워크:** BBRv3와 fq.
- **부팅:** 부팅 메뉴 자동 선택, 불필요한 대기 서비스 제거.
- **자체 패키지 저장소:** 커널, DelayOS 셸·앱·설정(`delayos-*` 패키지), Proton을 `[delayos]` 저장소로 배포하므로 설치 뒤에도 `pacman -Syu`로 업데이트됩니다. x86-64-v3/v4, Zen 4/5 CPU용으로는 커널을 수준별로 배포합니다(`delay-cpu-opt`). 다른 핵심 패키지의 수준별 재빌드는 아직 배포하지 않았습니다. 자세한 내용은 [docs/ko/packaging.md](docs/ko/packaging.md), [docs/ko/gaming-performance.md](docs/ko/gaming-performance.md).
- **게이밍 모드:** CPU EPP performance, LAVD gaming 모드, AMD GPU 최고 전원 상태, Ryzen X3D V-Cache 코어 우선. 끄면 켜기 전 값으로 복원.
- **벤치마크:** `delay-bench`로 Windows(PresentMon/CapFrameX)와 DelayOS(MangoHud) 기록을 같은 식으로 비교 ([docs/ko/benchmark.md](docs/ko/benchmark.md)).

## 구조

```
build.sh              Arch에서 ISO 빌드 (커널 → AUR → 로컬 저장소 → mkarchiso)
build-windows.ps1     Windows에서 WSL2 Arch로 build.sh 실행
aur-packages.txt      AUR 패키지 (?로 표시한 것은 선택)
kernel/               linux-delayos, linux-delayos-eac
packages/             pahole, delayos-sb-signed, delayos-* (airootfs를 패키지로 묶는 PKGBUILD와 files.list),
                      proton-delayos, repo/curated.list (CPU 수준별 재빌드 목록)
tools/                저장소 빌드·게시(repo-build.sh, repo-publish.sh, repo-update.sh, repo-fetch.sh), 키 생성,
                      iso-secureboot.sh (ISO를 Secure Boot에서 부팅되게: shim + 서명된 GRUB/커널),
                      iso-medium.sh (ISO의 /delayos: 설치 때 쓰는 패키지와 복구 환경, 4GiB 파일 크기 검사),
                      vm/ (Windows + VMware에서 창 없이 빌드·테스트하는 스크립트)
profile-net/          선택 사항인 네트워크 설치판 설정
recovery/             별도 오프라인 복구 환경
windows-setup/        Windows 설치 도우미와 테스트
profile/              archiso 프로필
  packages.x86_64     공식 저장소 패키지 (라이브 이미지)
  packages-medium.x86_64  이미지 밖, USB의 /delayos/pkgs에 실려 설치 때 들어가는 패키지
  airootfs/           시스템 설정, 셸 위젯, 앱, 테마
```

## 출처 / 영감

- **DelayOS 데스크톱(작업 표시줄, 앱, 테마, 바탕화면)은 이 프로젝트에서 처음부터 새로 만들었습니다.** 이 저장소의 코드는 모두 GPL-3.0으로 공개됩니다.
- **성능 튜닝.** 스케줄러·sysctl·I/O 설정은 항목마다 측정해서 유지·변경·삭제했습니다([docs/optimization-audit-round18.md](docs/optimization-audit-round18.md)). 안티치트 커널을 포함한 커널은 모두 DelayOS가 직접 빌드하고 DelayOS 키로 서명합니다.
- Arch Linux, KDE Plasma, Wine/Proton, DXVK, Sober 등 많은 오픈소스 프로젝트 위에 만들어졌습니다.

## 복구

업데이트로 DelayOS 데스크톱이 깨지면 로그인 화면의 세션 메뉴에서 **Plasma (stock, recovery)** 를 고르세요. 순정 KDE Plasma가 빈 설정(`~/.config/delay-stock`)으로 시작되므로 멀쩡한 화면에서 고칠 수 있습니다. `Ctrl+Alt+F3`으로 텍스트 모드에도 들어갈 수 있습니다.

## 라이선스

GPL-3.0
