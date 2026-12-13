# 호환성 (하드웨어, 펌웨어, 앱과 게임)

DelayOS가 어떤 PC에서 설치·실행되는지, 무엇을 시험했는지, 무엇이 안 되는지 정리합니다.
표시: ✅ 지원하고 VM에서 시험함 · ☑️ 지원(구성 확인, 실기기 미시험) · ⚠️ 조건부 · ❌ 안 됨

## CPU

| 항목 | 상태 | 내용 |
|---|---|---|
| x86-64-v1 (SSE2만: SSE3/SSSE3/SSE4/POPCNT/AVX 없음) | ✅ | 커널 `linux-delayos`는 `CONFIG_GENERIC_CPU=y`, `X86_64_VERSION=1`(PKGBUILD `_processor_opt=generic_v1`), Arch 공식 패키지와 DelayOS 기본 저장소 `[delayos]`(`-march=x86-64`), AUR 빌드(`makepkg.conf.d/delayos.conf` `-march=x86-64`) 모두 v1. 최적화 저장소(`[delayos-v3/v4/znver4]`)와 `linux-delayos-v3`는 `delay-cpu-opt`가 glibc 로더(`ld.so --help`)로 지원을 확인한 CPU에서만 켬 |
| x86-64-v2/v3/v4, Zen 4/5 | ✅ | 설치 때 `delay-cpu-opt`가 수준을 감지해 맞는 저장소를 켬(9950X3D 호스트 VM에서 znver4) |
| 32비트 전용 CPU (i686) | ❌ | Arch Linux가 x86_64만 지원 |
| 비용 | — | 커널이 v1이라 v3 전용 명령은 커널에서 런타임 분기(AVX2 memcpy, crypto 등은 커널이 CPU를 보고 고름)로 씀. 사용자 공간의 핫패스(Mesa, Qt, KWin)는 v3/v4/znver4 저장소가 대체 |

v1 CPU에서 안 되는 것: 게임과 앱 자체가 요구하는 명령(최근 게임 다수는 SSE4.1/AVX, Chrome과 Steam은 SSE3 이상). DelayOS가 고칠 수 없습니다.

## 펌웨어와 부팅

| 항목 | 상태 | 내용 |
|---|---|---|
| UEFI, Secure Boot 켬 | ✅ | shim + DelayOS 서명 GRUB/커널, MOK 한 번 등록 (kp2, kpers VM) |
| UEFI, Secure Boot 끔 | ✅ | k736 VM |
| BIOS (레거시, MBR/GPT) | ✅ | syslinux(라이브), GRUB i386-pc(설치) (kbios VM) |
| TPM | ✅ 필요 없음 | 숨겨진 Windows 11과 안티치트 모드만 TPM 2.0을 확인 |
| 32비트 UEFI + 64비트 CPU (Bay Trail 태블릿 등) | ❌ | 커널은 지원(`CONFIG_EFI_MIXED=y`)하지만 ISO에 `bootia32.efi`가 없음. ISO의 Secure Boot 경로(shim + 서명 GRUB)를 다시 만드는 `tools/iso-secureboot.sh`에 ia32 GRUB을 추가하는 작업이 필요(ISO 빌드 쪽). 설치된 시스템의 GRUB은 Calamares가 펌웨어 비트수를 보고 `i386-efi`로 설치함 |
| 안전 모드 (기본 그래픽, nomodeset) | ☑️ | 라이브: BIOS syslinux 메뉴와 UEFI GRUB 메뉴(Shift를 누르고 시작)에 "DelayOS 안전 모드". 설치된 시스템: GRUB "DelayOS 고급 옵션"에 커널마다 "안전 모드: 기본 그래픽". 그래픽 드라이버 없이 펌웨어 화면으로 켜고, 데스크톱은 소프트웨어 렌더링 모드로 |
| NVMe / SATA(AHCI) / IDE(PATA) / USB | ✅ / ✅ / ☑️ / ✅ | PATA 드라이버 전부 모듈로 포함 |
| Intel VMD / RST 모드의 NVMe | ☑️ | `vmd` 모듈을 라이브 initramfs에 넣음(이전에는 펌웨어에서 VMD가 켜진 노트북에서 디스크가 보이지 않았음). 설치된 시스템은 initramfs 자동 감지로 포함. RST RAID(여러 디스크를 묶은 RAID 볼륨)는 mdadm(IMSM)으로 보이지만 설치는 시험하지 않음: 펌웨어에서 AHCI로 바꾸는 것을 권장 |
| 하드웨어 RAID 카드 (MegaRAID, HPE Smart Array) | ☑️ | `megaraid_sas`, `hpsa` 모듈 |

