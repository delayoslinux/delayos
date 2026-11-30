# 입력·화면 지연 (latency) 설정

DelayOS가 입력에서 화면까지의 지연을 줄이려고 켠 것과, 검토했지만 켜지 않은 것의 목록입니다.
기준: 측정 가능한 이득이 있어야 하고(0.001 ms 수준이거나 잡음 안이면 제외), 보안이나 Ryzen X3D의
부스트를 해치지 않아야 합니다. 게임 하나에만 필요한 것은 게임에만(`delay-game`, 게이밍 모드
`delay-gamemode`), 항상 이득인 것만 시스템 전체에 둡니다.

출처: theyareonit/linux-gaming-optimization, LinuxNext "Low Latency Gaming on Linux", r/linux_gaming의
low latency gaming guide. 각 항목은 그대로 옮기지 않고 DelayOS 커널(7.3.x, PREEMPT full, 1000 Hz, BORE,
sched-ext)과 KWin 6에서 다시 확인했습니다.

## 측정 (VMware VM, 4 vCPU, 같은 호스트에 다른 VM 2대 실행 중)

| | 전 | 후 (커널 옵션 적용) |
|---|---|---|
| cyclictest SCHED_FIFO 90, 1 ms, 30 s: 평균 | 299–337 µs | 255–276 µs |
| cyclictest 최대 | 885 ms (호스트가 VM을 멈춤) | 1.1–11 ms |
| hackbench 512 B × 4000 × 8 그룹 (3회) | 9.3–11.5 s | 8.4–12.8 s |
| `getppid` 30만 회 (Python) | 96.1 ms | 94.9 ms |

VM 안의 지연 수치는 호스트 스케줄링이 좌우합니다(최대값이 수백 ms까지 튐). 위 표는 "옵션이 아무것도
망가뜨리지 않았다"는 확인일 뿐, 이득의 크기는 아래의 하드웨어 근거로 판단했습니다. C-state, 폴링 주기,
NIC 인터럽트 같은 항목은 VM에서 측정 자체가 불가능합니다.

## 적용한 것

