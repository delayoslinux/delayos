# DelayOS 2026.12.06.1

2026-12-07 공개. 커밋 `ffb0b60`(main 브랜치)에서 빌드했습니다. 이전 공개 빌드는 2026.12.06입니다.

## 다운로드

| ISO | 크기 | SHA-256 |
|---|---|---|
| [delayos-2026.12.06.1-ko-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.06.1/delayos-2026.12.06.1-ko-x86_64.iso/download) | 2,826,764,288 바이트 | `ecb5305f9256870785394dc74669ebf0279709e60f82f5504abf5996965ea1bd` |
| [delayos-2026.12.06.1-global-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.06.1/delayos-2026.12.06.1-global-x86_64.iso/download) | 2,826,764,288 바이트 | `3d64eb8329635393d952bd52bf45cce4cc94aee1101c381a4a75cf3d8f1eacce` |

다운로드 페이지: <https://delayos.org/download/>. 전체 파일: <https://sourceforge.net/projects/delayos/files/2026.12.06.1/>. ISO는 GitHub 릴리스에 첨부하지 않습니다(파일당 2 GB 제한).

확인: `sha256sum -c delayos-2026.12.06.1-ko-x86_64.iso.sha256` (Windows: `Get-FileHash`).

## 2026.12.06 이후 바뀐 점

더 작은 ISO
- 4.3 GB에서 2.8 GB로 줄었습니다. NVIDIA, xpadneo, v4l2loopback 모듈을 커널과 같이 빌드해서 이미지에 DKMS, 커널 헤더, 컴파일러, NVIDIA 드라이버가 없습니다. NVIDIA PC에서는 `delay-gpu-setup`이 `[delayos]`에서 드라이버를 설치합니다.
- 이미지의 파일 약 700 MB, 패키지 약 270 MB를 줄였습니다. Android 앱 지원과 Linux 앱 지원은 처음 쓸 때 설치합니다. `mangohud`는 그래프용 의존 패키지(약 139 MB) 없이 들어갑니다.

Proton과 게임
- `proton-delayos` 11.0.20261015-2: 모든 64비트 CPU용 `-O3` 빌드. 첫 `-O2` 빌드와 비교해 VM에서 문자열 −13.2 %, 힙 −6.6 %, WaitForMultipleObjects −3.3 %. 패키지는 113 MiB 작아졌습니다.
- ntsync와 fsync를 비교한 뒤 ntsync를 기본값으로 유지했습니다. Zen 5 빌드와 D3D 계층 LTO는 측정한 뒤 넣지 않았습니다. 수치: [gaming-performance.md](gaming-performance.md).
- 게임 유닛 CPU 가중치 400, 게임 중 알림 보류, systemd-oomd에 게임을 "되도록 남길 것"으로 표시.

커널과 안티치트
- `linux-delayos` 7.3.7-4, 최소 슬라이스 1 ms. x86-64-v3, v4, Zen 4, Zen 5용 빌드는 각자의 저장소에 있습니다.
- 안티치트 모드는 DelayOS가 직접 서명한 커널 `linux-delayos-eac` 7.3.7-2만 씁니다. 다른 프로젝트가 서명한 커널을 쓰던 모드는 없앴습니다.
- 안티치트 모드 부팅 항목 이름이 시스템 언어를 따릅니다. 키 등록 화면을 놓쳐도 오류가 반복되지 않습니다.

시스템 튜닝
- 모든 튜닝 설정을 측정해서 유지·변경·삭제했습니다: [optimization-audit-round18.md](../optimization-audit-round18.md). NVMe 전원 상태, SATA 링크 전원, PCIe ASPM이 전원 종류를 따릅니다.

데스크톱과 앱
- 앱이 다시 시작해도 창 크기와 최대화 상태를 기억합니다.
- 설정: 좁은 창에서도 페이지가 잘리지 않고, 이름이 UI 언어로 나오고, 검색에서 애니메이션 설정이 나오고, 정보 페이지에 릴리스 버전이 나오고, 도구 페이지에서 bpftune 항목을 뺐습니다.
- Android: F-Droid에서 앱을 받고, 실제 다운로드 크기를 보여 주고, Android 시스템 언어가 세션 언어를 따릅니다.
- 업데이트 알림은 기본으로 꺼져 있습니다. 저절로 설치되는 것은 없습니다.
- 파일 대화 상자는 KDE 대화 상자입니다. 웹 브라우저는 미리 설치하지 않고, 환영 앱에서 고른 것을 설치합니다.

## 테스트한 것

VMware VM (UEFI, Secure Boot 켬):
- Global, Korean: 새로 설치 약 7.5분, 실패 유닛 0. 온라인 설치와 오프라인 설치.
- 로그인 화면까지 부팅: 중앙값 3.1초 (6 GB VM).
- 등급: 2 GB + HDD("potato", 부팅 3.9초), 6 GB + HDD와 8 GB + SSD("low", 부팅 4.5초).
- 안티치트 커널을 Secure Boot를 켠 채 부팅: lockdown 켬, taint 0, 실패 유닛 0.
- Korean ISO: 한글 입력, 설정과 확인한 앱들의 한국어 UI.
- 설정과 스토어가 1280×720 화면(100 %)에 들어옵니다.

## 알려진 문제

- 절전과 복귀는 VM에서만 시도했고, VM에서는 깨우기를 테스트할 수 없었습니다. 실제 하드웨어에서 확인이 필요합니다.
- PC를 다시 시작하면 창이 크기는 돌아오지만 위치는 돌아오지 않습니다(Wayland 앱은 자기 위치를 정할 수 없고, KWin은 로그인 사이에 위치를 저장하지 않습니다).
- 실행 중인 게임을 systemd-oomd로부터 보호하는 것은 "우선"이지 "보장"이 아닙니다.
- Easy Anti-Cheat 게임은 아직 시작되지 않습니다. DelayOS 키가 Epic의 승인을 기다리는 중입니다.
- 레거시 BIOS 부팅과 라이트 에디션은 이번 릴리스에서 다시 테스트하지 않았습니다.
- 실제 하드웨어에서 아직 확인하지 못한 것: 실제 GPU(NVIDIA 드라이버 설치, 프레임률), 노트북(배터리, 덮개, 밝기), Wi-Fi·Bluetooth 장치, 안티치트 모드의 TPM과 IOMMU.
- 커널 외에 CPU 수준별로 다시 빌드한 패키지는 아직 배포하지 않았습니다.
