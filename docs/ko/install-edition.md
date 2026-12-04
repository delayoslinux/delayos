# 설치 구성: 추천(전체) 과 최소

설치 프로그램의 "소프트웨어" 쪽(제목 "DelayOS를 얼마나 설치할까요?")에서 두 가지 중 하나를 고릅니다. 이미지는 하나이고, 최소는 복사가 끝난 뒤 패키지를 덜어냅니다.

| | 추천 (전체, 기본) | 최소 |
|---|---|---|
| 데스크톱, 파일 탐색기, 설정, Store, 터미널, 계산기, 메모장, 한글 입력, 드라이버, 게이밍 모드 | 예 | 예 |
| 웹 브라우저(Chrome), VLC | 예 | 아니요 |
| Windows 게임 지원(Wine, Proton, winboot, WinBoat), Lutris, Bottles | 예 | 아니요 (Steam과 Proton은 Store에서 고르면 설치) |
| Android(Waydroid) | 예 | 아니요 |
| Distrobox, Podman, Docker | 예 | 아니요 |
| LibreOffice, GIMP, 큰 KDE 앱(Okular, Kate, KDE Connect, Filelight 등) | 예 | 아니요 |
| 성능 모드 | 기본값(파일 없음) | `최소` (`/etc/delay/mode.conf`) |
| 설치 직후 디스크 사용량 | 8.5GiB | 6.5GiB |

## 어떻게 동작하나

1. 설치 쪽(`etc/calamares/branding/delayos/notesqml.qml`)이 GlobalStorage `delayos_software` 에 `recommended` 또는 `minimal` 을 넣습니다. 디스크 크기는 `InstallSizes.qml` (아래 "측정")에서 읽습니다.
2. `shellprocess@postinstall` 이 `DELAYOS_SOFTWARE` 로 `delay-postinstall` 에 넘깁니다.
3. 추천: 이전과 같습니다. 매체의 패키지(Wine, LibreOffice, GIMP 등, `packages-medium.x86_64`)를 설치하고 `delay-edition apply full` 은 `/var/lib/delay/edition` 에 `full` 만 적습니다.
4. 최소: `delay-medium install minimal` 은 NVIDIA 표시가 있는 드라이버 패키지만 설치합니다. 이어서 `delay-edition apply minimal` 이
   - 보호 목록(`!` 줄)을 명시 설치로 바꾸고,
   - `/usr/share/delayos/minimal-remove.list` 의 패키지를 `pacman -Rns` 로 제거하고(인터넷 필요 없음),
   - `/etc/delay/mode.conf` 에 `MODE=minimal` 을 적고,
   - `/var/lib/delay/edition` 에 `minimal`, `/var/lib/delay/edition-removed` 에 실제로 지워진 패키지 이름을 적습니다.

제거 목록은 `usr/share/delayos/minimal-remove.list` 한 곳에만 있습니다(패키지 `delayos-settings-base`). 보호 목록(`!이름`)에는 부팅(커널, GRUB, SB/MOK 도구, 스냅샷, 복구), DelayOS 패키지, 데스크톱, 입력기, 드라이버, 게이밍 모드가 있습니다. 목록의 한 패키지를 지우면 보호된 패키지가 같이 지워지는 경우 그 패키지는 건너뜁니다(`/var/log/delayos-edition.log`).

어떤 시스템에서든 `sudo /usr/lib/delayos/delay-edition check` 로 무엇이 지워질지 미리 볼 수 있습니다(아무것도 바꾸지 않음).

## 성능 모드 파일 (쉘 담당과 맞출 부분)

`/etc/delay/mode.conf`:

```
MODE=minimal
```

최소 설치만 이 파일을 만듭니다. 쉘이 모드 설정 파일을 정하면 `delay-edition` 의 `write_mode()` 한 곳만 바꾸면 됩니다. 추천 구성으로 돌아가면 `MODE=minimal` 줄을 지우고, 다른 줄이 없으면 파일도 지웁니다(쉘의 기본값이 적용됩니다).

## Store의 "추천 구성 다시 설치"

최소 설치에서는 Store 첫 화면 위에 카드가 보이고, 버튼 하나로 `pkexec delay-sys-helper edition-full` → `delay-edition restore` 가 실행됩니다(polkit 동작 `org.delayos.syshelper.edition-full`, 인증 한 번). 인터넷이 필요합니다.

- 설치 대상: 지워진 패키지(`edition-removed`와 목록) + 매체 패키지 목록(`/usr/share/delayos/medium-packages.list`, NVIDIA 전용 제외) 중 저장소에 있는 것. AUR 패키지(WinBoat, Bottles)는 저장소에 없어 건너뛰고, Store에서 Flatpak 등으로 따로 설치합니다.
- 끝나면 `/var/lib/delay/edition` 이 `full` 이 되고 `MODE=minimal` 이 지워집니다.

