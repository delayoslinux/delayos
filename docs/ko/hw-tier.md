# 하드웨어 등급 (hw tier)과 저사양 PC

DelayOS는 부팅할 때마다 PC를 네 등급 중 하나로 나누고, 그 결과를 한 곳에 둡니다. 셸, 앱, 시스템 설정은
하드웨어를 각자 다시 조사하지 않고 이 파일을 읽습니다(읽기 약 0.1 ms, 프로세스 없이 `read`).

## 등급 파일 (다른 구성 요소가 읽는 형식)

`delay-hwtier.service`(`/usr/lib/delayos/delay-hwtier`)가 부팅마다 한 번, `delay-render-detect` 다음,
로그인 화면 전에 씁니다. 모두 누구나 읽을 수 있고(0644), 원자적으로 바뀝니다(임시 파일 → rename).
파일이 아직 없으면(서비스 전) `high`로 취급하세요.

| 파일 | 형식 | 읽는 법 |
|---|---|---|
| `/run/delay/hwtier` | 한 단어: `potato` / `low` / `mid` / `high` | 셸: `read -r t < /run/delay/hwtier`, Python: `open(...).read().strip()` |
| `/run/delay/hwtier.env` | `KEY=value` 줄 (셸에서 `.`으로 읽을 수 있음) | `. /run/delay/hwtier.env` |
| `/run/delay/HwTier.qml` | `QtObject` | `Loader { source: "file:///run/delay/HwTier.qml" }` → `item.tier` |

`hwtier.env`의 키 (`VERSION=1`):

| 키 | 값 |
|---|---|
| `TIER` | potato, low, mid, high |
| `RAM_MB` | MemTotal (MB) |
| `CPUS` / `CORES` | 온라인 논리 CPU 수 / 물리 코어 수 |
| `GPU_KIND` | dgpu, igpu, virtual, none (여럿이면 커널 드라이버가 붙은 것이 먼저, 그다음 dgpu > igpu > virtual) |
| `GPU_VENDOR` | amd, intel, nvidia, vmware, virtio, other, none |
| `GPU_DRIVER` | 커널 드라이버 (amdgpu, i915, xe, nvidia, nouveau, radeon, vmwgfx, ...) |
| `VULKAN` | 1 / 0 (드라이버 기준; 소프트웨어 렌더링이면 0) |
| `RENDER` | hardware / software (`/run/delay/render`, llvmpipe 여부) |
| `ROOT_DISK` | nvme, ssd, hdd, unknown (루트 파일 시스템이 있는 디스크, LUKS 아래까지) |
| `REASON` | 이 등급이 된 이유 (사람이 읽는 글) |

QML 쪽 속성: `tier`, `ramMb`, `cpus`, `cores`, `gpuKind`, `gpuVendor`, `vulkan`(bool), `software`(bool), `rootDisk`.

강제로 정하기: `/etc/delay/hwtier.conf`에 `TIER=low`, 또는 커널 옵션 `delay.tier=low`.

라이트 에디션: 라이트로 설치하면 하드웨어와 관계없이 "감자" 모습으로 시작하고(블러 없음, 애니메이션 없음, 불투명한 표면, 앱 인터프리터와 팝업을 미리 띄워 두지 않음, 백그라운드 타이머는 한가할 때까지 기다림) zram 상한을 16 GB 대신 8 GB로 둡니다. `/etc/delay/hwtier.conf`의 `TIER=...`가 이것보다 우선하고, Store에서 전체로 바꾸면 다시 시작한 뒤 하드웨어 등급으로 돌아갑니다([install-edition.md](install-edition.md)).

### 기준 (위에서부터 처음 맞는 것)

| 등급 | 조건 |
|---|---|
| potato | RAM ≤ 4.5 GB, 또는 논리 CPU ≤ 2, 또는 소프트웨어 렌더링(GPU 가속 없음) |
| low | RAM ≤ 8.5 GB, 또는 CPU ≤ 4, 또는 Vulkan 없는 오래된 iGPU, 또는 루트가 HDD |
| mid | RAM ≤ 16.5 GB, 또는 dGPU 없음 |
| high | 그 밖 |

RAM 기준은 "4 GB / 8 GB / 16 GB 모듈" PC가 MemTotal로 조금 덜 보이는 것을 감안한 값입니다.

## 등급별 시스템 설정 (delay-hwtier가 적용)