## 메모리 (최소 RAM)

VMware, 2 vCPU, 공개 ISO(2026.11.29) + 이번 변경(Lite 막대, unsquashfs 저메모리 래퍼)을 라이브에 적용해 시험:

| RAM | 라이브 (체험) | 설치 | 설치된 시스템 |
|---|---|---|---|
| 8 GB / 4 GB / 3 GB / 2 GB | ✅ Plasma | ✅ | ✅ Plasma (3 GB·2 GB: potato 등급) |
| 1 GB | ✅ 가벼운 세션(sway, 자동 선택, 483 MB 사용) | ✅ 225초 — 고친 뒤. 처음에는 unsquashfs가 OOM으로 죽어 설치 실패(아래) | ✅ 가벼운 세션 자동(426 MB 사용) |
| 768 MB | ✅ 가벼운 세션 | 시험 안 함 | ✅ 로그인 화면까지 |
| 512 MB | ❌ 화면이 검은 채로 멈춤(150초). 설치된 시스템과 같은 원인일 가능성이 높음, 다음 ISO에서 시험 필요(아래) | — | ✅ 고친 뒤: 로그인 화면, Plasma 세션(zram에 430 MB, OOM 0회). 전에는 검은 화면 |

- **바닥: 라이브 768 MB, 설치 1 GB, 설치된 시스템 512 MB(정직한 값).** 512 MB 검은 화면의 원인은 initramfs가 아니라 MGLRU `min_ttl_ms=1000`이었습니다: 부팅 중에는 모든 페이지가 1초보다 젊어서 kswapd가 OOM 킬러를 불러 렌더 감지, plymouth, sddm, 로그인 화면의 kwin을 5초 안에 죽였고(zram은 거의 비어 있었음), SDDM은 죽은 로그인 화면을 다시 띄우지 않습니다. 이제 `delay-hwtier`가 부팅 뒤 1.5 GB 이상에서만 켭니다(docs/bughunt/area-d.md D-1). 같은 파일이 라이브 이미지에도 있으므로 라이브 512 MB도 같은 원인일 가능성이 높지만 ISO를 다시 만들어 시험하지 않았습니다.
  128 MB는 이 데스크톱 배포판으로는 불가능합니다(커널 + systemd + initramfs만으로 그 이상). 복구 환경(TTY)도 시험하지 않았으므로 숫자를 주장하지 않습니다.
- 고친 것:
  - **1 GB 설치 실패**: Calamares의 unsquashfs가 RAM의 1/4을 캐시로 잡아 OOM으로 죽음 → 라이브에서 RAM이 2.2 GB 미만이면
    `delay-firstboot`이 `/usr/lib/delayos/unsquashfs-lowmem`(캐시 48 MB, 스레드 1개)을 앞에 둠. 같은 VM에서 다시 설치 성공.
  - **가벼운 세션(sway)이 영어·깨진 아이콘이고 설치 버튼이 없었음**: 상단 막대를 DelayOS용으로(`/etc/delay/waybar/`: 한국어,
    아이콘 글꼴 불필요, 라이브에서 "DelayOS 설치" 버튼), 한국어 입력(fcitx5) 시작, 로그아웃 확인 한국어.
    설치 버튼은 sudo로 Calamares를 띄우고(sway에는 pkexec용 polkit 에이전트가 없음) Qt Quick을 소프트웨어로 그림
    (sway에서 Calamares의 EGL이 "importing the supplied dmabufs failed"로 종료됐음).
- 기존: 1.5 GB 미만이면 가벼운 세션이 기본, zram은 RAM의 2배(1.5 GB 미만), 라이브는 `copytoram=n`(이미지를 RAM에 올리지 않음).

## 그래픽