| 항목 | 위치 | 근거 / 예상 이득 |
|---|---|---|
| `workqueue.power_efficient=false` | 커널 옵션 (`delay-postinstall`, 기존 설치는 `delayos-settings-base`) | 커널이 `CONFIG_WQ_POWER_EFFICIENT_DEFAULT=y`로 빌드되어 있어 per-CPU 워크큐가 unbound로 돌았음(VM에서 `Y` 확인). 작업이 다른 코어로 옮겨 가며 생기는 캐시 미스와 깨우기 지연이 사라짐 |
| `usbhid.mousepoll=1 kbpoll=1 jspoll=1` | 커널 옵션 | usbhid가 커널에 내장(`CONFIG_USB_HID=y`)이라 커널 옵션이어야 함. 7.3.6 소스(`drivers/hid/usbhid/hid-core.c` `usbhid_start`, `usb_fill_int_urb`)로 확인: 값은 엔드포인트의 bInterval을 대신하고, **full-speed** 장치에서는 ms(1 = 1 ms = 1000 Hz), **high-speed/SuperSpeed** 장치에서는 지수(1 → 2^0 마이크로프레임 = 125 µs = 8000 Hz)로 해석됨. 그래서 어떤 장치도 느려지지 않음: 8 ms(125 Hz)를 요구하던 full-speed 키보드·패드·일반 마우스는 1 ms(평균 3.5 ms, 최악 7 ms 단축), 1 ms를 요구하던 high-speed 장치는 호스트가 125 µs마다 묻고(보고가 준비되는 즉시 가져감, 평균 최대 0.44 ms 단축), 8 kHz 마우스(bInterval 1)는 그대로 |
| `audit=0` | 커널 옵션 | auditd가 없어 아무도 읽지 않는 커널 감사. 지연 이득은 잡음 수준이지만 부팅마다 저널에 쌓이던 `audit:` 줄이 사라짐(적용 후 1줄). 보안 기능 손실 없음(규칙도 소비자도 없었음) |
| USB HID 자동 절전 끔 | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` | 절전한 HID 장치는 첫 입력 전에 원격 깨우기 + 포트 재개(수 ms)가 필요. 키보드·마우스·패드만 `power/control=on` (VM에서 확인) |
| 게임만 즉시 표시(`MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`) | `delay-game` | vsync 대기열 1–2 프레임 제거. KWin의 "전체 화면 tearing 허용"(`kwinrc AllowTearing=true`, 이미 기본값)과 함께 완성된 프레임이 바로 나감. 데스크톱 앱이 찢어지므로 시스템 전체에는 넣지 않음. `present_mode=fifo`로 끔. gamescope 안에서는 설정하지 않음 |
| NVIDIA: `__GL_MaxFramesAllowed=1`, Reflex (`PROTON_ENABLE_NVAPI=1`, `DXVK_ENABLE_NVAPI=1`) | `delay-game` (NVIDIA 드라이버가 있을 때만) | GL 대기열 1프레임, D3D11/12 게임은 dxvk-nvapi를 통해 Reflex 사용 |
| 프레임 제한 `fps_cap=N` → `DXVK_FRAME_RATE`, `VKD3D_FRAME_RATE` | `delay-game` | VRR에서 주사율보다 몇 fps 낮게 묶을 때 MangoHud의 sleep 방식 대신 DXVK/VKD3D-Proton 자체 제한(프레임 페이싱이 더 고름) |
| `PROTON_ENABLE_WAYLAND=1` | `delay-game` (`proton_wayland=0`으로 끔, gamescope 안에서는 `--expose-wayland`가 없으면 설정하지 않음) | XWayland를 거치지 않음. Proton 10+/GE/CachyOS에서 동작. 실행기·오버레이·한글 입력이 안 되는 게임은 끄면 X11 경로로 돌아감 |
| `SDL_VIDEODRIVER=wayland,x11` | `delay-game` (gamescope 안에서는 위와 같이 설정하지 않음: 게임이 gamescope 밖 데스크톱에 열리지 않도록) | SDL2 게임을 Wayland로, 안 되면 X11로. 단독 `wayland`는 일부 SDL2 게임을 깨뜨림. SDL3는 원래 Wayland 우선 |
| 타이머 슬랙 1 ns | `delay-game` (`/proc/<pid>/timerslack_ns`, fork/exec로 상속) | 기본 50 µs. 프레임 제한기와 sleep이 요청한 시각에 깨어남(0은 "기본값으로"라서 1) |
| gamescope 사전 설정 `--immediate-flips --force-grab-cursor` | `delay-game` (gamescope를 켰을 때만) | gamescope는 기본으로 vblank를 기다려 최대 1프레임 추가. 기본으로는 쓰지 않음(주사율에 묶이는 게임에서만 켜는 선택 사항) |
| `WINEDEBUG=-all` | `etc/environment.d/90-delayos.conf` | Wine 전용 변수라 다른 앱에 영향 없음. 일부 게임의 핫패스에서 찍히던 fixme 로그 제거 |
| PipeWire 퀀텀 상한 512 (48 kHz에서 10.7 ms) | `delay-gamemode` (게이밍 모드, `audio_quantum=`로 조정/0이면 끔) | `clock.max-quantum`만 512로 낮춤(강제 아님). pipewire-pulse 게임은 20–40 ms 버퍼를 요청해 그래프가 1024(21.3 ms)로 돌던 것이 512가 되고, 256·128을 직접 요청하는 PipeWire/JACK 게임은 그 값 그대로 돎. 예전의 `clock.force-quantum 256`은 브라우저·음성 채팅·블루투스까지 모두 5.3 ms로 묶고 PipeWire의 하한(VM 1024, 사용자가 pipewire.conf.d에 정한 값)도 무시했음: VM에서 pulse 프로그램 언더런이 15초당 256=197, 512=54–91, 1024=7–29회(가상 HDA 자체는 어느 값에서나 34회). 하한이 512보다 큰 PC(VM 포함)는 건드리지 않음. 끄면 원래 상한으로 복원. `audio_quantum=256`이면 상한 256 |
| 마우스 가속 flat | `delay-gamemode` (`mouse_flat=0`으로 끔) | KWin D-Bus로 "adaptive"였던 마우스만 flat으로, 끄면 되돌림(VM에서 확인). raw input 게임은 원래 무관 |
| NIC 인터럽트 병합 0, EEE 끔 | `delay-gamemode-root` + `ethtool` 패키지 | 수신 패킷을 rx-usecs(보통 20–100 µs, adaptive면 더)만큼 모았다가 인터럽트, EEE는 깨어날 때 16–30 µs. 이전 값을 저장했다가 정확히 복원. 지원하지 않는 드라이버(Wi-Fi, vmxnet3)는 건너뜀 |
| irqbalance 일시 정지 | `delay-gamemode-root` | 10초마다의 재배치가 게임 중 GPU/USB/NIC 인터럽트를 다른 코어로 옮김(캐시 콜드, 긴 프레임). 게이밍 모드 동안 현재 배치 유지, 끄면 다시 시작 (VM에서 확인) |

## 이미 들어 있던 것 (확인만 함)

| 항목 | 상태 |
|---|---|
| `nowatchdog`, iTCO_wdt/sp5100_tco/wdat_wdt 블랙리스트, `kernel.nmi_watchdog=0` | 있음 |
| `split_lock_detect=off` | 있음 |
| PREEMPT full, 1000 Hz | 커널 설정 (`preempt=full` 불필요) |
| ntsync 모듈 부팅 시 로드, `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`/`PROTON_ENABLE_NTSYNC=1` | 있음 (VM에서 확인) |
| sched-ext `scx_lavd`, 게이밍 모드에서 `--performance` | 있음 (전환 0.5–1 s, 확인) |
| amd_pstate active + 게이밍 모드에서 EPP/거버너 performance, 끄면 복원 | 있음 |
| X3D `amd_x3d_vcache` = cache (udev, 게이밍 모드) + gamemode의 V-Cache 코어 고정(`pin_cores=yes`) | 있음 |
| AMD GPU `power_dpm_force_performance_level=high` 게이밍 중에만 | 있음 (gamemode.ini + 복원) |
| clocksource tsc, lazy RCU 꺼짐(`CONFIG_RCU_LAZY_DEFAULT_OFF=y`), KSM 꺼짐 | 확인 |
| THP always + defrag `defer+madvise`, MGLRU `min_ttl_ms=1000`, `compaction_proactiveness=0`, `watermark_boost_factor=0`, `max_map_count=2147483642`, zram + swappiness 150 | 확인 |
| `tcp_fastopen=3`, BBRv3 + fq, Wi-Fi 절전 끔(전원 연결 시) | 확인 |
| KWin `AllowTearing=true`, 게이밍 모드에서 블러 등 효과 해제, 전체 화면 창 합성 우회 | 있음 |
| baloo/PackageKit/fwupd/snapper/man-db 타이머 일시 정지, ananicy-cpp, gamemode renice | 있음 |
| rtkit, 셰이더 캐시 10 GB, Mesa 기본 GPL(RADV) | 있음 |

## 적용하지 않은 것

| 항목 | 이유 |
|---|---|
| `mitigations=off` | 보안. 기본값 금지 |
| `processor.max_cstate=0`, `idle=poll`, `cpu_dma_latency=0` 고정 | 코어가 깊은 C-state에 들어가지 못하면 9950X3D의 부스트 여유(전력·온도 예산)가 줄고 SMT 형제 스레드가 느려짐. 깨어남 지연(C6 수십 µs)보다 잃는 클럭이 큼 |
| `pcie_aspm=off` | 노트북 전력/발열 손해. GPU·NVMe는 부하 중 ASPM에 들어가지 않음. NVMe APST는 이미 `nvme_core.default_ps_max_latency_us=0` |
| `nohz_full`, `isolcpus` | 원 가이드 저자도 이득 없음. 게임은 많은 스레드를 씀 |
| `threadirqs` + rtirq 우선순위 | 우선순위 조정 없이 켜면 오히려 인터럽트 처리가 늦어지고, 조정은 장치마다 달라 일반 배포 기본값으로 부적합. VM에서 측정 불가 |
| `nosoftlockup`, `skew_tick=1`, `tsc=reliable`, `kernel.timer_migration=0` | 이득이 잡음 수준(4초마다의 hrtimer, 틱 정렬). tsc는 이미 클럭소스 |
| libinput 디바운스 끔 (`ModelBouncingKeys`) | libinput은 튀는(bouncing) 스위치가 감지될 때만 디바운스를 켜고 누름은 지연하지 않음. 정상 마우스에서 이득 0, 낡은 스위치에서는 더블클릭이 생김 |
| `KWIN_DRM_NO_AMS=1` | AMS는 atomic modesetting. 커널 6.8+와 KWin 6은 atomic async flip으로 tearing을 하므로 필요 없고, 끄면 VRR·HDR·다중 모니터가 깨질 수 있음 |
| KWin `LatencyPolicy` | KWin 6.8 바이너리에 이 키가 없음(`strings libkwin.so.6`): 이미 읽히지 않는 설정. KWin은 렌더 시간을 재서 합성 시점을 스스로 잡고, 안전 여유는 `KWIN_DRM_OVERRIDE_SAFETY_MARGIN`으로만 바뀜. 그 여유는 데스크톱 합성에만 쓰이고, 전체 화면 게임은 tearing(비동기 플립) + 직접 스캔아웃으로 합성 일정을 거치지 않으므로 줄이지 않음(놓친 프레임만 늘어남) |
| VRR 기본값 변경 | KWin 6 기본이 "자동"(전체 화면 게임에서만 VRR). DelayOS는 덮어쓰지 않음. VM 출력은 VRR을 지원하지 않아 `Never`로 기록됨(실기기 미확인) |
| `MESA_VK_WSI_PRESENT_MODE` 시스템 전체 | 데스크톱 앱이 찢어짐. 게임에만(`delay-game`) |
| `PROTON_ENABLE_WAYLAND`를 Steam 전체 기본값으로 | Steam 오버레이와 일부 실행기, 게임 안 한글 입력(IME)이 winewayland에서 제한적. `delay-game`을 쓴 게임에만 |
| `mesa_glthread=true` 강제 | Mesa가 drirc로 앱별로 켬. 전체 강제는 일부 GL 게임을 깨뜨림 |
| Mesa anti-lag 레이어 (VK_AMD_anti_lag) | Arch의 Mesa 패키지에 레이어가 없음(implicit layer는 device_select뿐). 들어오면 DXVK가 자동 사용 |
| low_latency_layer, LatencyFleX | 안티치트 차단 위험(CS2, The Finals, Overwatch 등에서 보고). 패키지하지 않음. 라이선스 확인 전 배포하지 않음 |
| dxvk-gplasync, "DXVK low latency" 포크 | 안티치트 위험, 비공식 빌드. 기본은 Proton의 DXVK(GPL) 유지 |
| `net.core.busy_poll/busy_read` | 수 µs 이득인데 게임 서버 왕복은 ms 단위, 대신 CPU를 계속 씀 |
| `tcp_low_latency` | 4.14부터 아무 일도 하지 않음 |
| NVMe 스케줄러 `none` | 이전 라운드에서 kyber(지연 목표 스케줄러)를 측정해 선택. VM 디스크는 SATA라 다시 측정 불가 |
| THP `madvise` | 6라운드 측정에서 always가 할당 많은 작업 3–25% 빠름. 직접 compaction 지연은 defrag `defer+madvise`로 이미 피함 |
| irqbalance 제거 | 다중 큐 NIC/NVMe가 있는 PC에서 인터럽트를 한 코어에 몰지 않으려면 필요. 게이밍 중에만 멈춤 |
| gamescope 기본 사용 | 직접 모드가 아니면 1프레임 추가 |

## 경로별 0.1 ms 목표: 하한과 달성값

클릭에서 화면까지 전체를 0.1 ms로 만들 수는 없습니다. 스캔아웃 한 번만 240 Hz에서 4.17 ms(144 Hz 6.9 ms,
360 Hz 2.8 ms)이고, 게임 자신의 프레임 시간도 그 사이에 들어갑니다. 그래서 경로를 나눠 각각을 물리적
하한에 가깝게 만들고 잽니다. 실제 PC에서는 `sudo delay-latency-test`(약 60초, 인터넷 불필요, 설정 변경
없음; `--mouse`는 폴링 속도도)로 같은 표가 나옵니다.

| 경로 | 물리적 하한 | DelayOS 설정 | VM에서 잰 값 | 판정 |
|---|---|---|---|---|
| USB 폴링 (장치 → 호스트) | full-speed 1 ms, high-speed 125 µs | `usbhid.*poll=1`, HID 자동 절전 끔 | 측정 불가(VMware 가상 USB) | 실기기에서 `--mouse` |
| 커널 입력 → 사용자 프로그램 (evdev → KWin의 libinput 스레드와 같은 경로, SCHED_RR 1) | 수 µs (깨우기 + 복사) | KWin의 libinput 스레드는 이미 SCHED_RR 1 (`cap_sys_nice`, 확인) | 중앙값 27–29 µs, p99 92 µs | **100 µs 안** (VM에서도) |
| 실시간 스레드 깨우기 (KWin 메인/출력/입력 스레드) | 1–10 µs (PREEMPT full, 1000 Hz) | PREEMPT full, `nowatchdog`, per-CPU 워크큐 | p99 739–755 µs | VM은 호스트 스케줄링이 좌우(최대 0.9 s). 실기기 목표 p99 < 100 µs |
| 일반 스레드 깨우기 (게임 스레드) | 수십 µs | scx_lavd(게이밍에서 `--performance`), 타이머 슬랙 1 ns(`delay-game`) | p99 766–784 µs | 위와 같음 |
| 합성기 | 전체 화면 게임: 0 (직접 스캔아웃 + tearing) | `AllowTearing=true`, 즉시 표시(`delay-game`) | VM에는 직접 스캔아웃 없음 | 설정 확인 |
| 스캔아웃 | 1 / 주사율 | VRR 자동(KWin 기본) | — | 하한 |
| 오디오 출력 | 퀀텀 64–128 프레임(1.3–2.7 ms)에서 끊김 위험 | 게이밍 중 상한 512 (10.7 ms, 더 낮게 요청한 프로그램은 그 값) | 2048 → 512 → 2048 확인, VM(하한 1024)은 그대로 둠 | 안전한 값. 실제 사운드 카드에서 256의 끊김 여부는 미확인 |

`threadirqs` + xhci/usbhid IRQ 스레드에 SCHED_FIFO(rtirq 방식)는 넣지 않았습니다. 지금의 경로는 하드
IRQ에서 바로 evdev까지 가고(스레드 전환 없음), 위 측정처럼 커널 → 읽기 구간이 이미 30 µs 안팎입니다.
threadirqs는 그 앞에 IRQ 스레드 깨우기를 하나 더 넣으므로, 다른 RT 작업(KWin, PipeWire)과 경쟁할 때만
이득이 납니다. VM에서는 실제 USB 인터럽트가 없어 비교할 수 없으므로 기본값으로 넣지 않았고, 실기기에서
`delay-latency-test --mouse`로 비교할 수 있습니다.

### DelayOS 도구 (게임 실행·게이밍 모드 경로, VM, 3회 중 최소)

| 도구 | 전 | 후 | 하한 |
|---|---|---|---|
| `delay-cpu-opt status --json` (설정 앱이 페이지를 열 때) | 183 ms → 9.5 ms (1차) | 캐시 적중 2.2–2.6 ms, 바뀐 뒤 첫 호출 13 ms | 프로세스 하나 실행 1.3–1.4 ms (VM) |
| `delay-gamemode-root game-start` (게임 시작 훅, 비동기) | 25.1–26.7 ms | 19.3–21.0 ms | D-Bus 왕복(전원 프로필, scx_loader)과 ethtool 호출 |
| `delay-gamemode-root game-end` | 13.4–14.5 ms | 12.8–13.0 ms | 위와 같음 |
| `delay-game` (래퍼, 게임 exec 직전까지) | 2.4 ms | 2.4 ms (bash 시작 0.4 ms + 스크립트 0.7 ms) | 빈 프로그램 실행 1.3 ms |
| `delay-gamemode on` / `off` (상단바 버튼, 사용자가 보는 시간) | 150–330 ms / 130–220 ms | 같음 (KWin 효과 해제·애니메이션·root 도우미를 병렬로; 가장 느린 것이 KWin D-Bus) | KWin 효과 언로드 |

- `cpu-opt status`: 결과를 `/run`(root) 또는 `$XDG_RUNTIME_DIR`(사용자)에 두고, pacman.conf, 설치된 패키지
  목록, 대기 플래그, Secure Boot 상태 파일이 그보다 새로우면 다시 계산합니다. 캐시는 파일의 앞부분에서
  읽으므로 bash가 나머지 600줄을 읽지도 않습니다.
- `gamemode-root`: 네트워크(ethtool)와 sched-ext 전환을 백그라운드에서 동시에, `mkdir`/`touch`/`grep`/`awk`
  대신 bash 내장 기능. 남은 시간은 전원 프로필 D-Bus 호출(2–3.5 ms씩)과 flock입니다. 게임 시작은 이
  훅을 기다리지 않습니다(gamemode가 비동기로 실행).
- 0.1 ms까지 줄일 수 없는 이유: VM에서 프로세스 하나를 실행하는 데만 1.3 ms가 걸립니다(실기기 약 0.3–0.5 ms).
  이 도구들은 게임마다 한 번 또는 버튼을 누를 때 한 번 실행되며 게임 중 프레임 경로에는 없습니다.

## 측정이 미달일 때

- 실시간 p99가 100 µs를 넘으면: BIOS의 Global C-State/전원 관리를 확인하세요(C6 깨어남이 수십 µs).
  DelayOS는 X3D 부스트를 위해 C-state를 막지 않습니다.
- 부하 중에만 넘으면: 게이밍 모드를 켜고 다시 재세요(scx_lavd 성능 모드, irqbalance 정지).
- 입력 경로가 넘으면: 같은 시간에 돌아가는 프로그램(브라우저 영상 등)을 끄고 다시 재세요.
- 마우스 간격이 1000 µs보다 길면: 마우스 자체가 125/500 Hz입니다(제조사 소프트웨어 설정) 또는
  `usbhid.mousepoll`이 커널 옵션에 없습니다.

## 되돌리기

- 커널 옵션: `/etc/default/grub`의 `GRUB_CMDLINE_LINUX_DEFAULT`에서 지우고 `sudo grub-mkconfig -o /boot/grub/grub.cfg`.
  (`usbhid.mousepoll=1`이 맞지 않는 오래된 장치가 있으면 그 옵션만 지우면 됩니다.)
- 게임별: `~/.config/delayos/gaming.conf`에 `present_mode=fifo`, `proton_wayland=0`, `fps_cap=141`,
  `audio_quantum=0`, `mouse_flat=0` 같은 줄을 넣거나, Steam 시작 옵션에 `DELAY_PRESENT_MODE=fifo delay-game %command%`.

## 셸 경로: 둥근 모서리·모션·성능 모드 라운드 (8 GB VM, 4 vCPU, 3D, A/B)

같은 VM(`optapp`, 4 vCPU / 8 GB / 3D, 등급 high)에서 이전 커밋의 셸 파일(전)과 이 라운드의 파일(후)을 번갈아 놓고
(6쌍, 쌍마다 경로당 10회, 마지막 쌍은 순서를 뒤집음) WAYLAND_DEBUG 로그로 쟀습니다. 값은 쌍별 중앙값의 범위(ms).
호스트에서 다른 VM이 함께 돌아 쌍 사이 흔들림이 ±1 ms 정도 있습니다.

| 경로 | 전 | 후 |
|---|---|---|
| 아무 클릭: 누름 → 첫 프레임 | 0.6–1.0 | 0.6–1.0 (같음) |
| 시작(독) 놓음 → 화면 | 3.4–4.4 | 3.7–5.0 |
| 명령 표시줄(독) 놓음 → 화면 | 1.9–3.0 | 2.2–2.8 |
| 명령 표시줄 키 → 프레임 | 1.1–2.1 | 1.0–1.5 (결과 행의 호버 층을 되돌린 뒤) |
| 제어 센터 놓음 → 화면 | 3.9–5.9 | 5.3–7.6 (모드 칩; 칩의 아이콘 4개는 마지막에 뺐고 그 뒤로는 미측정) |
| 달력 놓음 → 화면 | 2.9–3.6 | 3.2–3.9 |
| Win+X / 독 앱 메뉴 | 1.8–2.2 / 1.8–2.2 | 2.3–2.6 / 2.1–2.8 |
| 애니메이션 중 프레임 간격(팝업이 열린 뒤 300 ms, 60 Hz 1.5프레임 = 25 ms 초과 비율) | 중앙값 12.7 ms, p95 16.9 ms, 1.1–1.5 % | 중앙값 12.8 ms, p95 16.9–17.5 ms, 0.9–2.9 % |

판정(위 표는 첫 커밋 시점): 팝업의 첫 버퍼가 0.3–0.7 ms(제어 센터 1–2 ms) 늦어졌습니다. 아래 "후속"에서 원인을 나눠 되돌렸습니다. 시도했다가 되돌린 것: 팝업을 30 % 불투명도로
시작(첫 버퍼에 내용이 그려져 모든 팝업이 0.5–1.5 ms 늦어짐), 결과 행의 호버 페이드 층(키 → 프레임 1.3 → 3.5 ms),
제어 센터 타일의 불투명도 등장(이동만 남김). 남은 차이의 원인은 분리하지 못했습니다(더 큰 둥근 모서리의 프레임·그림자,
새 KWin 효과 두 개, 제어 센터의 칩). 프레임 간격 분포는 같은 범위이고 애니메이션 중 눈에 띄는 끊김은 없었습니다.

### 후속: 원인 나누기와 되돌림 (같은 VM, 번갈아 A/B)

변형 5개를 번갈아(2라운드, 두 번째는 순서 반대, 경로당 10회) 재고, 마지막에 전체 경로 한 쌍을 더 쟀습니다. 그 사이에 이미 고친 것:
제어 센터 칩의 아이콘 4개 제거(이름만), 팝업 시작 불투명도 0 유지, 결과 행 호버 층 제거, 타일 등장은 이동만.

| 변형 (놓음 → 화면, 2라운드 평균 ms) | 시작 | 명령 표시줄 | 제어 센터 | 달력 | Win+X | 키 → 프레임 |
|---|---|---|---|---|---|---|
| 전 (이전 커밋) | 3.36 | 1.98 | 3.41 | 3.17 | 1.99 | 1.39 |
| 후 | 3.40 | 2.13 | 3.49 | 3.24 | 2.02 | 1.69 |
| 후 + 이전 테마 SVG(작은 모서리·그림자) | 3.32 | 2.07 | 3.77 | 3.33 | 1.93 | 1.54 |
| 후 + 이전 반경 값(Theme) | 3.53 | 2.20 | 4.01 | 3.26 | 2.19 | 1.64 |
| 후 − 실행 확대 KWin 효과 | 3.28 | 2.03 | 3.50 | 3.05 | 1.95 | 1.53 |

- 둥근 모서리(SVG 프레임·그림자, Theme 반경)는 비용이 아닙니다: 이전 값으로 돌려도 빨라지지 않습니다(잡음 안).
- 실행 확대 효과(`delayos_launchzoom`)는 창이 생길 때마다(팝업 포함) 스크립트가 불려 0.05–0.2 ms를 더했습니다. 가장 싼 검사
  (`normalWindow`)를 맨 앞에 두어 팝업에서는 속성 하나만 읽고 끝납니다. 이 효과와 스냅 미리보기(outline.qml)는 그리기 훅이
  없어 대기 중 프레임당 비용은 0입니다(스크립트 효과는 애니메이션이 있을 때만 그리기에 관여, outline은 스냅 중에만 창이 있음).
- 마지막 한 쌍(전 → 후): 시작 3.56 → 3.80, 로고 3.39 → 3.40, 명령 표시줄 1.92 → 2.05, 제어 센터 5.28 → 5.44, 달력 2.97 → 3.53,
  Win+X 1.94 → 1.98, 독 앱 메뉴 1.97 → 2.09, 알림 10.58 → 10.43, 키 → 프레임 1.19 → 1.04; 애니메이션 중 25 ms 초과 간격
  22 → 10, p95 18.8 → 16.8 ms. 세 번의 측정을 합치면 차이는 0.05–0.2 ms로 쌍 사이 흔들림(같은 "전"이 2.9–5.3 ms) 안입니다.

### 제어 센터 슬라이더 끌기 (소리, 8번 × 480 ms, 포인터 이동 60번)

| | 전 | 후 |
|---|---|---|
| 끄는 동안 프레임 간격 중앙값 / p95 | 1.3 / 13.7 ms (한 프레임에 여러 번 커밋) | 9.7 / 13.6 ms |
| 25 ms 넘는 간격 | 2 / 649 (최대 1083 ms) | 2 / 292 (최대 36 ms) |
| PulseAudio 쓰기 (끌기 한 번) | 60 (포인터 이동마다) | 17 (30 ms에 한 번, 마지막 값은 항상) |

채움·말풍선·%는 끄는 동안 로컬 값만 따르고(백엔드 왕복과 변경 알림 무시), 놓은 뒤 백엔드가 그 값을 알려 오거나 500 ms가
지나면 다시 백엔드 값을 씁니다. 휠(한 칸 5 %, 터치패드는 비례)과 ←/→ 키도 같은 길. 설정 앱의 슬라이더(소리, 밝기, 야간 모드
강도)는 30 ms에 한 번만 `moved`를 보내고, 밝기는 이제 끄는 동안에도 적용됩니다(한 번에 하나의 쓰기, 다음은 최신 값).

### 컨트롤별 점검 (같은 VM, 4회씩; 합성기 프레임은 계속 움직이는 시험 창의 frame callback, 앱·셸 프레임은 각 프로그램의 커밋)

| 컨트롤 | 전 | 후 | 비고 |
|---|---|---|---|
| 독 아이콘 끌어서 순서 바꾸기 | **동작 안 함** (Plasma 6 TasksModel에 `launcherCount`가 없어 0 → 항상 0번 칸으로 고정), 끄는 동안 p95 63 / 최대 136 ms | 순서 바뀜(설정에 저장 확인), 아이콘이 포인터를 1:1로 따라오고 나머지는 140 ms 미끄러짐, p95 29.5 / 최대 31 ms | 버그 수정 |
| 창 이동 (제목 표시줄 500 px) | 합성 p95 20.8, 최대 31 ms, 25 ms 초과 1/146 | 변경 없음 | KWin |
| 창 크기 조절 (Meta+오른쪽 끌기) | p95 24, 최대 33 ms, 7/146 | 변경 없음 | 앱이 매 크기마다 다시 그림 |
| 화면 가장자리로 끌어 맞춤 | 왼쪽 절반 정확(0,28 640×772), 스냅 미리보기 표시, p95 30 ms | 변경 없음 | 맞춤 순간 창이 다시 그려지는 프레임 |
| Meta+←/→/↑ | 결과 정확, 키 → 다시 그림 2.8 / 6.3 / 8.7 ms | 변경 없음 | |
| Meta+↓ | 최대화 창을 **최소화**(KDE 기본 바인딩) | 변경 없음 | Windows는 먼저 복원. 바꿀지 결정 필요 |
| Alt+Tab | 전환 정확, p95 15.8, 최대 55 ms(첫 표시) | 변경 없음 | |
| 작업 보기 (Meta+W) | 합성 중앙값 29 ms(약 34 fps), 25 ms 초과 103/122 | 변경 없음 | KWin overview가 VMware GPU에서 한계. 실기기 미확인 |
| 볼륨 키 ↑/↓ / 음소거 (OSD) | 키 → OSD 1.7 / 1.5 / 3.5 ms, 5 %씩 정확 | 3.1 / 1.4 / 4.6 ms (코드 같음, 잡음) | |
| 밝기 키 | OSD 1.0 ms | 5.5 ms (잡음) | VM에 백라이트가 없어 값은 확인 불가 |
| 설정 볼륨 슬라이더 끌기 | 쓰기 59회/끌기, 프레임 p95 18.7 ms | 29.5회, p95 17.8 ms, 마지막 값 정확 | 앞 라운드 변경 확인 |
| 설정 야간 모드 강도 | — | — | VM은 감마 조절이 없어 야간 모드가 켜지지 않음: 미확인 |
| 설정 드롭다운 열기 (놓음 → 프레임) | 2.9 ms | 3.9 ms (코드 같음, 잡음) | |
| 휠 스크롤 15칸 ↓ + 15칸 ↑ | 설정 6.2 ms·p95 14 / 작업 관리자 6.1·20 | 7.5·25 / 6.3·22 (코드 같음) | 휠 → 프레임은 다음 화면 갱신까지의 대기(평균 반 프레임) |
| Store 홈 스크롤 | — | 휠 → 프레임 8.1 ms, p95 28.5; 느린 프레임은 처음 두 번에만(21, 10, 3, 0, 0) | 첫 스크롤에서 아이콘·글자 첫 업로드. 미수정 |
| 파일 탐색기 스크롤 (아이콘 95개) | — | 6.6 ms, p95 22.6, 5/230 | |
| 파일 → 바탕 화면 끌어 놓기 | 놓으면 Plasma의 이동/복사/링크 메뉴, 복사 결과 정확 | 같음 | |
| 파일 탐색기 상태 표시줄 | 좁은 창에서 선택 정보와 남은 공간 글자가 **겹침** | 왼쪽 글자 줄임(…), 900 px 미만에서는 남은 공간 숨김 | 버그 수정(화면 미재확인) |
| 터치패드 관성 스크롤, 작업 보기 제스처 | 미시험 (uinput 터치패드 미구현) | | |

### Store 첫 스크롤 (후속)

- 원인 나누기: 렌더 타이밍(`QSG_RENDER_TIMING`)으로 보면 스크롤 중 Store의 GUI 스레드(polish·sync)와 렌더 제출은
  0–1 ms이고, 느린 프레임은 모두 swap 대기(25–29 ms)입니다: VMware 가상 GPU에서 프레임을 끝내는 시간 또는 합성기
  쪽이지 앱의 CPU 일이 아닙니다. 같은 시험이 회차마다 크게 달랐고(같은 파일로 느린 프레임 0 → 20개), 다른 VM이 호스트
  GPU를 함께 쓰고 있었습니다.
- 바꾼 것: 앱 아이콘(`DelaySys/SAppIcon`)을 Qt Quick 이미지 스레드에서 화면 크기 그대로 읽음(syskit가 `image://icon`
  제공자를 등록, `asynchronous`, `sourceSize` = 표시 크기 × 화면 배율, mipmap 없음). 이전에는 테마 아이콘마다
  Kirigami.Icon이 GUI 스레드에서 SVG를 그렸습니다. 제공자가 모르는 이름(Flatpak 내보내기 등)은 그대로 Kirigami.Icon.
  카드 묶음은 보이는 범위(위아래 한 화면 여유) 밖에서 그리지 않음(불투명도 0, 배치 유지).