| 항목 | potato | low | mid / high | 이유 |
|---|---|---|---|---|
| sched-ext (scx_lavd) | 로드 안 함, 커널 BORE | 로드 안 함, 커널 BORE | 로드 안 함, 커널 BORE | Round 17부터 모든 등급에서 BORE가 기본(측정: 깨우기 지연 평균 484 µs / p99 2.8 ms, scx_lavd는 1574 µs / 17.2 ms, docs/reports/round17.md). sched-ext는 설정 › 시스템 › 도구 › CPU 스케줄러 (실험)에서 고를 때만 켜짐 |
| zram 압축 | lz4 (CPU ≤ 2일 때) | zstd | zstd | 2코어 PC가 스왑 중 기다리는 것은 압축 속도(lz4가 약 3배 빠름). 크기는 기존 규칙(RAM×1, 3 GB 미만 ×1.5, 1.5 GB 미만 ×2) |
| journald | 루트가 HDD(또는 알 수 없음)일 때만 디스크 50 MB(기본), 10분마다 기록(오류는 즉시). SSD면 기본 | 기본 | 기본 (디스크 50 MB) | 느린 디스크에 덜 씀. 2026-12-14: 메모리에만 두던 것(volatile)을 그만둠 — 재부팅하면 충돌·멈춤 기록과 coredumpctl 목록이 사라졌음. 2026-12-01: low가 한도를 200 MB로 오히려 올리던 것과, SSD인 potato PC에서 기록이 다음 부팅에 사라지던 것을 고침(bughunt D-10) |
| 타이머 (keyring 동기화, fstrim, 일일 스냅샷) | 부팅 직후 따라잡기 없음, 최대 6시간 무작위 지연. fstrim(19차)은 따라잡기를 유지하되 같은 무작위 시간만큼 늦춰요: 따라잡기가 없으면 월요일 0~6시에 켜져 있던 PC에서만 주간 TRIM이 돌았어요 | 같음 | 기본 | 사용 중에 디스크·CPU를 깨우지 않게 |
| HDD 루트 read-ahead | 2 MB | 2 MB | — | 순차 로드가 탐색(seek)에 묶임 |
| 앱 미리 시작 서버(prefork) | 없음 (앱 쪽 `prefork.py`가 이 파일을 읽음) | 있음 | 있음 | 상주 약 60 MB |
| MGLRU `min_ttl_ms` | RAM 1.5 GB 미만이면 0, 그 이상 1000 | 같음 | 1000 | 1초 작업 집합 보호는 부팅 중(모든 페이지가 1초보다 젊음) 작은 RAM에서 OOM 킬러를 부름: 512 MB 검은 화면의 원인(bughunt D-1). RAM 기준이라 등급과 따로 |

zram과 journald는 부팅할 때만 읽히는 설정이라 등급이 바뀐 다음 부팅부터 적용됩니다(`/etc/systemd/*.conf.d/90-delay-tier.conf`,
매 부팅 다시 씀; 직접 바꿀 값은 다른 파일 이름으로). 커널 옵션은 바꾸지 않았습니다(측정된 이득이 없음).
KWin 효과·애니메이션·위젯의 등급별 조정은 셸 쪽(`etc/xdg/plasma-workspace/env/delay-hwtier.sh`)이 같은 파일을 읽어 합니다.

## 전원 (전원 연결 / 배터리)

등급과 별도로, 몇 가지 설정은 전원 상태를 따라가요. 각각 `/usr/lib/delayos` 아래의 작은 스크립트이고, 장치가 잡힐 때와 충전기를 꽂거나 뺄 때
udev 규칙(`62-delay-*.rules`)이 한 번씩 실행해요. 주기적으로 확인하는 것은 없어요.
"배터리 사용 중"은 전원 어댑터가 꺼짐으로 읽히고 **동시에** PC 자체의 배터리가 있을 때만이에요 (19차: 마우스·키보드·헤드셋 배터리, scope `Device`는
세지 않아요). 펌웨어가 "꺼짐"으로 읽히는 AC 어댑터를 보여 주는 데스크톱·미니 PC가 예전에는 배터리 설정을 받았어요.

