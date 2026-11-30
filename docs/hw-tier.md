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
| `GPU_KIND` | dgpu, igpu, virtual, none (여럿이면 dgpu > igpu > virtual) |
| `GPU_VENDOR` | amd, intel, nvidia, vmware, virtio, other, none |
| `GPU_DRIVER` | 커널 드라이버 (amdgpu, i915, xe, nvidia, nouveau, radeon, vmwgfx, ...) |
| `VULKAN` | 1 / 0 (드라이버 기준; 소프트웨어 렌더링이면 0) |
| `RENDER` | hardware / software (`/run/delay/render`, llvmpipe 여부) |
| `ROOT_DISK` | nvme, ssd, hdd, unknown (루트 파일 시스템이 있는 디스크, LUKS 아래까지) |
| `REASON` | 이 등급이 된 이유 (사람이 읽는 글) |

QML 쪽 속성: `tier`, `ramMb`, `cpus`, `cores`, `gpuKind`, `gpuVendor`, `vulkan`(bool), `software`(bool), `rootDisk`.

강제로 정하기: `/etc/delay/hwtier.conf`에 `TIER=low`, 또는 커널 옵션 `delay.tier=low`.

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
| sched-ext (scx_lavd) | 로드 안 함, 커널 BORE | lavd | lavd | 로드에 CPU 약 2.5초(로그인 화면 직후), 2코어에서는 그 CPU가 데스크톱 시작과 겹침. 측정: 부팅 userspace 3.30 → 2.94 s, scx_lavd 13 MB |
| zram 압축 | lz4 (CPU ≤ 2일 때) | zstd | zstd | 2코어 PC가 스왑 중 기다리는 것은 압축 속도(lz4가 약 3배 빠름). 크기는 기존 규칙(RAM×1, 3 GB 미만 ×1.5, 1.5 GB 미만 ×2) |
| journald | 메모리에만(volatile), 최대 24 MB | 디스크 최대 200 MB | 기본 | 느린 디스크에 쓰지 않음; 로그는 재부팅 시 사라짐 |
| 타이머 (keyring 동기화, fstrim, 일일 스냅샷) | 부팅 직후 따라잡기 없음, 최대 6시간 무작위 지연 | 같음 | 기본 | 사용 중에 디스크·CPU를 깨우지 않게 |
| HDD 루트 read-ahead | 2 MB | 2 MB | — | 순차 로드가 탐색(seek)에 묶임 |
| 앱 미리 시작 서버(prefork) | 없음 (앱 쪽 `prefork.py`가 이 파일을 읽음) | 있음 | 있음 | 상주 약 60 MB |

zram과 journald는 부팅할 때만 읽히는 설정이라 등급이 바뀐 다음 부팅부터 적용됩니다(`/etc/systemd/*.conf.d/90-delay-tier.conf`,
매 부팅 다시 씀; 직접 바꿀 값은 다른 파일 이름으로). 커널 옵션은 바꾸지 않았습니다(측정된 이득이 없음).
KWin 효과·애니메이션·위젯의 등급별 조정은 셸 쪽(`etc/xdg/plasma-workspace/env/delay-hwtier.sh`)이 같은 파일을 읽어 합니다.

## 모든 등급: 대기 메모리 줄이기

| 변경 | 위치 | 측정 (PSS) |
|---|---|---|
| GTK 포털을 Plasma 세션에서 시작하지 않음 | `usr/lib/systemd/user/xdg-desktop-portal-gtk.service.d/10-delay-ondemand.conf`, `etc/xdg/xdg-desktop-portal/kde-portals.conf` | 포털 합계 30.1 → 18.9 MB (−11 MB). KDE 포털이 파일 선택, 설정(색 구성), 알림을 처리. Lockdown 인터페이스만 꺼짐(사용처 없음). 패키지는 남음(gtk4, kde-gtk-config, Lutris 의존) |
| kded6 모듈 7개 끔 (kded_bolt, kameleon, screenreader, smbwatcher, wpad_detector, kded_accounts, baloosearchmodule) | `etc/xdg/kded5rc` | kded6 28.4 → 23.9 MB, 그리고 kameleon이 로그인마다 띄우던 root 도우미 프로세스 없음 |
| scx_lavd (potato만) | 위 표 | 13 MB + 부팅 CPU |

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