| GPU | 드라이버 | 상태 |
|---|---|---|
| NVIDIA Turing 이상 (GTX 16xx, RTX) | linux-delayos-nvidia-open(미리 빌드) + 32비트 + VA-API(`libva-nvidia-driver`, 이번에 추가) | ☑️ `delay-gpu-setup`이 설치. Turing 노트북 런타임 절전 |
| NVIDIA Maxwell/Pascal/Volta (GTX 750–10xx) | NVIDIA 580 레거시 드라이버, 모든 DelayOS 커널용으로 미리 빌드([delayos]). 설치 전에는 nouveau | ✅ (실제 PC 확인 대기) |
| NVIDIA Kepler 이전 (GTX 600/700 일부 이하) | nouveau (+ NVK Vulkan은 Kepler 이상에서 일부) | ⚠️ 470xx/390xx는 Wayland(GBM)를 제대로 못 해 넣지 않음 |
| AMD GCN 1/2 (HD 7000, R7/R9 200) | amdgpu 강제(`si_support/cik_support=1`) → RADV Vulkan | ☑️ |
| AMD GCN 3 이상, RDNA | amdgpu + RADV | ☑️ |
| AMD TeraScale 이전 | radeon (OpenGL만) | ⚠️ Vulkan 없음 |
| Intel Gen7 (Ivy/Haswell) | i915 + HASVK Vulkan | ☑️ |
| Intel Gen8+ / Xe / Arc | i915 또는 xe(커널 기본 선택) + ANV | ☑️ |
| 하이브리드 노트북 | switcheroo-control(GPU 2개일 때만 켬) + nvidia-prime: 앱 메뉴 "외장 GPU로 실행" | ☑️ |
| GPU 없음 / 드라이버 실패 / VM 3D 끔 | 소프트웨어 렌더링(llvmpipe) + 가벼운 데스크톱 | ✅ (kbt VM, 3D 끔) |

## 무선랜, 블루투스, 소리

| 항목 | 상태 |
|---|---|
| Intel, Realtek(rtw88/rtw89: RTL8821CU/8822BU/8812AU/8821AU/8852BU USB 포함), MediaTek(MT7921U 포함), Atheros/Qualcomm | ☑️ 커널 + linux-firmware |
| Broadcom brcmfmac/brcmsmac | ☑️ |
| Broadcom BCM4360/4352/43142 (wl 전용) | ☑️ `delay-gpu-setup`이 그 칩일 때만 `broadcom-wl-dkms` 설치(인터넷이 필요: 유선/USB 테더링). 다른 Broadcom 드라이버를 막으므로 그 칩에서만 |
| Broadcom b43 (BCM4306/4311/4318 등) | ⚠️ 펌웨어를 Broadcom 드라이버에서 잘라내야 함(`b43-firmware`, AUR) |
| Realtek 구형 USB(8812BU 등 rtl88xx 외부 드라이버) | ❌ AUR DKMS 필요(빌드가 자주 깨져 이미지에 넣지 않음) |
| 블루투스 | ☑️ BlueZ (VM에 장치 없음) |
| 소리: HDA, SOF(최근 노트북), USB | ✅ HDA(VM) / ☑️ sof-firmware, alsa-firmware, alsa-ucm |

## 입력 장치, 주변기기

| 항목 | 상태 |
|---|---|
| 터치패드, 터치스크린, 펜 태블릿(Wacom) | ☑️ libinput, hid-wacom |
| 2-in-1 화면 자동 회전 | ☑️ iio-sensor-proxy (추가; 센서가 있을 때만 실행) |
| 게임패드: Xbox 유선(xpad), Xbox 블루투스(xpadneo DKMS), DS4/DS5(hid-playstation), Switch Pro/Joy-Con(hid-nintendo), Steam Controller/Deck(hid-steam), 8BitDo 등(steam 패키지의 udev 규칙) | ✅ xpadneo 로드(Secure Boot) / ☑️ 나머지 |
| Xbox 무선 동글(xone) | ❌ AUR DKMS + Microsoft 펌웨어(재배포 불가) |
| 프린터 | ☑️ CUPS(소켓 활성화), 드라이버 없는 IPP Everywhere/AirPrint, USB IPP(ipp-usb, 추가) |
| 스캐너 | ☑️ SANE + sane-airscan(네트워크·USB eSCL/WSD, 추가) + Skanpage(추가) |
| 지문 인식 | ☑️ fprintd (추가; D-Bus로 필요할 때만) |
| 웹캠 | ☑️ UVC + v4l2loopback(OBS 가상 카메라) |