| 설정 | 전원 연결, 데스크톱 | 배터리 | 스크립트 |
|---|---|---|---|
| PCIe ASPM 정책 | `performance` | 펌웨어 기본값 | `delay-pcie-pm` |
| NVMe 대기 절전 (APST) | 끔 | 커널 기본값 (깨어나는 데 최대 100 ms) | `delay-pcie-pm` |
| SATA 링크 절전 | `max_performance` | 포트의 원래 값 | `delay-pcie-pm` |
| 유선 랜: EEE, ASPM L1, USB 랜 어댑터 자동 절전 | 끔 | 원래대로 | `delay-net-latency` |
| Wi-Fi 절전 | 끔 | 켬 (Intel 카드는 `etc/modprobe.d/delay.conf` 참고) | `delay-wifi-pm` |
| 내장 사운드 절전 | 끔 | 원래대로 | `delay-audio-pm` |
| USB 블루투스 어댑터 자동 절전 (19차) | 안 함 | 기기가 연결돼 있으면 안 함, 연결된 기기가 없을 때만 허용 | `delay-power-bt` |
| PCI 장치 런타임 절전 (19차, **선택 기능**) | 건드리지 않음 | `on`인 장치를 `auto`로 (그래픽, 네트워크, NVMe, USB 컨트롤러, Intel ME 제외) | `delay-power-pci` |

- 블루투스: `options btusb enable_autosuspend=0`만으로는 어댑터가 깨어 있지 않았어요. systemd 하드웨어 데이터베이스에 Intel, Realtek, MediaTek,
  Qualcomm 어댑터 대부분이 들어 있어서, USB 장치가 잡힐 때 `60-autosuspend.rules`가 자동 절전을 켰어요 (데스크톱에서도). `62-delay-power-bt.rules`가
  그 뒤에 실행돼서 마지막 값을 정해요.
- PCI 런타임 절전은 `/etc/delayos/battery-pci-pm` 파일이 있을 때만 동작해요 (`sudo mkdir -p /etc/delayos && sudo touch /etc/delayos/battery-pci-pm`,
  끄려면 파일 삭제). 어떤 장치가 잠들면 문제를 일으키는지는 노트북마다 달라서 실제 노트북에서 확인이 필요해요. 그래서 기본값이 아니에요. 바꾼 장치는
  `/run/delay-power-pci`에 적어 두고 전원을 연결하면 되돌려요.
- `delay-pcie-pm`은 이제 무엇이 잡혔는지(`nvme`, `sata hostN`) 전달받아 그 부분만 봐요. SATA 포트가 8개인 보드는 부팅 때 스크립트 전체를 8번 돌렸어요.

## 모든 등급: 대기 메모리 줄이기

| 변경 | 위치 | 측정 (PSS) |
|---|---|---|
| GTK 포털을 Plasma 세션에서 시작하지 않음 | `usr/lib/systemd/user/xdg-desktop-portal-gtk.service.d/10-delay-ondemand.conf`, `etc/xdg/xdg-desktop-portal/kde-portals.conf` | 포털 합계 30.1 → 18.9 MB (−11 MB). KDE 포털이 파일 선택, 설정(색 구성), 알림을 처리. Lockdown 인터페이스만 꺼짐(사용처 없음). 패키지는 남음(gtk4, kde-gtk-config, Lutris 의존) |
| kded6 모듈 7개 끔 (kded_bolt, kameleon, screenreader, smbwatcher, wpad_detector, kded_accounts, baloosearchmodule) | `etc/xdg/kded5rc` | kded6 28.4 → 23.9 MB, 그리고 kameleon이 로그인마다 띄우던 root 도우미 프로세스 없음 |
| scx_lavd (Round 17부터 기본으로 로드 안 함) | 위 표 | 13 MB + 부팅 CPU |

### 측정 (VMware, 로그인 후 45초 대기, 시작하기 마법사 완료 상태, 같은 VM에서 전/후)

**potato** — 2 vCPU, 3 GB(MemTotal 2962 MB), 3D 끔(llvmpipe), SATA(커널은 HDD로 봄):

| | 전 | 후 |
|---|---|---|
| `free` used | 920 MB | 904 MB |
| 세션 전체 PSS | 758.5 MB | 728.7 MB |
| 테스트용 프로세스 제외(vmtoolsd ~38 MB, 측정 에이전트 17 MB) | ≈ 704 MB | ≈ 674 MB |
| 부팅 (userspace) | 3.30 s | 2.94 s |
| 로그인 → plasmashell 준비 | 1.11 s | 0.98 s |
| 창이 뜨기까지: 설정 / 스토어 / 파일 (두 번째 실행) | 308 / 268 / 304 ms | 286 / 286 / 300 ms |

