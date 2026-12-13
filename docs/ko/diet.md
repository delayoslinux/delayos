# 디스크 다이어트

DelayOS는 패키지에 든 파일을 전부 설치하지 않습니다. 빼는 규칙은 `/etc/pacman.d/delayos-noextract.conf`(pacman `NoExtract`) 한 파일에 있고, 세 군데에서 쓰입니다.

- `build.sh`가 라이브 이미지를 이 규칙으로 만듭니다.
- 설치된 시스템도 `/etc/pacman.conf`에서 이 파일을 읽습니다. 그래서 업데이트나 새 패키지도 같은 규칙을 따릅니다.
- `delay-postinstall`이 설치 매체에서 가져온 패키지에서도 같은 파일들을 지웁니다.

`/usr/share/licenses`는 지우지 않습니다.

## 빠지는 것

| 무엇 | 크기(이미지, 압축 전) | 안전한 이유 |
|---|---|---|
| man/info 페이지, 패키지 문서, C·한국어를 뺀 도움말 | (1라운드) | 볼 프로그램이 설치되어 있지 않습니다 |
| 한국어·영어 외 번역 | (1라운드) | 다른 언어로 쓰면 그 언어 파일을 받습니다 (`delay-langpack`, [i18n](i18n.md)) |
| Python 테스트 모음 | 약 100 MB | 실행 중에 읽는 곳이 없습니다 |
| Noto CJK 중 Sans 4개·Serif 5개 굵기 | 약 190 MB | 화면은 Regular·Medium·Bold만 씁니다 |
| Papirus-Light, Papirus 32/64px 사본 | 약 40 MB | 가까운 크기의 SVG가 손실 없이 확대됩니다 |
| **18라운드:** 개발 파일(헤더, `.gir`, 정적 라이브러리, CMake 파일, Qt metatypes) | 약 420 MB | 이미지에 컴파일러가 없습니다 (아래 참고) |
| **18라운드:** `scx_lavd`·`scx_bpfland`·`scx_loader`를 뺀 sched_ext 스케줄러와 `scxtop` | 약 136 MB | 설정에서 고를 수 있는 것은 BORE, lavd, bpfland뿐입니다 |
| **18라운드:** Marvell Prestera 펌웨어 | 약 71 MB | 데이터센터용 이더넷 스위치 칩 펌웨어입니다 |
| **18라운드:** nouveau용 NVIDIA GSP 535.113.01 펌웨어 | 약 38 MB | 커널 6.16부터 같은 패키지에 든 570.144를 먼저 읽습니다 |
| **18라운드:** Noto "UI" 중복본, Noto Serif Display, 옛 문자 5종 | 약 31 MB | 같은 글자는 fontconfig가 기본 글꼴로 그립니다 |
| **19라운드:** 개발 파일 추가분: qmake `mkspecs`, `aclocal` 매크로, Vala `.vapi`, Python 타입 스텁(`.pyi`), 새니타이저 런타임(`libasan`, `libtsan`, `liblsan`, `libubsan`, `libhwasan`) | 약 25 MB (추정, 이미지에서 아직 재지 않았습니다) | 빌드, IDE, `-fsanitize`로 만든 프로그램만 읽습니다. `delay-devfiles on`으로 돌아옵니다 |
| **19라운드:** 순정 Plasma 배경 화면 "Next" (`breeze` 패키지) | 측정 예정 (PNG라서 ISO에서도 같은 크기) | DelayOS의 모든 화면은 자기 배경 화면을 직접 지정합니다 |
| **19라운드:** Qt SBOM 파일 (`/usr/lib/qt6/sbom`) | 몇 MB | 라이선스 점검용 텍스트이고, 실행 중에 읽는 곳이 없습니다 |

## 이미지에서 빠진 패키지 (18라운드)