- 결과(번갈아 3쌍, 스크롤 3회): 느린 프레임 전 [23, 20, 2] [21, 20, 23] [21, 19, 21] → 후 [19, 12, 5] [18, 19, 11] [19, 19, 4].
  줄었지만 **목표(첫 스크롤부터 0) 미달**입니다. 남은 몫은 GPU 쪽이라 실기기에서 다시 재야 합니다.
- (2026-12-01) `image://icon` 제공자는 없앴습니다: Python 이미지 제공자가 GUI 스레드와 GIL을 두고 교착(Store "응답 없음")을
  일으켰습니다. 이제 아이콘 파일은 Python 스레드가 찾고(`iconResolver`, 첫 프레임 뒤에 시작) Qt Quick은 `file://`로 읽습니다.
  자세한 것은 아래 "버그 사냥 B" 절과 `docs/bughunt/area-b.md`.

## 버그 사냥 B 라운드: 모든 화면 요소 전/후 (2026-12-01, VM `areab`)

`optapp`의 전체 복제(설치된 DelayOS, Secure Boot, 4 vCPU, 6 GB, 3D, 1280×800). "전" = 저장소 HEAD 789ad07의 파일,
"후" = 이 라운드의 파일. 셸과 앱은 같은 세션에서 번갈아(셸 2쌍, 순서 뒤집음; 앱 4–5쌍) 바꿔 끼우고 쟀습니다. 호스트에서 다른
에이전트의 VM이 함께 돌아 쌍 사이 흔들림이 크고(같은 "전"이 3.2 → 3.9 ms), 그보다 작은 차이는 주장하지 않습니다.