**potato, 2 GB** (같은 VM, MemTotal 1957 MB, 등급 설정 적용 후: zram lz4 2.9 GB, journald volatile):
`free` used 836 MB, 세션 PSS 729 MB, 대기 중 스왑 0, 부팅 userspace 3.41 s, 로그인 → plasmashell 1.27 s,
창: 설정 847 → 409 ms(첫 번째 → 두 번째), 스토어 489 → 403 ms, 파일 505 → 673 ms. 데스크톱과 앱이 스왑 없이 뜹니다.

**low** (4 vCPU/8 GB VM; 커널이 SATA 가상 디스크를 HDD로 보고 RAM ≤ 8.5 GB라 "low"; 3D 켬, vmwgfx):

| | 전 | 후 |
|---|---|---|
| 세션 전체 PSS | 814.6 MB | 802.6 MB |
| `free` used (vmwgfx의 3D 버퍼 포함) | 1340 MB | 1337 MB |
| 창: 설정 / 스토어 / 파일 (두 번째) | 494 / 423 / 435 ms | 462 / 565 / 483 ms (VM 잡음 안) |

### 남은 것과 바닥 (potato, 후)

| 프로세스 | PSS | 누구 몫 |
|---|---|---|
| kwin_wayland | 218.5 MB | 셸 (llvmpipe의 GL 버퍼가 대부분; 3D VM에서는 149 MB) |
| plasmashell | 162.8 MB | 셸 |
| kded6 | 25.8 MB | 시스템 (남은 모듈은 네트워크, 블루투스, 알림, 디스크 상태 등 쓰이는 것) |
| fcitx5 | 21.8 MB | 한국어 입력 (필수) |
| xdg-desktop-portal (+kde) | 18.9 MB | Flatpak·파일 선택 |
| Xwayland | 18.7 MB | fcitx5가 XIM(Wine·X11 게임의 한글 입력)용으로 로그인 때 연결해서 항상 뜸 |
| wireplumber, pipewire | 22 MB | 소리 |
| powerdevil, ksecretd, kaccess, polkit 에이전트, NetworkManager, systemd, ananicy-cpp, kactivitymanagerd | 각 9–14 MB | 필요 |

KDE Plasma 6 Wayland 세션의 바닥은 이 구성에서 약 **600–650 MB PSS**로 봅니다. 시스템 쪽에서 더 끌 수 있는
것은 기능을 잃는 것뿐입니다(한글 XIM, 접근성, 비밀 저장소). 나머지 큰 몫(kwin + plasmashell = 381 MB, 52 %)은 셸 쪽입니다.

### 시험했지만 넣지 않은 것

- **KWin QPainter 합성(`KWIN_COMPOSE=Q`)**: KWin 6.8의 DRM 백엔드가 지원하지 않아 세션이 시작되지 않음
  ("Could not fulfill the requested compositing mode", kwin_wayland 코어 덤프). llvmpipe GL만 가능.
- **delay-welcome 81 MB**: 처음 로그인해서 마법사를 끝내기 전까지만 뜹니다(`--autostart`는 완료 뒤 Qt를 불러오지 않고
  바로 끝남). 이미 첫 부팅 전용이라 바꾸지 않음.
- **잠금 화면**: `kscreenlocker_greet`가 llvmpipe에서 RSS 387 MB(5분 대기 후 잠겼을 때). 잠금 화면은 셸 쪽.
- **preload(HDD 미리 읽기 데몬)**: 공식 저장소에 없고(AUR), 효과는 read-ahead와 겹침.

## 성능 모드 (일반 / 게이밍 / 절전 / 최소)

하드웨어 등급은 PC가 정하고, 성능 모드는 사용자가 고릅니다. 제어 센터의 "성능 모드" 칩이나 설정 › 시스템 › 전원 ›
성능 모드에서 한 번 누르면, 무엇이 바뀌는지 적힌 확인 카드가 뜨고 "전환"으로 바로 적용됩니다(로그아웃 없음).
모드는 `~/.config/delayos/perfmode`에 남아 다시 로그인해도 유지되고(`/etc/xdg/autostart/org.delayos.Session.desktop`
→ `delay-perfmode login`), 다른 모드로 바꾸면 바꿨던 것이 모두 원래대로 돌아갑니다.