| 패키지 | 크기 | 대신 |
|---|---|---|
| `qt5-wayland` (Qt 5 전체를 끌고 옴) | 약 108 MB | 이미지 안에 Qt 5를 쓰는 프로그램이 없습니다. 나중에 설치한 Qt 5 앱은 Xwayland로 실행됩니다 |
| `distrobox`, `podman`, `fuse-overlayfs` | 약 106 MB | 처음 쓸 때 한 번 클릭: 스토어 "Linux 앱 지원 설치", 또는 .deb/.rpm 더블클릭 |
| `waydroid`, `waydroid-helper`, `waydroid-script-git`, `python-pyclip` | 약 50 MB | 처음 쓸 때 한 번 클릭: Android 창, 설정 › 앱 지원, 환영 앱. 보조 패키지는 `[delayos]` 저장소에서 waydroid와 함께 설치됩니다 |
| `tesseract-data-afr` | 7.5 MB | `tesseract-data-eng`로 바꿨습니다. Spectacle 글자 인식이 영어를 읽습니다 (예전에는 pacman이 아프리칸스어를 골랐습니다) |
| `python-matplotlib`, `python-numpy`와 그 의존 패키지 11개 (BLAS/LAPACK, Pillow, fonttools 등) | 약 139 MB | 그래프 스크립트 `mangoplot`만 씁니다. DelayOS의 `mangohud` 빌드에서는 선택 의존성입니다 (`pacman -S python-matplotlib`으로 다시 설치). 오버레이와 로그 기록은 그대로입니다 |
| 다른 회사 CPU의 마이크로코드 (설치된 시스템) | 최대 34 MB | `delay-postinstall`이 그 PC의 CPU에 맞는 `amd-ucode` 또는 `intel-ucode`만 남깁니다 |
| **19라운드:** `xf86-video-amdgpu`, `xf86-video-ati`, `xf86-video-nouveau` | 약 1 MB | Xorg 드라이버입니다. SDDM과 모든 세션이 Wayland이고, 네트워크 설치 이미지에는 원래 없었습니다 |
| **19라운드:** `mkinitcpio-nfs-utils`, `nbd` | 1 MB 미만 | 라이브 initramfs의 PXE 훅만 썼는데, `build.sh`가 그 훅을 뺍니다 |

Android 앱과 Linux 앱 지원은 첫 앱을 실행하기 전에 시스템 이미지를 통째로 내려받아야 해서, 어차피 인터넷이 필요합니다. 처음 쓸 때 설치하면 클릭이 한 번 늘 뿐 못 하게 되는 일은 없습니다.

## 개발 파일

이미지에는 컴파일러가 없습니다. DKMS에는 커널 헤더와 gcc 자체의 include 폴더만 있으면 되는데, 둘 다 빠지지 않습니다. 일반 프로그램을 빌드할 때는 헤더가 필요하고, 다음 경우에는 자동으로 다시 받습니다.

- `/usr/local/bin/makepkg`는 PATH에서 `/usr/bin/makepkg`보다 먼저 찾아지므로 `yay`도 이것을 씁니다. 실제로 빌드할 때만 `delay-devfiles ensure`를 먼저 실행하고, 빌드가 아닌 단계(`--printsrcinfo`, `--verifysource`)는 건너뜁니다.
- `delay-aur`(스토어의 AUR 설치)는 `base-devel`을 설치한 다음 실행합니다.
- `gcc`나 `clang`이 설치되면 pacman 훅이 직접 컴파일할 때 받는 방법을 한 줄로 알려 줍니다.

```
delay-devfiles status    # on/off, 개발 파일이 빠진 패키지 수
sudo delay-devfiles on   # 앞으로 계속 받고, 빠진 패키지를 다시 설치
sudo delay-devfiles off  # 앞으로 설치·업데이트되는 패키지에서 다시 뺌
```

`on`은 `/etc/pacman.d/delayos-noextract-dev.conf`를 씁니다. 이 파일은 언어 규칙 다음, 맨 마지막에 읽힙니다. 그다음 해당 패키지들을 대상으로 `pacman -Syu`를 한 번 실행합니다(부분 업그레이드는 하지 않습니다). 처음에는 패키지 약 600개, 다운로드 약 900 MB입니다. AUR 빌드처럼 저장소에 없는 패키지는 건너뜁니다.

이미 `gcc`나 `clang`이 깔린 기존 설치는 `delayos-settings-base`가 업데이트될 때 `on`이 되어, 하던 빌드가 계속 됩니다. 그 밖의 설치는 다음 업데이트부터 개발 파일이 빠집니다.

## 되돌리기

`delayos-noextract.conf`에서 해당 줄을 주석으로 막거나 파일 끝에 `!경로` 규칙을 추가한 다음, 그 패키지를 다시 설치합니다. 예를 들어 man 페이지 전체는 `sudo pacman -S man-db man-pages $(pacman -Qqn)`입니다.

## 패키지 캐시

pacman은 내려받은 모든 패키지 버전을 `/var/cache/pacman/pkg`에 쌓아 둡니다. 1년쯤 업데이트하면 10 GB가 넘기도 합니다. 18라운드부터는 설치·업데이트·제거가 끝날 때마다 pacman 훅(`90-delay-paccache.hook`)이 설정의 "캐시 정리"와 같은 일을 합니다.

- `paccache -rk0`: 캐시를 완전히 비웁니다. 설치가 끝난 패키지 파일은 프로그램을 설치한 뒤의 설치 파일처럼 더 필요 없습니다 (12-11부터; 그전에는 설치된 버전 하나를 남겼습니다).

시스템 전체를 예전 상태로 되돌릴 때는 btrfs 스냅샷을 쓰세요.