### 셸 (WAYLAND_DEBUG, 놓음 → 팝업 첫 버퍼, 쌍별 중앙값 ms, n = 10씩)

| 경로 | 전 (1쌍 / 2쌍) | 후 (1쌍 / 2쌍) |
|---|---|---|
| 아무 클릭: 누름 → 첫 프레임 | 0.66 / 0.81 | 0.73 / 0.86 |
| 시작 (독) | 3.16 / 3.90 | 3.48 / 4.48 |
| 시작 (상단바 로고) | 3.36 / 4.37 | 4.11 / 4.44 |
| 명령 표시줄 | 1.91 / 2.68 | 2.10 / 2.50 |
| 제어 센터 | 5.00 / 6.93 | 6.25 / 6.08 |
| 달력 | 3.23 / 3.51 | 3.42 / 3.63 |
| Win+X / 독 앱 메뉴 | 1.94 / 2.23, 2.00 / 2.35 | 2.13 / 2.53, 2.09 / 2.43 |
| 바탕 화면 오른쪽 클릭 메뉴 (누름 → 화면) | 12.0 / 12.9 | 12.1 / 13.0 |
| 알림 배너 (`notify-send` → 화면) | 10.2 / 12.2 | 11.2 / 12.7 |
| 명령 표시줄 키 → 글자가 그려진 프레임 | 1.25 / 2.24 | 1.66 / 2.24 |