| 모드 | 하는 일 (`/usr/local/bin/delay-perfmode`) |
|---|---|
| 일반 | 아무것도 바꾸지 않음: 이 PC 등급의 기본(위의 층 그대로) |
| 게임 모드 | `delay-gamemode on` (제어 센터의 게임 모드 스위치, Win+G와 같은 상태) |
| 절전 | 전원 프로필 power-saver, 60 Hz보다 빠른 화면은 같은 해상도의 60 Hz로(kscreen-doctor), low 층의 KWin 설정 + 블러 끔, 애니메이션 0.15(40 % 짧게; potato는 0 그대로), 패널 불투명, 유리 대신 불투명(Theme.lite) |
| 최소 | potato 층 그대로(블러·대비·둥근 모서리 셰이더·투명도·지니·슬라이드 팝업 등 매 프레임 효과 끔, 애니메이션 0), 패널 불투명, Theme.lite, 앱 미리 시작 서버(prefork) 중지·다시 뜨지 않음, 다음 로그인부터 팝업 미리 만들기 없음 |

적용 방법: 등급 층(`XDG_CONFIG_DIRS`)은 로그인 때만 읽히므로, 같은 키를 사용자 파일(`kwinrc`, `kdeglobals`)에 쓰고
그 전 값(없었으면 "없음")을 `~/.local/state/delayos/perfmode.save`에 둡니다. KWin 효과는 D-Bus로 바로 내리고/올리고
(전환 전 `loadedEffects`를 저장해 정확히 그 상태로 복원), `reconfigure` 한 번. 애니메이션 속도는 KConfig 변경 알림으로
KWin·Plasma·앱이 바로 따릅니다. 셸의 불투명 유리는 `Theme.perfMode`(셸: `delay-shell query perfmode`, 앱: kdeglobals
`[DelayOS] PerfMode`). 되돌릴 때는 지금 값이 이 스크립트가 쓴 값일 때만 되돌립니다(그사이 사용자가 바꾼 설정은 유지).
전환에 걸리는 시간: `delay-perfmode set` 0.13 s(최소 → 일반, 8 GB VM; 확인 카드의 칩은 누른 다음 프레임에 바뀜).

모드 파일은 한 형식(`MODE=<normal|gaming|saver|minimal>`, `#` 주석 가능)입니다. 사용자의 선택은
`~/.config/delayos/perfmode`, 시스템 기본값은 `/etc/delay/mode.conf`(예전 "최소" 설치는
여기에 `MODE=saver`를 썼고, Lite 에디션은 쓰지 않음: 가벼운 모습은 delay-hwtier가 정함, docs/ko/install-edition.md). 사용자의 선택이 이기고, 없으면 시스템 기본값을
따릅니다: 그런 PC의 첫 로그인에서 `delay-perfmode login`이 그 모드를 한 번 완전히 적용하고, 그때부터 사용자의 선택이 됩니다.

### 최소 모드의 대기 메모리 (측정, 로그인 60초 뒤, 사용자 프로세스 전체 PSS, 2회씩 번갈아)

| VM | 일반 | 최소 (새 로그인) | 최소로 바로 전환 (로그아웃 없이 30초 뒤) |
|---|---|---|---|
| 4 vCPU / 8 GB / 3D (등급 high) | 688 / 687 MB | **614 / 623 MB** (plasmashell 265 → 196 MB: 팝업 미리 만들기 없음) | 681 / 690 MB (변화 없음) |
| potato: 2 vCPU / 3 GB / 3D 없음 (llvmpipe) | 636 / 650 MB | 646 / 648 MB | 652 / 662 MB |

- 8 GB PC에서 최소는 약 70 MB(10 %) 적고, 그 몫은 다음 로그인부터입니다(이미 만든 팝업은 실행 중에 돌려받지 못함,
  shell-popups 기록 참고). 바로 전환해서 바뀌는 것은 매 프레임 효과(GPU·CPU 시간)와 모양입니다.
- potato 등급에서는 최소가 이미 그 PC의 기본과 같아 더 줄지 않습니다. 이 구성의 바닥은 약 640–650 MB이고(위 "남은 것과 바닥"),
  남은 큰 몫은 kwin_wayland(llvmpipe 224–232 MB)와 plasmashell(161–163 MB)입니다.
- 확인 카드의 숫자는 8 GB 측정값(약 620 MB, `DelayUI/PerfModes.js`의 `minimalMb`)입니다.
- "Lite 세션"(sway, `delay-lite.desktop`)은 최소 모드 대신 쓸 수 없습니다: 로그아웃이 필요하고 DelayOS 셸(제어 센터, 독,
  한국어 메뉴)이 없습니다. 대신 메모리가 가장 적은 길입니다: potato VM에서 대기 **157 / 163 MB** PSS(sway 18, Xwayland 31,
  nm-applet 31, fcitx5 22 MB 등).