## 앱과 게임

| 항목 | 상태 |
|---|---|
| Steam, 32비트 라이브러리(multilib), Proton, ntsync | ✅ |
| Vulkan ICD 64/32비트 (RADV, ANV, NVK, NVIDIA) | ✅ |
| Wine(wine-staging), wine-mono, wine-gecko 오프라인(설치 매체) | ✅ |
| Wine 게임 영상(winegstreamer): gst-plugins-good, gst-libav, 32비트 | ☑️ 추가 |
| 한중일 글꼴(Noto CJK, 본고딕 KR), 메트릭 호환(Liberation = Arial/Times/Courier, Carlito/Caladea = Calibri/Cambria 추가) | ☑️ |
| 코덱: ffmpeg, VLC, VA-API(Intel/AMD/NVIDIA) | ☑️ |
| Flatpak + Flathub | ✅ (Store 설치/삭제) |
| AppImage (fuse2/fuse3) | ☑️ fuse2 추가 |
| .deb/.rpm | Distrobox/Podman(이미지에 있음) — Store 쪽 작업 |
| Android 앱 | ✅ Waydroid (Rust binder) |
| Java | ⚠️ 기본 미포함(약 200 MB): 스토어나 `sudo pacman -S jre-openjdk` |
| .NET / Mono | ⚠️ Wine용 wine-mono만; 리눅스 .NET은 `dotnet-runtime` 설치 |
| 파일 시스템: exFAT, NTFS(ntfs3 + ntfs-3g), FAT, btrfs, ext4, XFS, F2FS | ✅/☑️ |
| HFS+ (macOS 디스크) | ⚠️ 커널 `hfsplus`로 읽기(저널 켜진 볼륨은 읽기 전용) |
| APFS | ❌ (apfs-fuse, AUR) |
| Windows 파일 공유(SMB) | ☑️ 파일 탐색기 smb://(kio-extras, smbclient), 마운트(cifs-utils) 추가 |

추가 패키지는 모두 설치 매체(`/delayos/pkgs`)에 실려 설치 때 들어가며 라이브 이미지 크기(4 GiB 한도)는 늘지 않습니다.
"최소" 설치에서는 `optional` 표시(프린터·스캐너·지문·회전 센서)가 빠집니다. 새로 상주하는 프로세스는 없습니다.

## 이번에 시험한 것 (VMware, 헤드리스)

| 시험 | 결과 |
|---|---|
| x86-64-v1 CPU 흉내: `cpuid.1.ecx`, `cpuid.7.ebx`, `cpuid.80000001.ecx` 마스크로 SSE3/SSSE3/SSE4.1/SSE4.2/POPCNT/CX16/MOVBE/AVX/AVX2/BMI/FMA/F16C/LAHF/LZCNT 끔 | ✅ 게스트 `/proc/cpuinfo`에 없음, glibc `ld.so --help`에 v2/v3/v4 "supported" 없음 |
| 그 CPU에서 라이브 ISO → Plasma 데스크톱 | ✅ |
| 그 CPU에서 설치(179초) → 설치된 시스템 부팅·로그인 | ✅ `delay-cpu-opt`: generic, 최적화 저장소 꺼짐, 실패한 유닛 0, 코어 덤프 0, SIGILL 0 |
| RAM 1 GB / 768 MB / 512 MB | 위 "메모리" 표 |
| 1 GB 라이브에서 설치(가벼운 세션의 설치 버튼) | ✅ (고친 뒤) |
| Secure Boot / BIOS / UEFI 설치, 복구 환경, 스냅샷, Waydroid, 게임 모드 | ✅ 이전 라운드(docs/ko/latency.md, docs/ko/hw-tier.md, 커밋 8927634) |

시험하지 못한 것: 실제 32비트 UEFI 태블릿, RAID(RST) 설치, 실제 무선랜·블루투스·지문·프린터·스캐너 장치,
하이브리드 노트북, NVIDIA/AMD/Intel 실기기(VM은 vmwgfx), 새 ISO 빌드(이번 패키지·부팅 메뉴 변경은 다음 ISO 빌드에서 들어감).