이 라운드의 셸 변경은 지연 경로를 바꾸지 않았습니다(색 토큰, 포커스, 위치 제한, 검색 결과 정리). 차이는 0.1–0.5 ms로 쌍 사이
흔들림 안이지만 "후"가 대체로 조금 높게 나왔으므로 실기기에서 다시 확인할 항목으로 남깁니다. plasmashell은 팝업 6종 × 100회
여닫은 뒤 RSS 544.8 → 542.8 MB, PSS 321 → 326 MB(첫 50회 뒤 이후 변화 없음): 누수 없음.

### 검색 (시작 / 명령 표시줄)

| | 전 | 후 |
|---|---|---|
| 마지막 키 → 최종 결과 행 (SearchModel 시각 기록) | 20–30 ms, 그리고 **+250 ms에 한 번 더** 바뀜 | 20–30 ms, 그 뒤 바뀌지 않음 |
| +250 ms의 갱신 | KRunner 웹 검색 기본값("DuckDuckGo에서 x 검색하기")이 늦게 도착: 우리 "웹에서 검색" 행과 중복, 화살표 선택이 맨 위로, 목록 전체 다시 그림 | 없음 (명시적 `gg:` 같은 키워드일 때만 그 행을 씀) |
| "calc" 결과 순서 | KCalc, LibreOffice Calc, lstopo, 계산기 … | 계산기, KCalc, LibreOffice Calc (DelayOS 앱 먼저) |
| 잡음 결과 | "Toggle Touchpad"(전역 단축키), Qt Designer/Linguist, lstopo, qvidcap, foot client 등 | krunner_keys 끔, 개발/시험 도구 14개 NoDisplay |
| 한글 입력 중인 글자 | 검색되지 않음 ("계산"을 치면 "ㄱ"으로 검색) | 조합 중인 글자까지 검색 |