- 고친 것: GPU 가속이 없는 PC(`/run/delay/render` = software: 3D 없는 VM, 드라이버 없는 카드)에서 Lite 세션이 시작한 그 초에
  끝나 로그인 화면으로 돌아갔습니다(wlroots: "EGL_NOT_INITIALIZED … Failed to create renderer"). 3D가 켜진 VM에서만 시험되어
  있었습니다. `delay-lowmem-session`이 그런 PC에서 `WLR_RENDERER=pixman`(CPU 렌더러)을 쓰고, 그래도 sway가 5초 안에
  오류로 끝나면 pixman으로 한 번 더 시작합니다. 또 `sway-lite.conf`의 배경 경로가 없는 `.jpg`여서 매번 설정 오류 막대(swaynag,
  11 MB)가 떴습니다: DelaySilk의 `.png`로.


## CPU로 그리는 전체 효과: 비용 (2026-12-07 측정)

쓸 수 있는 GPU 드라이버가 없어도 CPU 스레드가 16개 이상이고 RAM이 8 GB 이상이면 전체 효과를 유지합니다(`delay-render-detect`의 `full_look`). VMware VM(16 vCPU, 호스트 Ryzen 9 9950X3D, 8 GB, 3D 끔 = llvmpipe, 1280×800, ISO 2026.12.07)에서 쟀습니다. CPU는 스크립트가 창을 움직이는 동안(8초), 최대화·복원을 12번 하는 동안, 시작 메뉴를 8번 여닫는 동안 `kwin_wayland`(와 `plasmashell`)가 쓴 코어 1개 기준 비율입니다. 프레임은 커널의 vblank 이벤트로 셌습니다. 각 줄은 로그인 2~5회의 중앙값이고, 두 번째 회차는 조합 순서를 뒤집었습니다.

| 조합 | 이동: KWin CPU | 이동: 8초 동안 프레임 | 최대화: KWin CPU | 시작 메뉴: KWin / plasmashell CPU |
|---|---|---|---|---|
| Mesa 기본값 (llvmpipe 스레드 16개) | 345 % | 265–405 | 73 % | 126 % / 8.6 % |
| `LP_NUM_THREADS=4` | 208 % | 266–267 | 48 % | 74 % / 5.1 % |
| `LP_NUM_THREADS=8` | 226 % | 266–267 | 50 % | 95 % / 7.7 % |
| `LP_NUM_THREADS=12` | 277 % | 389–418 | 63 % | 115 % / 7.7 % |
| plasmashell만 `QT_QUICK_BACKEND=software` | 335 % | 263–378 | 75 % | 80 % / 1.1 % |
| **스레드 12개 + plasmashell software (적용)** | **297 %** | 265–317 | **66 %** | **70 % / 1.2 %** |
| 비교: software 프로필, 4 vCPU | 22–27 % | 373–398 | 9 % | 4 % / 0.7 % |
| 비교: 같은 VM에서 3D 켬 (GPU) | 5.7 % | 487 | 3.5 % | 1.4 % / 1.2 % |

정한 것:

- **이 경우에도 plasmashell은 Qt Quick의 CPU 씬 그래프로.** 패널, 시작 메뉴, 제어 센터가 스크린샷에서 같은 모양이고, 시작 메뉴를 여는 동안 KWin이 126 % 대신 80 %, plasmashell은 8 % 대신 1 %를 씁니다.
- **llvmpipe 스레드는 16개 대신 12개.** 모든 테스트에서 CPU가 12~14 % 줄고 프레임 수는 같거나 많습니다. 4개나 8개는 CPU는 더 적게 쓰지만 움직이는 창이 30 ms에 한 프레임(초당 33)을 넘지 못해서 쓰지 않았습니다.
- 대기 상태는 모든 조합에서 0 %입니다.
- 한계: llvmpipe로 그리는 전체 효과는 이 VM에서 초당 33~50프레임이고 코어 약 3개를 씁니다. software 프로필은 같은 창 이동을 코어 1/4개로 더 많은 프레임에 그리고, GPU는 코어의 6 %로 그립니다. VM 크기 하나와 해상도 하나만 쟀고, GPU 드라이버 없는 실제 PC에서는 재지 않았습니다.

두 설정은 `delay-render-detect`가 CPU 때문에 전체 효과를 고른 경우에만 적용됩니다: `/run/delay/plasmashell.env`와 `/run/delay/lp-threads`(`/etc/xdg/plasma-workspace/env/delay-render.sh`가 읽음). GPU가 있으면 두 파일 모두 없고, 사용자가 정한 `LP_NUM_THREADS`가 우선합니다.