## 측정

VMware 테스트 VM(4 vCPU, 메모리 5GB, 디스크 40GB, 같은 ISO `delayos-2026.11.29`, 인터넷 연결됨)에 각각 설치하고, 첫 부팅 후 로그인해서 시작하기 창을 닫고 약 90초 뒤에 잰 값입니다.

| | 추천 (전체) | 최소 |
|---|---|---|
| 디스크 사용량 (`df /`) | 8.5GiB (9.11GB) | 6.5GiB (6.94GB) |
| 유휴 메모리 사용량 (`free -m` used) | 1134MiB | 1129MiB |
| 설치된 패키지 수 | 1406 | 1097 |
| 실패한 유닛 | 0 | 0 (이 ISO에서 `delay-hwtier.service` 가 실행 권한 오류로 실패했습니다. 추천 구성도 같은 ISO이므로 구성과 무관한 ISO의 문제이고, 나중 저장소 업데이트에서는 고쳐져 있었습니다) |
| 설정, Store, 파일 탐색기 | 열림 | 열림 (Store 맨 위에 추천 구성 카드) |

- 유휴 메모리는 거의 같습니다. 덜어낸 앱은 실행 중이 아니었기 때문입니다. 최소의 이득은 디스크와 성능 모드 쪽입니다.
- 최소에서 제거된 패키지는 의존성 포함 150개(약 1.1GiB)이고, 나머지 차이(약 0.9GiB)는 매체 패키지(Wine, LibreOffice, GIMP 등)를 설치하지 않은 것입니다.
- 최소 설치에서 Store의 "추천 구성 다시 설치"를 눌러 인증하면 `delay-edition restore` 가 돌아 패키지 약 290개를 다시 받아 설치하고(디스크 약 9.4GiB), `/var/lib/delay/edition` 이 `full` 이 되고 `/etc/delay/mode.conf` 가 지워지고 Store 카드가 사라졌습니다.

크기를 바꿀 때는 `etc/calamares/branding/delayos/InstallSizes.qml` 의 `fullGb`, `minimalGb` 를 고칩니다.

## 확인하지 못한 것

- 설치 화면은 라이브 세션에 `notesqml.qml` 등을 넣어 시험했습니다(`shellprocess_copyboot` 에 복사 한 줄을 임시로 추가). 새 ISO로 다시 만든 설치는 하지 않았습니다.
- 위의 두 설치는 ISO가 만들어진 뒤에 올라간 `[delayos]` 저장소 패키지로 업그레이드되었습니다(설치 중 네트워크). 그래서 설치된 Store/`delay-sys-helper`/polkit 파일은 시험에서 따로 넣어 주었습니다. ISO에 이 변경이 들어간 뒤에는 필요 없습니다.
- 추천 구성 복원의 Flatpak 대체 설치(google-chrome, bottles)는 코드만 있고 실행해 보지 못했습니다(시험은 그 코드를 넣기 전에 돌렸습니다). AUR의 winboot/winboat-bin은 복원되지 않습니다.
- Secure Boot(MOK) 켠 부팅, 복구 파티션, 스냅샷 항목은 최소에서 따로 부팅해 보지 않았습니다. 보호 목록(`!` 줄)과 `pacman -Rs --print` 로 의존성만 확인했고, 설치된 최소 시스템에서 linux-delayos, grub, snapper, snap-pac, mokutil, sbsigntools, 플라즈마, fcitx5-hangul, flatpak, delayos-shell 이 남아 있고 부팅과 로그인이 됨을 확인했습니다.
- 최소에서 `Waydroid`/Wine 앱을 쓰는 설정 쪽 페이지(앱 지원)는 열어 보지 않았습니다. 시작하기(Welcome) 마법사는 최소에서도 브라우저와 Windows/Android 지원 선택을 보여 줍니다(Welcome 담당과 맞출 부분).
- 성능 모드 파일 형식(`MODE=minimal`)은 쉘 담당이 정한 것이 아니라 임시 합의입니다.
- Windows 게임(숨은 Windows 파티션) 쪽은 최소에서도 그대로 선택할 수 있습니다(기본은 끔).
- `profile/profiledef.sh` 에 `delay-edition` 실행 권한 줄을 넣었지만 같은 파일에 다른 담당의 커밋되지 않은 변경이 있어 커밋하지 않았습니다(`delay-postinstall` 과 `delay-sys-helper` 는 `bash` 로 호출하므로 권한이 없어도 동작합니다).