"마지막 키 → 화면이 멈출 때까지"(프로토콜 기록의 마지막 커밋)는 전/후 모두 결과 수가 바뀌면 약 300 ms입니다: 창 높이가 바뀌는
애니메이션 시간이지 검색 시간이 아닙니다. KRunner 러너 스레드의 매칭(20–30 ms)이 남은 몫이고, GUI 스레드의 일은 키마다 1 ms 안팎입니다.

### 앱 시작 (uibench, 첫 버퍼까지, 미리 띄운 인터프리터 사용, 번갈아 쌍별 중앙값 ms)

| 앱 | 전 | 후 |
|---|---|---|
| 계산기 | 258 / 289 | 267 / 258 |
| 작업 관리자 | 290 / 288 | 292 / 286 |
| 파일 탐색기 (5쌍의 중앙값) | 317 | 327 (스레드를 첫 프레임 전에 시작하던 중간 버전은 +20) |
| Store | 344 / 420 | 406 / 357 |
| 설정 | 317 / 332 | 330 / 338 |

"후"만 잰 나머지 (n = 10, 따뜻함 / 차가움): 메모장 303 / 641, 캡처 도구 265 / 564, 시작하기 298 / 687, 드라이버 319 / 797,
Android 앱 296 / 640, 터미널 146 / 500, 작업 관리자 차가움 648, 계산기 차가움 570, 파일 탐색기 차가움 664, Store 차가움 691.
이미 열린 앱의 두 번째 시작(넘겨주기): 작업 관리자 11.4, 메모장 11.7, 캡처 도구 13.8 ms. 이 VM에서는 round 13의 VM보다 모든 앱이
20–40 ms 느리게 나와(같은 파일로) 표의 비교는 같은 줄 안에서만 의미가 있습니다. 파일 탐색기의 +10 ms는 원인을 나누지 못했습니다
(창 없이 잰 시작 단계별 CPU 시간은 전/후가 ±5 ms 안, QML의 Python 호출을 빼도 같음).

교착 수정(Python 이미지 제공자 제거)이 이 라운드의 앱 쪽 핵심 변경이고, 그 대가가 위의 0–10 ms입니다.

### 작업 관리자, 파일 탐색기, 유휴

| | 값 |
|---|---|
| 작업 관리자 새로 고침 (프로세스 59개): /proc 읽기(작업 스레드) / GUI 스레드 | 1.86 / 0.30 ms (이름순), 1.93 / 0.28 ms (CPU순) |
| 파일 탐색기 폴더 열기, 파일 10 000개: 읽기(작업 스레드) / GUI 스레드 | 106 / 7.2 ms (읽기의 25 %가 `stat` 시스템 호출) |
| 파일 1 000개 / 사진 30장 | 9.6 / 0.55 ms, 1.1 / 0.16 ms |
| 섬네일 | Python 스레드(최대 4개, 최근 요청 먼저)가 freedesktop 캐시 PNG를 만들고 QML은 파일로 읽음 |
| 유휴 60초 (로그인 직후) | plasmashell CPU 0.000 %, 깨어남 0.6/s; 시스템 전체 0.26 % |
| 작업 보기 (Meta+W / 독 버튼 → 활성) | 34 / 49 ms (KWin, 변경 없음) |
