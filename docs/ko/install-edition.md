# 하나의 다운로드, 두 가지 에디션

ISO는 **하나**입니다. 설치 프로그램에 "에디션 선택" 페이지가 있고, **전체(Full)**와 **라이트(Lite)** 두 카드 중 하나를 고릅니다. BIOS와 UEFI에서 똑같이 나옵니다. **기본은 전체**입니다. 그냥 다음을 누르면 전체로 설치됩니다.

| | 전체 (기본) | 라이트 |
|---|---|---|
| 이런 분께 | 대부분의 PC: 인터넷 없이도 전부 준비됨 | 오래되었거나 작은 PC, 디스크가 작은 PC, 기본만 원하는 분 |
| 설치 크기 | 약 X GB <!-- size: measure --> | 약 X GB <!-- size: measure --> |
| 대기 중 메모리 | 대기 RAM: TODO <!-- size: measure --> | 대기 RAM: TODO <!-- size: measure --> |
| Windows 앱 | 됨 (Wine) | 됨 (Wine) |
| Windows 게임 | 됨 (Proton) | Store에서 한 번 눌러 Proton 추가 |
| Steam | 들어 있음 | Store에서 설치 |
| Android 앱 | 처음 쓸 때 한 번 클릭 (18라운드) | 처음 쓸 때 한 번 클릭 |
| 다른 리눅스용 앱 (.deb/.rpm) | 파일을 열 때 한 번 눌러 준비 (18라운드) | 파일을 열 때 한 번 눌러 준비 |
| 화면 효과 | 하드웨어 등급에 맞춘 모습 | 가벼운 "감자" 모습 |

라이트로 설치한 PC는 나중에 Store에서 전체로 바꿀 수 있습니다(아래 참고).

## 전체

모든 것이 들어 있습니다.

- 딜레이엔진(Wine + Proton)으로 Windows 앱과 게임, 그리고 Steam.
- Android 앱(Waydroid)과 다른 Linux 시스템의 앱(`.deb`·`.rpm` 파일 두 번 클릭). 18라운드부터는 Lite처럼 처음 쓸 때 한 번 클릭으로
  설치합니다. 둘 다 첫 앱을 실행하기 전에 시스템 이미지를 통째로 내려받아서 그때 어차피 인터넷이 필요하고, 덕분에 ISO와
  설치된 시스템이 약 160 MB 작아졌습니다([다이어트](diet.md)).
- NVIDIA GPU가 있는 PC에는 NVIDIA 드라이버(Turing / GTX 16xx / RTX 20xx 이상. 다른 PC에서는 인터넷 없이 지웁니다).
- 예비 커널 `linux-lts`(GRUB 고급 옵션)는 인터넷에서 받습니다: 설치 중에, 또는 인터넷 없이 설치한 PC는 처음 인터넷이 연결된 시작 때 자동으로(`delay-online-setup`, 라운드 18).
- 웹 브라우저는 없습니다. 미리 넣은 브라우저는 첫 업데이트 뒤 이미 옛 버전이고, 사람마다 쓰는 브라우저가 다릅니다. 시작하기 마법사에서 고른 브라우저(Chrome, Firefox, Edge, Brave, Opera, Vivaldi)를 한 번에 설치하고, Store에서도 언제든 설치할 수 있습니다.
- Store와 KDE 부가 앱 전부(텍스트 편집기 Kate, 문서 보기 Okular, KDE Connect, 디스크 사용량, 날씨, 시계, 문자표).

## 라이트

바탕 화면과 매일 쓰는 것만 들어 있습니다.

- DelayOS 기본 앱: 파일, 설정, Store, 작업 관리자, 메모장, 계산기, 터미널, 캡처.
- Okular(PDF 보기)와 VLC(동영상 재생). 브라우저는 전체와 같이 시작하기 마법사나 Store에서 설치합니다.
- 드라이버(NVIDIA GPU가 있는 PC에는 NVIDIA 드라이버도).
- 입력기.
- Wine으로 돌아가는 딜레이엔진(wine-staging, wine-mono, wine-gecko): Windows 앱은 그대로 실행되고, 게임용 Proton은 Store에서 추가합니다.
- 게임 모드, DelayOS 설정 전부, "모든 앱"이 있는 시작 메뉴.

라이트에서도 절대 빠지지 않는 것: 검색, 알림, Store와 업데이트, 블루투스, 인쇄, 네트워크, 소리, 화면 잠금, 절전, 다중 모니터, 딜레이엔진, 입력기, 게임 모드.

### 라이트가 지우는 것

