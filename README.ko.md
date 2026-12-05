<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/banner-light.png">
    <img alt="DelayOS: Arch 기반 게이밍 데스크톱" src="docs/assets/banner-dark.png" width="100%">
  </picture>
</p>

**[English](README.md)** | **한국어**

# DelayOS: Arch 기반 게이밍 데스크톱

DelayOS는 Arch Linux와 KDE Plasma 6(Wayland) 위에 만든 게이밍 중심 배포판입니다. 아래쪽 작업 표시줄(상단 바+독도 선택 가능), 영어 기본 설정(한국어판 ISO 또는 부팅 메뉴의 "Start DelayOS in Korean"으로 완전한 한국어 환경), 자체 앱(메모장, 계산기, 작업 관리자, 캡처 도구, 파일 탐색기, 설정, 스토어 등), DelayOS 커널 `linux-delayos`(kernel.org 리눅스 7.3.x + BORE 등 패치)를 기본으로 제공합니다.

## 받기 (빌드 없이 설치)

> 지금은 **베타**입니다. **[ISO 다운로드](https://robiox-ui.github.io/delayos/download/)**(`delayos-YYYY.MM.DD-x86_64.iso`와 `.sha256`, [SourceForge](https://sourceforge.net/projects/delayos/files/)에서 받음: ISO가 GitHub Releases의 파일당 2GB 제한보다 큼). 사이트: [robiox-ui.github.io/delayos](https://robiox-ui.github.io/delayos/). 올리는 방법과 검증 절차는 [docs/ko/release.md](docs/ko/release.md)에 있습니다. ISO 크기는 약 4.2~4.3 GB입니다 <!-- size: measure --> (다음 빌드에서 잴 때까지 추정치). NVIDIA 드라이버, DKMS용 커널 헤더, 기본 브라우저 Firefox가 들어 있어 인터넷 없이도 완전히 설치됩니다. Chrome, LibreOffice, GIMP 같은 앱은 Store에서 한 번에 설치합니다.

1. ISO를 받고 `.sha256`으로 확인합니다: `sha256sum -c delayos-*.iso.sha256` (Windows: `Get-FileHash`).
2. Rufus(ISO 모드 또는 DD 모드)나 balenaEtcher로 USB에 굽습니다.
3. USB로 부팅해서 "DelayOS 설치"를 실행합니다. 디스크를 건드리지 않고 먼저 써 보려면 설치하지 않고 라이브로 써도 됩니다.

**하나의 다운로드, 두 가지 에디션.** 설치 프로그램의 "에디션 선택"에서 고릅니다.
- **전체** (기본): 인터넷 없이 모든 것: Windows 앱과 게임(Wine + Proton), Steam, Android 앱, 다른 리눅스용 앱(.deb/.rpm), NVIDIA PC에는 NVIDIA 드라이버, Firefox, Store, KDE 부가 앱 전부. 설치 크기 약 X GB <!-- size: measure -->.
- **라이트**: 바탕 화면, DelayOS 기본 앱, Firefox, 드라이버, 입력기, Windows 앱(Wine). 화면 효과는 가볍게, zram 상한은 작게 시작합니다. 게임용 Proton은 Store에서 한 번에 설치하고, "모두 설치 (Full로 전환)"로 나머지도 받을 수 있습니다. 설치 크기 약 X GB <!-- size: measure -->.

자세한 내용: [docs/ko/install-edition.md](docs/ko/install-edition.md).

**Windows에서 오셨나요?** 부팅 메뉴 키, Rufus 설정, Secure Boot까지 단계별 안내: [DelayOS 설치 방법](https://robiox-ui.github.io/delayos/ko/install/) ([소스](site/ko/install/index.html)).

## 한국어 사용자를 위한 기본 설정

한국어판 ISO로 부팅하거나 부팅 메뉴에서 "Start DelayOS in Korean"을 고르거나 설치 프로그램의 지역 화면에서 한국어를 고르면 바로 한국어로 쓰도록 맞춰집니다(기본 언어는 영어): 한글 입력(fcitx5), 한국어 글꼴, 한국어 로케일/시간대, 한국어 설치 화면과 자체 앱(설정·스토어·DelayStrap 등). Windows에서 오는 사용자를 위해 터미널 없이 설정 앱과 DelayShell만으로 드라이버, 게이밍 모드, 안티치트 모드 전환을 할 수 있게 만드는 것이 목표입니다. 아직 안 되는 것(예: 포트나이트 실행 검증)은 아래 표와 [docs/ko/eac-linux-v2.md](docs/ko/eac-linux-v2.md)에 그대로 적었습니다.

## English summary

DelayOS is an Arch-based gaming desktop (KDE Plasma 6 on Wayland, custom `linux-delayos` kernel with BBRv3, sched-ext LAVD "gaming mode", Korean-first defaults, Windows-style shell). Build instructions are below; prebuilt ISOs: https://robiox-ui.github.io/delayos/download/ (SourceForge). Status: beta; anti-cheat (EAC Linux v2) support is set up through CachyOS's Epic-approved signing key, not verified on real hardware yet.
## 빌드 방법

**Windows (WSL2에서 빌드합니다. 창은 뜨지 않습니다):**
```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
```
**Arch Linux:**
```bash
sudo ./build.sh
```
결과물은 `out/delayos-YYYY.MM.DD-x86_64.iso`입니다. USB에는 Rufus(ISO 모드와 DD 모드 모두 됩니다), balenaEtcher, `dd`로 굽습니다([docs/ko/secure-boot.md](docs/ko/secure-boot.md)의 "USB 만들기"). 빌드할 때 약 4GB를 받고, 1~2시간 걸립니다.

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
| Android 앱 | Waydroid 기반 Android 앱, 게임 키 조작 오버레이 |
| 앱 스토어 | Flathub |
| 시스템 정보 | `delayfetch` (fastfetch, DelayOS 로고) |
| 저사양 PC | RAM이 적으면 경량 세션과 zram 자동 설정 |
| 안티치트(EAC Linux v2) | `delay-eac cachyos`: Epic이 승인한 CachyOS 키의 EAC 커널로 부팅 항목 구성(실제 PC 검증 전), `delay-eac launcher`: 에픽게임즈 런처(Preview) 설치 ([docs/ko/eac-linux-v2.md](docs/ko/eac-linux-v2.md)) |
| 설치 | Calamares (Windows 옆 설치, LUKS2 암호화) |
| 텔레메트리 없음 | KDE 사용자 피드백 끔 |

## 성능 최적화

- **커널:** `linux-delayos` — DelayOS 커널(kernel.org 리눅스 7.3.x + BORE 등 패치: BORE 스케줄러, BBRv3, Clang full LTO, -O3, 1000Hz, 완전 선점, sched-ext)과 대체용 `linux-lts`. 패치 목록과 출처는 [docs/ko/packaging.md](docs/ko/packaging.md#2-커널)에 있습니다.
- **스케줄러:** sched-ext `scx_lavd`, ananicy-cpp(CachyOS 규칙), irqbalance, GameMode.
- **메모리:** zram(zstd), MGLRU, `vm.max_map_count` 최대.
- **I/O:** HDD는 BFQ, SATA SSD는 mq-deadline, NVMe는 kyber 자동 선택.
- **GPU:** 셰이더 캐시 확대, ntsync, 전체 화면 게임 컴포지터 우회.
- **네트워크:** BBRv3와 fq.
- **부팅:** 부팅 메뉴 자동 선택, 불필요한 대기 서비스 제거.
- **자체 패키지 저장소:** 커널, DelayOS 셸·앱·설정(`delayos-*` 패키지), Proton을 `[delayos]` 저장소로 배포하므로 설치 뒤에도 `pacman -Syu`로 업데이트됩니다. x86-64-v3/v4, Zen 4/5 CPU에서는 그 수준으로 다시 빌드한 핵심 패키지(Mesa, Qt, KWin 등) 저장소를 씁니다(`delay-cpu-opt`). CachyOS 저장소는 선택 사항(`--source cachyos`). 자세한 내용은 [docs/ko/packaging.md](docs/ko/packaging.md), [docs/ko/gaming-performance.md](docs/ko/gaming-performance.md).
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
profile/              archiso 프로필
  packages.x86_64     공식 저장소 패키지 (라이브 이미지)
  packages-medium.x86_64  이미지 밖, USB의 /delayos/pkgs에 실려 설치 때 들어가는 패키지
  airootfs/           시스템 설정, 셸 위젯, 앱, 테마
```

## 출처 / 영감

- **DelayOS 데스크톱(작업 표시줄, 앱, 테마, 바탕화면)은 이 프로젝트에서 처음부터 새로 만들었습니다.** 이 저장소의 코드는 모두 GPL-3.0으로 공개됩니다.
- **성능 튜닝은 CachyOS에서 영감을 받았습니다.** 스케줄러·sysctl·I/O 설정은 CachyOS가 공개한 작업을 따르고, 선택 기능인 안티치트 모드는 CachyOS의 EAC 커널과 인증서를 씁니다.
- Arch Linux, KDE Plasma, Wine/Proton, DXVK, Sober 등 많은 오픈소스 프로젝트 위에 만들어졌습니다.

## 복구

업데이트로 DelayOS 데스크톱이 깨지면 로그인 화면의 세션 메뉴에서 **Plasma (stock, recovery)** 를 고르세요. 순정 KDE Plasma가 빈 설정(`~/.config/delay-stock`)으로 시작되므로 멀쩡한 화면에서 고칠 수 있습니다. `Ctrl+Alt+F3`으로 텍스트 모드에도 들어갈 수 있습니다.
## 라이선스

GPL-3.0