라이트도 전체와 같은 시스템을 복사한 뒤, 아래 패키지를 인터넷 없이 `pacman -Rns`로 지웁니다(따라서 더 이상 쓰이지 않는 의존 패키지도 함께 지워집니다).

| 지우는 것 | 이유 |
|---|---|
| `proton-delayos`, `umu-launcher`, `protonup-qt` | Proton은 게임용입니다. Windows 앱에는 Wine으로 충분합니다. 한 번 누르면 다시 설치됩니다. |
| `steam` | 게임용. Store에서 한 번에 설치합니다. |
| `vkd3d`, `lib32-vkd3d` | Wine의 Direct3D 12. 주로 게임에 필요합니다. |
| `waydroid` (+ 도우미와 스크립트, `python-pyclip`, `lxc`) | Android 앱은 뒤에서 Android 시스템 전체를 돌려야 합니다. |
| `distrobox`, `podman`, `fuse-overlayfs` | .deb/.rpm 파일용 "Linux 앱 지원". 그런 파일을 열 때 한 번 눌러 설치합니다. |
| `kate`, `kdeconnect`, `filelight`, `kweather`, `kclock`, `kcharselect` | KDE 부가 앱. 기본은 메모장으로 충분합니다. 모두 Store에 있습니다. (Okular는 남깁니다: 이미지에 브라우저가 없으니 PDF 보기 앱입니다.) |
| `linux-delayos-v4l2loopback` | 가상 카메라(화면을 웹캠으로). OBS를 쓸 때만 필요합니다. |
| `ttf-carlito`, `ttf-caladea` | 오피스 문서용 호환 글꼴. 오피스 문서에만 필요합니다. |

### 가벼운 기본값

라이트는 처음부터 가볍게 시작합니다.

- 하드웨어 등급의 "감자" 모습: 블러 없음, 애니메이션 없음, 불투명한 표면, 앱 인터프리터와 팝업을 미리 띄워 두지 않음, 백그라운드 타이머는 PC가 한가할 때까지 기다림.
- zram 상한을 16 GB 대신 8 GB로.

그래도 다른 모습을 쓰려면 `/etc/delay/hwtier.conf`에 `TIER=...`를 적습니다([hw-tier.md](hw-tier.md) 참고).

## 라이트에서 Proton

라이트에서 딜레이엔진은 Windows 프로그램을 Wine으로 오류 없이 실행합니다. 게임을 하려면 Proton을 한 번 눌러 설치합니다.

- Store에서(게임 페이지와 Steam 페이지. 라이트에서는 게임과 Steam 항목에 "Proton 권장"이 표시됩니다), 또는
- 설정 > 앱 호환성의 "Proton 설치 (게임용)".

`proton-delayos`가 설치됩니다. x86-64-v3를 지원하지 않는 CPU에는 대신 `umu-launcher`가 설치되고, 처음 쓸 때 GE-Proton을 내려받습니다. 그다음부터는 전체처럼 다시 Proton이 기본입니다.

## 라이트에서 전체로 바꾸기

라이트에서는 Store 첫 화면에 "모두 설치 (Full로 전환)"가 나옵니다. 한 번 누르면(인터넷 필요) 라이트가 지운 것과 설치 미디어의 패키지를 설치합니다. 다시 시작하면 가벼운 기본값이 하드웨어 등급이 고르는 값으로 돌아갑니다.

## .deb와 .rpm 파일

- 전체: 파일을 두 번 클릭 -> "이 Linux 앱을 설치할까요?"와 진행 막대.
- 라이트: 파일을 두 번 클릭 -> "이 파일을 열려면 'Linux 앱 지원'이 필요합니다 — 설치 (한 번 클릭)", 그다음 앱이 설치됩니다.

기술 참고: "Linux 앱 지원"은 Podman(과 fuse-overlayfs) 위의 Distrobox입니다. 앱은 원래 만들어진 리눅스 시스템의 컨테이너 안에서 실행됩니다.

## 예전에 "최소"로 설치한 PC

예전 설치 프로그램에는 추천 구성(전체)과 최소가 있었습니다. 최소로 설치한 PC는 라이트로 칩니다. Store에 같은 "모두 설치 (Full로 전환)" 버튼이 나오고, 이 버튼은 `delay-sys-helper edition-full`을 실행합니다.

저메모리 세션과 헷갈리지 마세요. 저메모리 세션은 메모리가 아주 적은 PC를 위한 별도의 sway 로그인 세션입니다(로그인 항목 이름이 예전에 "DelayOS Lite"였습니다). 라이트 에디션과는 관계가 없습니다.
