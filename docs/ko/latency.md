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
| `workqueue.power_efficient=false` | 커널 옵션 (`delay-postinstall`, 기존 설치는 `delayos-settings-base`) | per-CPU 워크큐가 제 코어에서 돌게 함: 작업이 다른 코어로 옮겨 가며 생기는 캐시 미스와 깨우기 지연이 없음. linux-delayos는 `CONFIG_WQ_POWER_EFFICIENT_DEFAULT` 없이 빌드되므로(라운드 18 config) 여기서는 기본값을 적어 두는 것이고, 이 설정으로 빌드된 커널에서 효과가 있음(이전 빌드의 VM에서는 `Y`였음) |
| `usbhid.mousepoll=1 kbpoll=1 jspoll=1` | 커널 옵션 | usbhid가 커널에 내장(`CONFIG_USB_HID=y`)이라 커널 옵션이어야 함. 7.3.6 소스(`drivers/hid/usbhid/hid-core.c` `usbhid_start`, `usb_fill_int_urb`)로 확인: 값은 엔드포인트의 bInterval을 대신하고, **full-speed** 장치에서는 ms(1 = 1 ms = 1000 Hz), **high-speed/SuperSpeed** 장치에서는 지수(1 → 2^0 마이크로프레임 = 125 µs = 8000 Hz)로 해석됨. 그래서 어떤 장치도 느려지지 않음: 8 ms(125 Hz)를 요구하던 full-speed 키보드·패드·일반 마우스는 1 ms(평균 3.5 ms, 최악 7 ms 단축), 1 ms를 요구하던 high-speed 장치는 호스트가 125 µs마다 묻고(보고가 준비되는 즉시 가져감, 평균 최대 0.44 ms 단축), 8 kHz 마우스(bInterval 1)는 그대로 |
| 커널 감사 | 커널 기본값 | 새 설치에서 `audit=0`을 강제하지 않는다. NetworkManager가 절전 진입 시 감사 소켓을 열 수 있도록 유지한다. |
| USB HID 자동 절전 끔 | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` | 절전한 HID 장치는 첫 입력 전에 원격 깨우기 + 포트 재개(수 ms)가 필요. 키보드·마우스·패드만 `power/control=on` (VM에서 확인) |
| 게임만 즉시 표시(`MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`) | `delay-game` | vsync 대기열 1–2 프레임 제거. KWin의 "전체 화면 tearing 허용"(`kwinrc AllowTearing=true`, 이미 기본값)과 함께 완성된 프레임이 바로 나감. 데스크톱 앱이 찢어지므로 시스템 전체에는 넣지 않음. `present_mode=fifo`로 끔. gamescope 안에서는 설정하지 않음 |
| NVIDIA: `__GL_MaxFramesAllowed=1`, Reflex (`PROTON_ENABLE_NVAPI=1`, `DXVK_ENABLE_NVAPI=1`) | `delay-game` (NVIDIA 드라이버가 있을 때만) | GL 대기열 1프레임, D3D11/12 게임은 dxvk-nvapi를 통해 Reflex 사용 |
| 프레임 제한 `fps_cap=N` → `DXVK_FRAME_RATE`, `VKD3D_FRAME_RATE` | `delay-game` | VRR에서 주사율보다 몇 fps 낮게 묶을 때 MangoHud의 sleep 방식 대신 DXVK/VKD3D-Proton 자체 제한(프레임 페이싱이 더 고름) |
| `PROTON_ENABLE_WAYLAND=1` | 기본은 꺼짐. `delay-game`이 `gaming.conf`의 `proton_wayland=1`(또는 `DELAY_PROTON_WAYLAND=1`)일 때만 설정 (gamescope 안에서는 `--expose-wayland`가 없으면 설정하지 않음) | XWayland를 거치지 않음. **실험 기능.** proton-delayos 11.0.3-2부터 Wayland 드라이버(`winewayland`, 64·32비트)가 들어 있고 `proton` 스크립트가 이 변수를 읽습니다(`DISPLAY`를 빼고 `WINE_USE_EGL=1`을 설정). 12-26 확인(RTX 4060, Plasma): Wine 메모장은 64·32비트 모두 Wayland 창으로 뜸. Cyberpunk 2077은 실행기와 게임 창이 화면에 나오지 않음(프로세스는 돌고 드라이버는 로드됨). 그래서 기본값을 켜지 않습니다. 그 전 패키지(11.0.3-1)에는 드라이버가 없어 이 변수가 아무 효과도 없었습니다 |
| `SDL_VIDEODRIVER=wayland,x11` | `delay-game` (gamescope 안에서는 위와 같이 설정하지 않음: 게임이 gamescope 밖 데스크톱에 열리지 않도록) | SDL2 게임을 Wayland로, 안 되면 X11로. 단독 `wayland`는 일부 SDL2 게임을 깨뜨림. SDL3는 원래 Wayland 우선 |
| 타이머 슬랙 1 ns | `delay-game` (`/proc/<pid>/timerslack_ns`, fork/exec로 상속) | 기본 50 µs. 프레임 제한기와 sleep이 요청한 시각에 깨어남(0은 "기본값으로"라서 1) |
| gamescope 사전 설정 `--immediate-flips --force-grab-cursor` | `delay-game` (gamescope를 켰을 때만) | gamescope는 기본으로 vblank를 기다려 최대 1프레임 추가. 기본으로는 쓰지 않음(주사율에 묶이는 게임에서만 켜는 선택 사항) |
| `WINEDEBUG=-all` | `etc/environment.d/90-delayos.conf` | Wine 전용 변수라 다른 앱에 영향 없음. 일부 게임의 핫패스에서 찍히던 fixme 로그 제거 |
| PipeWire 퀀텀 상한 512 (48 kHz에서 10.7 ms) | `delay-gamemode` (게이밍 모드, `audio_quantum=`로 조정/0이면 끔) | `clock.max-quantum`만 512로 낮춤(강제 아님). pipewire-pulse 게임은 20–40 ms 버퍼를 요청해 그래프가 1024(21.3 ms)로 돌던 것이 512가 되고, 256·128을 직접 요청하는 PipeWire/JACK 게임은 그 값 그대로 돎. 예전의 `clock.force-quantum 256`은 브라우저·음성 채팅·블루투스까지 모두 5.3 ms로 묶고 PipeWire의 하한(VM 1024, 사용자가 pipewire.conf.d에 정한 값)도 무시했음: VM에서 pulse 프로그램 언더런이 15초당 256=197, 512=54–91, 1024=7–29회(가상 HDA 자체는 어느 값에서나 34회). 하한이 512보다 큰 PC(VM 포함)는 건드리지 않음. 끄면 원래 상한으로 복원. `audio_quantum=256`이면 상한 256 |
| 마우스 가속 flat | `delay-gamemode` (`mouse_flat=0`으로 끔) | KWin D-Bus로 "adaptive"였던 마우스만 flat으로, 끄면 되돌림(VM에서 확인). raw input 게임은 원래 무관 |
| NIC 인터럽트 병합 0, EEE 끔 | `delay-gamemode-root` + `ethtool` 패키지 | 수신 패킷을 rx-usecs(보통 20–100 µs, adaptive면 더)만큼 모았다가 인터럽트, EEE는 깨어날 때 16–30 µs. 이전 값을 저장했다가 정확히 복원. 지원하지 않는 드라이버(Wi-Fi, vmxnet3)는 건너뜀 |
| irqbalance 일시 정지 | `delay-gamemode-root` | 10초마다의 재배치가 게임 중 GPU/USB/NIC 인터럽트를 다른 코어로 옮김(캐시 콜드, 긴 프레임). 게이밍 모드 동안 현재 배치 유지, 끄면 다시 시작 (VM에서 확인) |
| USB 오디오 자동 절전 끔 (라운드 18) | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` (클래스 01) | USB 헤드셋·동글·DAC·마이크가 마이크가 닫히면 절전에 들어가, 다음 음성 채팅 키나 통화가 USB 깨우기를 먼저 기다렸음(수십 ms, 일부 헤드셋은 깨어날 때 딸깍 소리나 끊김) |
| 라이브 = 설치본 (라운드 18) | `build.sh` `LIVE_OPTS`, `thermald` 링크 | 라이브 USB도 설치본과 같은 지연 옵션으로 부팅(`usbhid.*poll=1`, `nvme_core.default_ps_max_latency_us=0`, `workqueue.power_efficient=false`)하고 thermald도 실행. thermald는 이제 Intel CPU에서만 시작(드롭인 `thermald.service.d/10-delay-intel.conf`. AMD에서는 오류로 끝나 실패한 유닛으로 보였음) |
| 전원 연결 시 PCIe ASPM 끔, 라이브·설치본 (라운드 18) | `usr/lib/delayos/delay-pcie-pm`, `62-delay-pcie-pm.rules` | GPU·NVMe·USB·사운드 링크가 전송 사이에 잠들지 않음(L1 해제 2~100+ µs), 망가진 ASPM(AER 오류 폭주, NVMe/NIC 끊김) 원인 제거. 배터리: 펌웨어 기본 |
| `skew_tick=1`, `kernel.timer_migration=0`, `rq_affinity=2` (라운드 18) | 커널 옵션, `99-delay-performance.conf`, `60-delayos-iosched.rules` | CPU별 틱 엇갈림(jiffies 잠금 경쟁 감소), 타이머가 제 CPU에 남음(게임 코어로 넘어가지 않음), I/O 완료가 요청한 CPU에서 |
| 유선 Xbox 패드(xpad) 자동 절전 안 함 (라운드 18) | `50-delay-usb-hid-pm.rules` | xpad 장치는 HID가 아니라 벤더 클래스 ff: HID 규칙이 놓쳤음 |
| NVIDIA `NVreg_TemporaryFilePath=/var/tmp` (라운드 18, 안정성) | `etc/modprobe.d/delay.conf` | 절전 때 VRAM을 RAM 기반 /tmp 대신 디스크에 저장(RTX 5080은 16 GB: RAM이 모자라면 절전 실패나 검은 화면 복귀) |

## 이미 들어 있던 것 (확인만 함)

| 항목 | 상태 |
|---|---|
| `nowatchdog`, iTCO_wdt/sp5100_tco/wdat_wdt 블랙리스트, `kernel.nmi_watchdog=0` | 있음 |
| `split_lock_detect=off` | 있음 |
| PREEMPT full, 1000 Hz | 커널 설정 (`preempt=full` 불필요) |
| ntsync 모듈 부팅 시 로드, `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`/`PROTON_ENABLE_NTSYNC=1` | 있음 (VM에서 확인) |
| 커널 BORE 스케줄러, 기본으로 sched-ext 안 씀(Round 17: scx_lavd보다 깨우기 지연이 낮음, 측정); 게이밍 모드에서 스케줄러를 바꾸지 않음 | 있음 (scx_lavd/bpfland는 설정에서 고르는 실험 옵션) |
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
| `pcie_aspm=off` (부팅 옵션) | 노트북 배터리에서도 전력/발열 손해. 대신(라운드 18) 실행 중에 전원 따라 바꿈: 전원 연결·데스크톱은 `performance`, 배터리는 펌웨어 기본(`delay-pcie-pm`, 위) |
| `nohz_full`, `isolcpus` | 원 가이드 저자도 이득 없음. 게임은 많은 스레드를 씀 |
| `threadirqs` + rtirq 우선순위 | 우선순위 조정 없이 켜면 오히려 인터럽트 처리가 늦어지고, 조정은 장치마다 달라 일반 배포 기본값으로 부적합. VM에서 측정 불가 |
| `nosoftlockup`, `tsc=reliable` | `nowatchdog`이 소프트 락업 감지를 이미 끔. `tsc=reliable`은 TSC 검사를 건너뛰어 TSC가 깨진 펌웨어에서 위험(안정성 우선). (`skew_tick=1`, `kernel.timer_migration=0`은 여기 있었고 라운드 18부터 적용: 작은 이득, 안정성 위험 없음) |
| libinput 디바운스 끔 (`ModelBouncingKeys`) | libinput은 튀는(bouncing) 스위치가 감지될 때만 디바운스를 켜고 누름은 지연하지 않음. 정상 마우스에서 이득 0, 낡은 스위치에서는 더블클릭이 생김 |
| `KWIN_DRM_NO_AMS=1` | AMS는 atomic modesetting. 커널 6.8+와 KWin 6은 atomic async flip으로 tearing을 하므로 필요 없고, 끄면 VRR·HDR·다중 모니터가 깨질 수 있음 |
| KWin `LatencyPolicy` | KWin 6.8 바이너리에 이 키가 없음(`strings libkwin.so.6`): 이미 읽히지 않는 설정. KWin은 렌더 시간을 재서 합성 시점을 스스로 잡고, 안전 여유는 `KWIN_DRM_OVERRIDE_SAFETY_MARGIN`으로만 바뀜. 그 여유는 데스크톱 합성에만 쓰이고, 전체 화면 게임은 tearing(비동기 플립) + 직접 스캔아웃으로 합성 일정을 거치지 않으므로 줄이지 않음(놓친 프레임만 늘어남) |
| `MESA_VK_WSI_PRESENT_MODE` 시스템 전체 | 데스크톱 앱이 찢어짐. 게임에만(`delay-game`) |
| `PROTON_ENABLE_WAYLAND`를 Steam 전체 기본값으로 | Steam 오버레이와 일부 실행기, 게임 안 한글 입력(IME)이 winewayland에서 제한적. `delay-game`을 쓴 게임에만 |
| `mesa_glthread=true` 강제 | Mesa가 drirc로 앱별로 켬. 전체 강제는 일부 GL 게임을 깨뜨림 |
| Mesa anti-lag 레이어 (VK_AMD_anti_lag) | Arch의 Mesa 패키지에 레이어가 없음(implicit layer는 device_select뿐). 들어오면 DXVK가 자동 사용 |
| low_latency_layer, LatencyFleX | 안티치트 차단 위험(CS2, The Finals, Overwatch 등에서 보고). 패키지하지 않음. 라이선스 확인 전 배포하지 않음 |
| dxvk-gplasync, "DXVK low latency" 포크 | 안티치트 위험, 비공식 빌드. 기본은 Proton의 DXVK(GPL) 유지 |
| `net.core.busy_poll/busy_read` (항상 켜기) | 수 µs 이득인데 게임 서버 왕복은 ms 단위, 대신 CPU를 계속 씀. 게이밍 모드 중에만 적용 (50 µs, 아래 참고) |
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
| 일반 스레드 깨우기 (게임 스레드) | 수십 µs | 커널 BORE 스케줄러, 타이머 슬랙 1 ns(`delay-game`) | p99 766–784 µs | 위와 같음 |
| 합성기 | 전체 화면 게임: 0 (직접 스캔아웃 + tearing) | `AllowTearing=true`, 즉시 표시(`delay-game`) | VM에는 직접 스캔아웃 없음 | 설정 확인 |
| 스캔아웃 | 1 / 주사율 | VRR "자동" (`delay-display-defaults`가 설정, 라운드 17) | — | 하한 |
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
- 부하 중에만 넘으면: 게이밍 모드를 켜고 다시 재세요(성능 거버너/EPP, irqbalance 정지).
- 입력 경로가 넘으면: 같은 시간에 돌아가는 프로그램(브라우저 영상 등)을 끄고 다시 재세요.
- 마우스 간격이 1000 µs보다 길면: 마우스 자체가 125/500 Hz입니다(제조사 소프트웨어 설정) 또는
  `usbhid.mousepoll`이 커널 옵션에 없습니다.

## 되돌리기

- 커널 옵션: `/etc/default/grub`의 `GRUB_CMDLINE_LINUX_DEFAULT`에서 지우고 `sudo grub-mkconfig -o /boot/grub/grub.cfg`.
  (`usbhid.mousepoll=1`이 맞지 않는 오래된 장치가 있으면 그 옵션만 지우면 됩니다.)
- 게임별: `~/.config/delayos/gaming.conf`에 `present_mode=fifo`, `proton_wayland=1`, `fps_cap=141`,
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

## 애니메이션 라운드 2 (2026-12-01, VM `areab`): 움직임 추가 + 다시 최적화

"전" = 저장소 HEAD 24edcca의 파일, "후" = 이 라운드. 같은 세션에서 두 판을 번갈아 끼우고(쌍 2개, 두 번째 쌍은 순서
반대, plasmashell은 매번 `WAYLAND_DEBUG`로 다시 시작) 쟀습니다. 값은 각 회차의 중앙값(ms), "전 1회 / 2회 | 후 1회 / 2회".
움직임은 모두 불투명도·크기·이동만 쓰고, 입력 다음 프레임에 이미 새 상태(새 내용, 옮겨진 선택)가 그려집니다. 그래서 아래의
"입력 → 첫 프레임"은 움직임의 길이와 상관없이 그 입력에 대한 GUI 스레드의 일입니다. 자세한 목록은 `docs/bughunt/area-b.md` Round 2.

### 셸: 입력 → 첫 프레임과 움직이는 동안의 프레임 간격

| 경로 | 전 | 후 | 바꾼 것 |
|---|---|---|---|
| 시작 열기 (독) 놓음 → 팝업 첫 버퍼 | 4.08 / 3.90 | **1.95 / 2.18** | 추천(최근 파일) 목록을 열 때가 아니라 닫힌 뒤에 다시 읽음(활동 DB 조회 + 격자 재구성이 첫 프레임 앞에 있었음) |
| 시작 열기 (상단바 로고) | 4.78 / 3.66 | **2.29 / 2.26** | 같음 |
| 제어 센터 열기 | 8.44 / 8.17 | **5.37 / 4.45** | 상태 도우미 두 개(nmcli, `delay-perfmode get`)를 첫 프레임 뒤(60 ms)에 실행: 프로세스 시작(fork)이 GUI 스레드에서 첫 프레임을 붙잡고 있었음 |
| 명령 표시줄 / 달력 / Win+X 열기 | 2.31 / 1.84, 3.55 / 2.75, 2.46 / 2.08 | 2.04 / 2.14, 3.33 / 3.55, 2.32 / 1.99 | 같음 (잡음 안) |
| 명령 표시줄 글자 키 → 프레임 (sbench) | 2.06 / 1.51 | **0.84 / 0.86** | 결과 행을 고정 칸으로: 키마다 모든 행을 없애고 다시 만들던 것을 내용만 바꿈 |
| 시작 글자 키 → 프레임 | 1.18 / 0.83 | 0.78 / 0.90 | 같음 |
| 명령 표시줄 글자 키 → 프레임 (r2bench) | 1.76 / 1.12 | 0.78 / 1.36 | 같음 |
| 시작 ↓/↑ (선택) | 1.03 / 0.97 | **0.51 / 0.52** | 행마다 색을 바꾸던 선택 대신 하나의 알약이 미끄러짐 |
| 명령 표시줄 ↓/↑ | 0.99 / 0.70 | 0.60 / 0.73 | 같음 (ListView highlight) |
| Win+X ↓/↑ | 1.11 / 0.74 | 0.74 / 0.88 | 미끄러지는 키보드 강조 |
| 달력 달 바꾸기 (↓/↑) | 4.72 / 4.94 | **2.20 / 2.02** | 42칸을 고정하고 날짜만 바꿈(달마다 42칸을 다시 만들었음) |
| 클립보드 Delete | 4.05 / 3.40 | 3.28 / 3.52 | 삭제 애니메이션 추가, 시간은 같음 |
| 시작: 마지막 ⌫ (결과 → 고정됨) | 1.63 / 1.35 | 1.34 / 1.63 | 패널 교체 애니메이션 추가, 시간은 같음 |

움직이는 동안의 25 ms(1.5프레임) 넘는 간격 / 프레임 수(입력 뒤 첫 커밋부터 60 ms 넘게 쉬기 전까지):

| 경로 | 전 | 후 |
|---|---|---|
| 시작 글자 키 | 8/192, 7/192 | **0/356, 0/355** |
| 명령 표시줄 글자 키 | 12/126, 13/126 | **0/267, 1/275** |
| 명령 표시줄 ↓/↑ | 7/219, 6/218 | 0/183, 1/181 |
| 시작 ↓/↑ | 0/0, 1/2 (움직임 없음) | 1/183, 2/178 |
| Win+X ↓/↑ | 1/180, 0/180 | 1/234, 0/240 |
| 달력 달 | 0/0 (움직임 없음) | 1/162, 1/162 |
| 클립보드 Delete | 0/128, 2/128 | 1/140, 0/140 |

새 움직임의 프레임 간격 p95는 16.7–19 ms(60 Hz 한 프레임)이고, 끊김은 회차당 0–2개로 전과 같은 수준입니다(전의 글자 키
끊김 7–13개는 행을 다시 만드는 프레임). 나머지 팝업(바탕 화면·독·상단바 메뉴, 알림 배너)은 0.1–1.9 ms 안에서 같습니다.

"마지막 키 → 결과가 멈출 때까지"(searchbench: 450 ms 안의 마지막 커밋)는 40 → 130 ms로 늘었습니다. 결과가 늦게 나오는 것이
아니라, 바뀐 행이 150 ms(`swapMs`) 동안 자리를 잡는 움직임이 그 뒤에 이어지기 때문입니다: 결과 행은 SearchModel이 행을 바꾸는
같은 프레임에 그려지고(코드 경로 같음), 그 프레임까지의 GUI 스레드 일은 위 표처럼 줄었습니다. "firefox"·"nomatch"(웹 검색 러너를
기다리는 질의)는 286 → 285 ms로 같습니다.

### 앱 첫 프레임과 작업 관리자 (uibench, 미리 띄운 인터프리터, 번갈아 6회 × 8번)

| 앱 | 전 (3회의 중앙값) | 평균 | 후 (3회) | 평균 |
|---|---|---|---|---|
| 계산기 | 286 / 293 / 283 | 288 | 276 / 282 / 272 | 277 |
| 작업 관리자 | 307 / 332 / 318 | 319 | 319 / 329 / 299 | 316 |
| 파일 탐색기 | 395 / 396 / 367 | 386 | 361 / 385 / 339 | 362 |
| Store | 413 / 440 / 395 | 416 | 418 / 400 / 405 | 408 |
| 설정 | 345 / 341 / 338 | 341 | 353 / 354 / 324 | 344 |
| 작업 관리자 새로 고침, GUI 스레드 (프로세스 순 / CPU 순) | 0.11–0.17 / 0.10–0.17 | | 0.11–0.15 / 0.14–0.17 | |
| 작업 관리자 /proc 읽기 (작업 스레드) | 0.67–1.04 | | 0.81–0.99 | |

앱 쪽 변경(키보드 포커스, 포커스 링, 드롭다운·확장·설치 버튼의 움직임)은 첫 프레임을 늘리지 않았습니다(차이는 회차 사이 흔들림
±25 ms 안). 포커스 링은 프로그램마다 하나이고(Theme이 만들어 포커스를 받은 컨트롤로 옮김), 컨트롤마다 늘어난 것은 속성 몇 개와
키 처리기뿐이라 페이지를 만드는 시간에 항목이 더해지지 않습니다. 처음 측정에서 작업 관리자와 파일 탐색기가 "no frame"이었던
것은 이 라운드의 편집 실수(두 줄이 한 줄로 붙어 QML 구문 오류)였고, 고친 뒤 모든 앱을 다시 띄워 확인하고 다시 쟀습니다.

### 남은 것 (0.1 ms까지 가지 못한 이유)

- 팝업 첫 버퍼 2–5 ms의 대부분은 창 표시(Wayland 표면 매핑, KWin 블러 영역, 첫 장면 그래프 동기화)이고 QML 쪽 일은 위에서 뺀
  것이 마지막 큰 덩어리였습니다. 입력 → 첫 프레임 0.5–0.9 ms는 VM의 깨우기·합성 주기가 차지합니다.
- 바탕 화면 오른쪽 클릭 메뉴 10–11 ms는 C++ 플러그인(`org.delayos.desktopmenu`)이 메뉴를 만드는 시간으로 이번 범위(QML) 밖입니다.
- 앱 첫 프레임 260–450 ms는 Python + Qt Quick 시작이고 이 라운드의 QML 변경은 그 안에서 잡음 수준입니다.
## Round 3 polish (2026-12-01, VM `t12sb`): 다시 측정

자세한 내용은 `docs/bughunt/round3-polish.md` §5. "전" = 69ef61e의 앱 파일, "후" = 3efee1a(설정·Store·DelayStrap 수정과
앱 움직임). 같은 세션에서 A B B A로 바꿔 끼우고, 바꿀 때마다 한 번 데워 놓은 뒤 `uibench.py launch -n 5`(미리 띄운 인터프리터),
앱마다 떠 있던 인스턴스는 매번 끝냄. 값은 회차별 중앙값(ms), "1회 / 2회".

| 앱 첫 프레임 | 전 | 후 |
|---|---|---|
| 설정 | 195 / 177 | 180 / 169 |
| Store | 316 / 255 | 249 / 251 |
| 작업 관리자 | 183 / 178 | 157 / 158 |
| DelayStrap | 193 / 175 | 168 / 172 |
| 드라이버 | 192 / 170 | 173 / 171 |
| 시작하기 | 165 / 164 | 155 / 155 |
| Android 앱 | 171 / 180 | 170 / 177 |
| 파일 탐색기 (n = 6, 3회) | 232 / 219 / 232 | 229 / 221 / 214 |
| 작업 관리자 새로 고침, GUI 스레드 | 0.21–0.25 | 0.23–0.25 |
| 작업 관리자 /proc 읽기, 작업 스레드 | 1.39–1.64 | 1.56–1.67 |

느려진 앱은 없습니다(첫 "전" 회차가 가장 느린 것은 교체 직후 VM의 데워짐). 이 VM(`t12sb`)은 `areab`보다 앱 시작이 100 ms
가량 빨라 위의 앞선 표와는 같은 줄 안에서만 비교합니다. 셸(시작 메뉴 키 입력)은 round3-polish.md §5.

## 2026-12-02: 디스플레이 주사율·해상도, 게임 네트워크, 오디오 지연

### 디스플레이 (설정 › 시스템 › 디스플레이, `sb/display.py`)
- **해상도를 바꾸면 60 Hz로 떨어지던 버그**: 해상도 목록이 크기마다 kscreen-doctor가 처음 준 모드(대개 60 Hz)를 썼고, 그 주사율로 모드를 바꿨음. 이제 현재 주사율을 넘기고, 새 크기에서 가장 가까운 주사율(없으면 가장 높은 것)을 모드 id로 고름. 주사율 변경도 `WxH@R` 대신 모드 id(`set_rate`): 59.94와 60이 같은 이름으로 섞이지 않음.
- **모든 해상도**: 16:9·16:10·4:3·5:4·21:9·32:9의 흔한 해상도를 모니터의 최대 크기까지 목록에 넣음. 모니터가 직접 주지 않는 크기는 "(사용자 지정)"으로 보이고, 고르면 KWin 사용자 지정 모드(`kscreen-doctor addCustomMode`, CVT reduced blanking, 지금 주사율 그대로)로 추가됨. 예: 240 Hz 모니터에서 1440 × 1080 240 Hz.
- **안전장치**: 바꾼 뒤 "이 디스플레이 설정을 유지할까요?" 15초 카운트다운. 답이 없으면 이전 모드로. 화면이 검게 나와 아무것도 못 눌러도, 설정 창이 닫혀도 백엔드 타이머(20초)가 되돌림.

### 게임 네트워크
- 유선 NIC: 전원 연결 중(데스크톱은 항상) EEE와 PCIe ASPM L1 끔 (`delay-net-latency`, `62-delay-net-latency.rules`). 예전에는 게이밍 모드 중에만 EEE를 껐고 ASPM은 그대로였음 (r8125/I225/I226 핑 튐의 흔한 원인). 배터리로 가면 이 스크립트가 끈 것만 되돌림.
- 게이밍 모드 중: 소켓 busy polling (`net.core.busy_poll`/`busy_read` = 50 µs), Wi-Fi 절전 끔(배터리여도). 끝나면 원래 값.
- Wi-Fi 드라이버: iwlmvm `power_scheme=1`, MediaTek mt7921e/mt7925e와 Realtek rtw88/rtw89 PCIe ASPM 끔 (`modprobe.d/delay.conf`).
- `net.ipv4.tcp_notsent_lowat = 131072`: TCP 게임·음성이 큰 업로드 뒤에 줄 서지 않음.

### 오디오
- PipeWire 기본 주기 1024 → 256 샘플 (48 kHz에서 21 → 5.3 ms), 최대 8192 → 2048 (`usr/share/pipewire/pipewire.conf.d/50-delayos-lowlatency.conf`), 48 kHz 고정.
- pipewire-pulse (Proton/Wine 게임, Discord, Steam): 기본 요청 크기 20 ms → 5.3 ms.
- WirePlumber: 출력 장치를 5초 무음 뒤 잠재우지 않음 (첫 소리가 늦거나 잘리던 것). 마이크는 그대로 닫힘.
- 지지직거리는 PC: `pw-metadata -n settings 0 clock.force-quantum 512` (즉시), 또는 `~/.config/pipewire/pipewire.conf.d/`에서 `default.clock.quantum`을 512로.

### 게임용 튜닝 2차 (같은 날)
- 게이밍 모드 중 추가: PCIe ASPM 정책 `performance` (GPU·NVMe·NIC 링크가 L1에서 깨어나는 2~70 µs 없음), khugepaged 병합 멈춤 (게임 mmap 잠금 대기 없음), Intel iGPU 최저 클럭을 효율 클럭(RP1/RPe)까지 올림 (최대가 아님: 노트북 CPU 부스트를 뺏지 않게; 사용자가 더 높게 둔 값은 그대로). 끝나면 전부 원래 값.
- sysctl: `vm.stat_interval = 10`, `vm.page_lock_unfairness = 1`, 소켓 버퍼 최대 16 MiB (`rmem_max`/`wmem_max`, TCP 자동 조정 상한), `udp_rmem_min`/`udp_wmem_min` 16 KiB. 게임이 요청한 UDP 버퍼가 208 KiB로 잘려 패킷이 버려지던 것 (러버밴딩).
- systemd-resolved: LLMNR 끔 (없는 이름이 약 1초 기다리던 것), `StaleRetentionSec=1d` (DNS 서버가 답하지 않아도 캐시로 바로).
- 하지 않은 것: Steam 게임 전체에 `delay-game` 자동 적용. 들어가는 Proton은 이 저장소에서 빌드하지 않고, 사용자 Steam 설정(localconfig.vdf)을 고쳐야 해서 테스트 없이는 넣지 않음. 지금은 게임 속성 › 시작 옵션에 `delay-game %command%`.

### 3차: Steam 게임 자동 최적화, NVIDIA 프레임 페이싱
- `delay-steam-launch` (설정 › 시스템 › 도구 › "Steam 게임 자동 최적화", 2026-12-10부터 새 사용자는 기본 켜짐, 스위치로 끔): 켜면 시작 옵션이 비어 있는 모든 설치된 Steam 게임에 `delay-game %command%`를 넣음. 새로 설치한 게임은 다음 로그인 때. Steam이 실행 중이면 쓰지 않음 (Steam이 종료하면서 덮어쓰기 때문). 사용자가 직접 넣은 옵션, Proton·Steam Linux Runtime·재배포 패키지는 건드리지 않음. 끄면 이 도구가 넣었고 아직 그대로인 것만 비움. localconfig.vdf는 바이트 그대로 다시 쓰고 (한글·이스케이프 포함, Windows에서 가짜 Steam 폴더로 검증), 처음 한 번 `.delayos-bak` 백업.
- NVIDIA: `NVreg_RegistryDwords=RMIntrLockingMode=1` (555+ 드라이버; 고주사율·VRR 프레임 간격 안정).

### VM 테스트 (2026-12-02, VMware 라이브 ISO 2026.12.02 + 변경 파일, linux-delayos 7.3.6)
- 시스템 22개 통과: sysctl (systemd-sysctl 경고 없음), resolved, PipeWire·WirePlumber 재시작·설정 병합, 출력 장치 suspend 0, modprobe.d 파싱. 게이밍 모드 켜기/끄기 9개 통과 (바뀐 값 전부 원래대로). 디스플레이 백엔드 10개 통과 (실제 KWin: 주사율 유지, 20초 자동 되돌리기, 사용자 지정 2560×1440 적용·유지). 설정 앱: 디스플레이 해상도 목록, "유지할까요?" 카운트다운 후 자동 복귀, 도구 › Steam 자동 최적화 스위치 (실제로 localconfig.vdf에 씀), 검색. delay-steam-launch 실제 리눅스 테스트 통과.
- 테스트로 고친 것: `tcp_rmem` 최대 16 MiB가 커널 7.3 기본 32 MiB를 낮추고 있었음 → 32 MiB 유지. LLMNR은 기존 `20-delay.conf`가 이미 끔 → 새 파일 삭제, `StaleRetentionSec`만 합침. PipeWire `max-quantum` 2048 → 1024: 버퍼를 직접 크게 요청하는 클라이언트(2초 요청 → node.latency 8192)는 pulse 설정·pulse.rules로 줄지 않고 max-quantum이 상한이었음 (43 → 21 ms; 안정 상태 10초 끊김 0회, VM에서도). busy polling: VM에서 단독으로 매번 더 나빠서 (3회) VM에서는 켜지 않음; 실제 PC 효과는 아직 미측정. 해상도 드롭다운 폭 180 → 230 ("(사용자 지정)" 잘림).
- VM에서 잴 수 없었던 것: 주사율 여러 개 (가상 화면 60 Hz뿐), EEE·ASPM (vmxnet3에 없음), 게임 네트워크 지연 (VMware NAT ping의 흔들림이 차이보다 큼: 게이밍 켜기/끄기 3회 727/602, 760/760, 624/621 µs), 스케줄러 p99 (VM vCPU 스케줄링 탓에 켜기/끄기 모두 약 900 µs).
### 2026-12-02 (밤): VMware에서 소리가 늦고 네트워크가 순간이동하던 원인 (VM `t1`, 4 vCPU, HDA 소리 카드)
- **소리 ~190 ms 지연**: WirePlumber 기본 `alsa-vm.conf`가 VMware 소리 카드에 `api.alsa.headroom = 8192` (170 ms) + period 1024를 줌. `zz-delayos-vm-audio.conf`가 VM에서만 period 512 / headroom 1024 (약 31 ms)로 줄임. 4 vCPU 가득 부하 + 12 s 톤에서 xrun 수가 기본값과 같고 (128/256은 더 많음), 그래서 512/1024.
- **VM에서 출력 장치를 안 재우면 안 됨**: `session.suspend-timeout-seconds = 0` (맨몸 PC용)이 VM의 가상 HDA에서는 열린 채 놀 때 초당 ~15번 underrun을 내고 PipeWire 실시간 스레드가 CPU 40 %를 먹음. 이 상태에서 게이트웨이 ping이 평균 0.07 ms → 2.6 ms, 최대 30~500 ms로 튐 (PipeWire를 끄면 바로 0.07 ms). 소리·네트워크 모두 이것 하나로 흔들렸음. VM에서는 5초 뒤 재우도록 되돌림 (재운 뒤 ERR 증가 0, CPU 0 %, ping 0.07 ms; 재생 중에도 평균 0.14 ms).
- 효과 없던 것 (측정함): 핑 프로세스·ksoftirqd를 SCHED_FIFO로 올리기, 호스트 타이머 해상도 1 ms, 게스트에서 CPU를 쉬지 않게 하기 (spinner는 오히려 악화), LAVD ↔ EEVDF 전환. 부하 4~6코어에서 남는 드문 튐 (4회 중 1회 약 300 ms)은 호스트(VMware NAT) 쪽.

## 라운드 15 (2026-12-04)

자세한 내용과 측정값: docs/reports/round15-audio-net.md, round15-gaming.md, round15-kernel.md.

- **오디오:** pipewire-pulse의 하한(`pulse.min.req/min.frag/min.quantum`)을 128에서 PipeWire 기본값 256/48000으로 되돌렸습니다. 2~10 ms를 요청하는 pulse 클라이언트 하나가 그래프 전체를 128프레임(2.7 ms)까지 끌어내려 실제 사운드카드에서 지직거림이 났습니다. 효과가 없던 `stream.properties node.latency` 줄은 지웠습니다(pipewire-pulse가 연결할 때 덮어씀). `delay-gamemode`의 max-quantum 설명은 실제 값 1024로 고쳤습니다.
- **블루투스:** `btusb enable_autosuspend=0`. 커널의 2초 자동 절전 때문에 컨트롤러·마우스·헤드셋의 첫 입력이 USB 깨우기(수~20 ms 이상)를 기다렸습니다.
- **유선랜 EEE:** EEE를 바꾸면 링크가 다시 협상되어 1~3초 동안 네트워크가 끊깁니다. `delay-net-latency`는 링크가 내려가 있을 때(부팅 직후, 케이블이 빠졌을 때)만 EEE를 바꾸고, `delay-gamemode-root`는 링크가 올라와 있으면 EEE를 건드리지 않습니다. ixgbe(10 GbE)는 코얼레싱 변경에 카드를 리셋하므로 게이밍 모드에서 건너뜁니다. USB 랜 어댑터는 전원 연결 중에 USB 자동 절전을 끕니다.
- **게임 우선순위:** 옛 ananicy 규칙이 일부 런처(Steam, Ubisoft Connect, EA app, Heroic, Wine explorer/services, EAC start_protected_game 등)를 배경 등급에 두어, 런처에서 시작한 게임이 SCHED_IDLE·nice 16·idle I/O를 물려받았습니다. `00-delayos/launchers.rules`(런처 26개 중립 값)와 게임 시작 훅의 `game_prio_fix`(nice -5, I/O best-effort 0, 타이머 슬랙 1 ns)로 고쳤습니다. 이제 ananicy-cpp는 DelayOS 자체 규칙만 씁니다.
- **게이밍 모드:** 훅 순서 경쟁(시작/끝이 뒤바뀌어 부스트가 게임 중 풀리던 문제)은 GameMode의 실제 게임 목록으로 판단합니다. sched-ext가 없던 PC에서 게임 뒤에 scx_lavd를 켜던 버그를 고쳤습니다.
- **커널 7.3.7-1:** `WQ_POWER_EFFICIENT_DEFAULT`, `ZSWAP_DEFAULT_ON`, `ACPI_DEBUG`, `PM_DEBUG`, `X86_BOOTPARAM_MEMORY_CORRUPTION_CHECK`(60초 타이머), `DEBUG_SHIRQ`, `MMIOTRACE`, `DM_DEBUG` 끔. `NR_CPUS` 8192 → 512(MAXSMP 끔: CPU 마스크가 스택에 놓임).

## 라운드 17: 디스플레이·입력·오디오·GPU (2026-12-04)

코드와 설정만 바꿨고 아직 측정하지 않았습니다. **실기 확인 필요**라고 적은 것은 VM에서 볼 수 없습니다
(가상 화면은 60 Hz 모드 하나뿐이고 VRR·HDR·tearing이 없음).

### 디스플레이 기본값 (`delay-display-defaults`)
- **최고 주사율, VRR "자동":** KWin은 처음 보는 모니터에 이미 기본 크기·최고 주사율(50 Hz 이상, KWin
  `outputconfigurationstore.cpp`의 `chooseMode`)을 주지만 **VRR은 "사용 안 함"**(`generateConfig`:
  `vrrPolicy … value_or(VrrPolicy::Never)`)이고, 예전 설정이 남긴 느린 모드는 그대로 둡니다. 여기 있던 "KWin 6 기본이
  자동" 설명은 틀렸습니다. `usr/lib/delayos/delay-display-defaults`(사용자 유닛 `delay-display-defaults.service`)가
  모니터마다 한 번, 기본 크기·최고 주사율과 VRR "자동"(전체 화면 게임에서만 VRR)을 설정합니다(VRR은 지원하는 모니터만).
- **실행 시점, 데몬 없음:** 로그인 때(`/etc/xdg/autostart/org.delayos.Session.desktop`)와 디스플레이를
  연결·분리할 때(KWin 스크립트 `delayos_displaydefaults`: `workspace.screensChanged` → systemd `StartUnit`). 한 번에
  `kscreen-doctor -j` 한 번.
- **직접 바꾼 설정은 그대로:** 모니터마다(EDID sha256, 없으면 커넥터 이름) 설정한 값을
  `~/.local/state/delayos/display-defaults.json`에 기억합니다. 나중에 모드나 VRR 정책이 그 값과 다르면 사람이 바꾼
  것으로 보고 그 설정은 다시 건드리지 않습니다. 처음 볼 때 기본 크기가 아니면 직접 고른 것으로 봅니다. 예외 하나:
  이미 설치된 PC에서 첫 실행은 일부러 고른 "기본 크기 60 Hz"나 "VRR 사용 안 함"을 KWin 기본값과 구별할 수 없어 한 번
  올립니다. 설정 › 디스플레이에서 되돌리면 그 뒤로는 그대로입니다. VM에서는 실행하지 않습니다
  (`ConditionVirtualization=no`; VM은 `delay-vm-autofit`가 호스트 창 크기를 따름).
  확인: `/usr/lib/delayos/delay-display-defaults --dry-run` (VM에서도 됨).
- **설정 › 디스플레이:** VRR 선택(사용 안 함 / 항상 / 전체 화면 앱에서만)은 이미 있었고, 이제 VRR이 없는 디스플레이에서는
  "이 디스플레이는 VRR을 지원하지 않습니다"로 꺼져 보입니다(kscreen-doctor는 지원하는 출력에만 `vrrPolicy`를 씀).
  새로: **HDR**과 **넓은 색 영역** 스위치. 그 기능을 알리는 디스플레이에서만 보입니다
  (`kscreen-doctor output.N.hdr|wcg.enable|disable`). 둘 다 기본은 꺼짐.
- **Tearing:** `kwinrc [Compositing] AllowTearing=true`(KWin 기본값, 명시만) + `delay-game`의 즉시 표시. KWin에는
  tearing 창 규칙이 없고, 게임이 tearing-control 프로토콜로 요청합니다(Mesa WSI `immediate`, Xwayland 비동기 플립).
  **실기 확인 필요.**
- **합성기 키:** KWin master의 `kwin.kcfg`에서 `[Compositing]` 키는 `AllowTearing` 하나뿐입니다. `LatencyPolicy`와
  `MaxFramesInFlight`는 없고, KWin 6 소스 어디에서도 읽지 않는 `GLCore=true`는 `/etc/xdg/kwinrc`에서 지웠습니다.
- **직접 스캔아웃:** 게이밍 모드는 blur, contrast, 미끄러지는 팝업, 반투명, 흔들리는 창, 요술 램프를 내리고 애니메이션
  속도를 0으로 둡니다. 둥근 모서리 효과는 그대로: 업스트림 `blocksDirectScanout()`이 false입니다. 야간 모드는 색
  파이프라인이 없는 GPU에서 셰이더 패스가 필요할 수 있으나 바꾸지 않았습니다. **실기 확인 필요.**
- **하드웨어 커서:** DelayOS 어디에서도 `KWIN_FORCE_SW_CURSOR`(KWin의 유일한 강제 스위치, `workspacescene.cpp`)를
  설정하지 않습니다.
- **모니터 오버드라이브:** OS가 바꿀 길은 DDC/CI뿐이고(제조사마다 다른 VCP 코드, 노출하지 않는 모니터가 많음)
  `ddcutil`은 넣지 않았습니다. 모니터 자체 메뉴에서 설정하세요.
- **delay-bench system:** 요약에 `Display:` 줄 추가(출력마다 모드, 주사율, 그 크기의 최고 주사율, VRR·HDR 상태;
  `kscreen-doctor -j`).

### 입력
- USB HID 자동 절전: 이미 꺼짐(`50-delay-usb-hid-pm.rules`), 블루투스 `btusb enable_autosuspend=0`(라운드 15).
- 폴링: `usbhid.mousepoll=1 kbpoll=1 jspoll=1`이 이미 커널 옵션에 있어(위 표) 따로 폴링 옵션을 넣지 않았습니다. xHCI
  컨트롤러가 짧은 간격을 따르는지는 **실기 확인 필요**.
- 설정 › 마우스: 새 **게이밍 (원시 입력)** 스위치 = 지원하는 모든 마우스에 libinput flat 가속 프로필(KWin이 kcminputrc에
  저장). 게이밍 모드는 여전히 켜져 있는 동안 adaptive 마우스를 flat으로 두고, 게이밍 모드 중에 설정에서 고른 값은
  게이밍 모드가 끝나도 되돌리지 않습니다.
- 컨트롤러: `hid-playstation`(DualShock 4 / DualSense)은 커널에 기본값 그대로, `linux-delayos-xpadneo`(블루투스 Xbox)는
  커널과 함께 빌드되어 이미지에 있고 upstream 기본값 그대로. 바꾼 것 없음.

### 오디오
- 게이밍 모드는 PipeWire `clock.max-quantum`을 512로 낮추고(`gaming.conf audio_quantum=`, 0 = 끔, 256 가능) 끝나면
  되돌립니다. `clock.force-quantum`은 일부러 쓰지 않습니다(위 표). 256·128 상한은 실제 사운드 장치에서 지직거림
  시험이 필요합니다. **실기 확인 필요.**

### GPU
- AMD: 게이밍 모드가 `pp_power_profile_mode`에서 `3D_FULL_SCREEN` 작업 부하도 고릅니다(GPU 세대마다 다른 번호를 이름으로
  찾음; LACT/CoreCtrl의 CUSTOM 프로필은 그대로; 끝나면 이전 번호로). **실기 확인 필요.**
- 셰이더 캐시, NVIDIA threaded optimization, DXVK/VKD3D 기본값, `RADV_PERFTEST`, gamescope:
  [gaming-performance.md](gaming-performance.md) 4장.

## Alt+Tab: 전환 창이 바로 뜸 (2026-12-07 측정)

`/etc/xdg/kwinrc` `[TabBox] DelayTime=0`. KWin은 전환 창을 띄우기 전에 90 ms를 기다리고, Windows는 바로 띄웁니다. ISO 2026.12.07, VMware VM(16 vCPU, 8 GB, 1280×800, 60 Hz), 창 7개를 연 상태에서 쟀습니다. uinput 키보드로 Alt+Tab을 누르고, 다음 프레임까지의 시간은 커널의 vblank 이벤트로 구했습니다. 한 번에 전환 창 표시 9회와 Tab 이동 45회, 설정마다 두 번씩 번갈아 쟀습니다.

| | KWin 기본값 (90 ms) | `DelayTime=0` (적용) |
|---|---|---|
| 키 → 전환 창 표시, 3D 켬(GPU), 중앙값 | 148–154 ms | 61–72 ms |
| 키 → 전환 창 표시, 3D 끔(llvmpipe, 전체 효과), 중앙값 | 174–175 ms | 83–86 ms |
| 로그인 뒤 첫 표시, 3D 켬 | 140–255 ms | 53–162 ms |
| Tab → 다음 창 강조, 중앙값 / p95 | 20–22 / 29 ms | 20–22 / 29 ms |
| 테스트 중 KWin CPU, 3D 켬 / 3D 끔 | 3 % / 91–97 % | 3 % / 94 % |

- 모양은 그대로입니다: 창 미리보기가 있는 썸네일 격자.
- 빠르게 Alt+Tab을 눌렀다 떼면(전환 창이 뜨기 전에 뗄 정도) 이제 Windows처럼 전환 창이 잠깐 보입니다.
- 남은 60~85 ms는 KWin이 미리보기 격자를 만드는 시간이었습니다. 다음 절을 보세요. 60 Hz보다 높은 주사율은 VM 디스플레이가 제공하지 않아 테스트하지 못했습니다.

### 전환 창을 한 번만 만듦 (2026-12-08 측정)

시간이 어디서 쓰이는지를 KWin 함수에 건 추적점(uprobe)과 커널의 vblank 이벤트로 쟀습니다. 3D 켬, 창 7개.

| Thumbnail Grid로 Alt+Tab 한 번의 단계 | 시점 (키를 누른 뒤 ms) |
|---|---|
| 키 읽기, 단축키 찾기, 창 목록 만들기 | 0.5 |
| QML로 대화 상자와 모든 칸 생성 | 22 |
| 창 생성, 첫 배치, 장면 그래프 구성, 그리기 | 47–51 |
| 화면에 표시 (합성과 디스플레이 대기) | 61–75 |

KWin의 Thumbnail Grid는 Alt+Tab을 누를 때마다 대화 상자와 모든 칸(미리보기, 아이콘, 제목, 닫기 버튼)을 새로 만들고, 키를 떼면 전부 지웁니다. DelayOS는 모양이 같은 자체 레이아웃 `/usr/share/kwin/tabbox/delay_grid`(`[TabBox] LayoutName=delay_grid`)를 넣었습니다. 대화 상자와 칸은 한 번 만들어 계속 쓰고, 칸은 줄이 아니라 창에 묶이며(보통의 Alt+Tab은 같은 창들의 순서만 바꾸므로 칸이 자리만 옮김), 닫기 버튼은 한 번 보인 칸이 계속 가지고 있습니다.

| 중앙값, 각 두 번 | Thumbnail Grid | delay_grid (적용) |
|---|---|---|
| 키 → 합성기에 프레임 전달, 3D 켬 | 47–51 ms | 2.8 ms |
| 키 → 전환 창 표시, 3D 켬 | 55–57 ms | 9–12 ms |
| 키 → 전환 창 표시, 3D 끔, 4 vCPU (가벼운 프로필) | 76–81 ms | 21–33 ms |
| 키 → 전환 창 표시, 3D 끔, 16 vCPU (CPU가 그리는 전체 모습) | 88–96 ms | 31–32 ms |
| 키 → 합성기에 프레임 전달, 3D 끔, 16 vCPU | 52 ms | 5.3 ms |
| Tab → 다음 창 강조, 3D 켬 | 3–5 ms | 2.1–2.4 ms |
| Tab → 다음 창 강조, 3D 끔 | 21–23 ms | 21–22 ms |
| 테스트 중 KWin CPU, 3D 켬 / 3D 끔 4 vCPU / 3D 끔 16 vCPU | 3 / 11 / 89 % | 1.5 / 6 / 77 % |

- 두 레이아웃의 스크린샷에서 모양이 같습니다. 닫기 버튼이 나오는 칸도 같습니다.
- 확인한 것: 칸 클릭, 포인터 아래 칸의 닫기 버튼, 전환 창이 떠 있는 동안 창이 닫히는 경우(격자가 줄어듦), 표시 사이에 창이 닫히고 열리는 경우.
- 전환 창이 숨겨진 상태에서 창을 옮길 때의 KWin CPU(6.0 %와 6.4 %)와 메모리(392 MB와 392 MB)는 두 레이아웃이 같습니다.
- Thumbnail Grid는 표시할 때마다 KWin이 "Failed to allocate a graphics buffer for a swapchain" 로그를 남깁니다. delay_grid에서는 나오지 않습니다.
- 남은 것: GPU가 없으면 데스크톱의 프레임 하나를 llvmpipe가 그리는 데 20~30 ms가 걸리고, 그 구성에서 화면에 나올 때까지의 나머지 시간이 이것입니다. 로그인 뒤 첫 표시는 여전히 레이아웃을 읽습니다(3D 켬에서 약 90 ms). KWin은 숨길 때마다 대화 상자의 창을 파괴합니다. 이를 유지하려면 KWin을 패치해야 하고 얻는 것은 최대 1.5 ms라서 KWin은 패치하지 않았습니다.

## 라운드 19: DelayOS 프로그램 전체 재측정, 마이크로 스터터 (2026-12-08)

목표: 입력에서 합성기에 프레임을 넘길 때까지 DelayOS 코드가 쓰는 시간이 5 ms 이하이고, 프레임이 고르게 나오는 것. 테스트 VM `k1` (VMware, 4 vCPU, 5.9 GB, 3D 켬, 1280×800, 커널 7.3.7-4-delayos, 가벼운 프로필. 이 VM은 12.8 ms마다 프레임을 표시합니다). 모든 숫자는 반복 측정의 중앙값이고, 변경 전과 후를 같은 VM에서 번갈아 쟀으며 그동안 호스트에서는 다른 작업을 돌리지 않았습니다. 측정 사이의 편차보다 크게 좋아진 변경만 넣었습니다.

### 바뀐 것

| 동작 | 전 | 후 | 바꾼 내용 |
|---|---|---|---|
| 캡처 도구: 마우스를 뗌 → 편집 창 | 47.3 ms | 34.4 ms | 영역을 끄는 동안 편집 창에 쓸 이미지를 미리 디코딩 |
| 계산기: 시작 → 첫 프레임 | 124.0 / 118.4 ms | 113.3 / 112.5 ms | 기록 서랍을 첫 프레임 뒤에 만듦 |
| 파일 탐색기: 시작 → 첫 프레임 | 165.9 / 164.1 ms | 152.2 ms | 이름 바꾸기 칸, 메뉴, 대화 상자, 세부 정보 창을 처음 쓸 때 만듦 |
| 파일 탐색기: 필터 칸에 키 입력, 파일 3,000개 폴더 | 21.5 ms | 11 ms | 이름을 한 번만 훑음. 숨겨진 창은 다시 읽지 않음 |
| 작업 관리자: 프로세스 목록의 첫 행 | 11.6 ms | 5.7 ms | 창이 숨겨진 동안에는 다시 만들지 않음 |
| 작업 관리자: 시작 앱 목록 | 0.75 ms | 0.12 ms | |
| 로그인 작업 (`delay-session-start`), CPU 시간 | 110.2 / 103.7 ms | 102.6 / 98.2 ms | 실행하는 프로세스 수를 줄임 |
| `delay-gamemode status` | 6.4 / 7.3 ms | 3.9 / 3.1 ms | |
| 로그인 때 언어 설정 (`delay-lang.sh`, pt_BR) | 2.9 / 3.4 ms | 2.2 / 1.7 ms | |
| `delay-perfmode get` | 4.8 / 4.6 ms | 4.4 / 4.3 ms | |
| 스토어 앱 페이지: 스크롤 중 다음 타일 60개가 들어올 때 가장 긴 프레임 간격 | 59–64 ms (4번 중 4번) | 끊김 없음 (4번 중 4번) | 새 블록의 타일을 프레임마다 2개씩, 한 화면 일찍 만듦 |

작업 관리자의 효율 모드는 I/O 우선순위를 라이브러리를 불러오지 않고 시스템 호출 한 번으로 설정합니다. 쓰이지 않는 코드를 지웠고(설치 버튼 컴포넌트, 브리지 보조 함수, 스크립트 함수 3개), 모든 DelayOS 소스 파일 첫머리에 하는 일과 부르는 곳을 한국어로 적었습니다.

### 입력 → 합성기에 프레임 전달 (출시 상태)

| 동작 | 시간 |
|---|---|
| 메모장: 키 입력 | 0.3–9 ms, 중앙값 1.4 |
| 파일 탐색기: 폴더에서 방향키 | 1.5–3.9 ms |
| 작업 관리자: 목록에서 키 | 1.0–2.7 ms |
| 드라이버: 키 | 1.1–4.1 ms |
| 시작 메뉴, 패널, 바탕 화면: 키 | 중앙값 1.2 ms |
| 시작 메뉴 모든 앱: 글자 입력 | 1.0–4.7 ms |
| 설정 검색: 두 번째 글자부터 | 1.5–7 ms |
| 스토어 검색: 두 번째 글자부터 | 2.4–5.3 ms |
| `delay-shell toggle` (단축키가 실행하는 것) | 8.5 ms |
| 이미 열린 앱을 다시 실행 (창이 앞으로 옴) | 8–9 ms |

5 ms를 넘는 것과 이유:

| 동작 | 시간 | 시간이 드는 곳 |
|---|---|---|
| 스토어: 타일 페이지에서 키 | 5–8 ms | 그림자가 있는 타일 사이로 포커스 테두리가 움직임. 그리는 데 6–8 ms |
| 설정 검색 첫 글자 | 12–14 ms | 첫 글자에서 결과 목록을 만듦 |
| 스토어 검색 첫 글자 | 13–16 ms | 검색 페이지를 만듦. 결과는 일부러 마지막 글자 230 ms 뒤에 나옴 |
| 파일 탐색기: 필터 키, 파일 3,000개 | 11 ms | 모델을 초기화하고 보이는 타일 약 60개를 다시 채움 |
| 파일 탐색기: 파일 3,000개 폴더로 올라가기 | 38–45 ms | 폴더를 읽고 정렬 |
| 캡처 도구: 뗌 → 편집 창 | 34 ms | PNG 쓰기, 자르기, 편집 창 만들기 |
| 스토어: 앱 페이지 열기 | 약 220 ms | 첫 타일 60개를 한꺼번에 만듦 (56–86 ms 멈춤 3번) |
| 시작 메뉴: 로그인 뒤 첫 열기 | 38 ms | 처음 쓸 때 만듦. 그 뒤로는 1.2 ms |
| 바탕 화면 메뉴: 첫 오른쪽 클릭 | 47 ms | 처음 쓸 때 만듦. 그 뒤로는 10–11 ms |
| `delay-shell toggle`, 앱 다시 실행 | 8–9 ms | 프로세스 하나를 시작하고 D-Bus 호출 한 번. 약 7 ms가 프로세스 시작 |

### 시작 → 첫 프레임 (미리 띄운 인터프리터, 호스트 한가함)

| 앱 | 첫 프레임 |
|---|---|
| 터미널 | 107 ms |
| 계산기 | 113 ms |
| 캡처 도구 | 133 ms |
| 작업 관리자 | 135 ms |
| 메모장 | 144 ms |
| 파일 탐색기 | 152 ms |
| 드라이버 | 152 ms |
| 설정 | 160–180 ms |
| 스토어 | 290–300 ms (가끔 200 ms) |

로그인: 이 VM에서 커널부터 데스크톱 타깃까지 5.37 s, 그중 사용자 공간이 3.67 s입니다. 가장 오래 걸리는 두 유닛 `delay-grub-btrfs.service` (5.2 s)와 `delay-store-prefetch.service` (4.2 s)는 로그인과 나란히 돌고 로그인을 붙잡지 않습니다.

### 해 봤지만 넣지 않은 것

| 변경 | 측정 | 넣지 않은 이유 |
|---|---|---|
| 앱 창이 준비되기 전에 그리는 로딩 화면 | 첫 프레임 315 / 342 / 438 → 200 / 298 / 308 ms. 하지만 쓸 수 있게 되는 시점은 늦어짐: 260 / 249 / 333 → 277 / 280 / 382 ms. 콜드 스타트 435 → 515 ms. 스토어 카탈로그를 기다리는 방식은 419–475 ms (원래 268–287 ms) | 뭔가 빨리 보이지만 앱을 쓸 수 있는 시점은 늦어져서 넣지 않기로 함. 나중에 이 숫자를 보고 넣을 수 있음. 부팅 화면은 그대로임 |
| KDE 색 파일 한 번만 읽기, `json`과 정규식을 처음 쓸 때 불러오기 | 편차 안에서 차이 없음 | 얻는 것이 없음 |
| 클립보드 복사를 백그라운드로 | 빨라지지도 느려지지도 않음 | 복사 직후 앱을 닫으면 내용이 사라짐 |
| 부팅 제너레이터에서 내장 `mkdir` | — | `/tmp`에서 실패 ("cannot chmod directory") |
| `delay-eac`의 `tempfile` 지연 불러오기 | 둘 다 205 ms | 얻는 것이 없음 |
| 설정·스토어 시작 변경 (작은 것 13개) | 설정 179.5 / 194 대 177.6 / 205 ms, 스토어 318 / 334 대 302 / 302 ms | 이 VM에서는 편차 안 |
| 셸: `delay-shell toggle`, 모든 앱 입력 변경 | 8.3–9.2 대 8.5–8.8 ms, 둘 다 1.0–4.7 ms | 편차 안. 나머지 둘은 컴파일한 플러그인이나 8 GB 이상인 기기가 필요 |
| 스토어 블록의 타일을 비동기 로더로 만들기 | 끊김 그대로 | 블록이 여전히 한 프레임에 들어옴 |

KWin의 메모리는 어떤 프로그램이든 시작 직후에 강제 종료되면 약 4.5 MB씩 늡니다(Konsole도 같음). 정상적으로 닫으면 늘지 않습니다. DelayOS 코드가 아닙니다.

### 프레임 간격 (마이크로 스터터)

두 가지를 동시에 쟀습니다. 프로그램이 내는 프레임(Wayland 프로토콜 로그에서 버퍼 커밋 사이의 시간)과 화면에 실제로 나오는 프레임(KWin의 페이지 플립 커널 이벤트)입니다. 이 VM의 표시 간격은 12.8 ms이고, 25 ms를 넘으면 늦은 프레임으로 셉니다. 휠과 포인터 입력은 스크립트가 일정한 속도로 넣었습니다(휠 한 칸 16 ms마다, 포인터 한 걸음 8 ms마다). 장면마다 3번 쟀습니다.

| 장면 | 화면: p50 / p99 / p99.9 / 최대 (ms) | 늦은 프레임 | 프로그램 자체 프레임: p99 / 최대 (ms) |
|---|---|---|---|
| 파일 탐색기, 파일 3,000개: 휠 스크롤 | 12.8 / 13.6 / 13.7 / 13.7 | 675개 중 0 | 13.8–15.4 / 15.6–17.6 |
| 작업 관리자: 휠 스크롤 | 12.7 / 13.6 / 13.7 / 13.7 | 676개 중 0 | 13.9–14.4 / 16.5–17.8 |
| 포인터로 창 이동 | 12.8 / 13.6 / 14.3 / 15.6 | 878개 중 0 | — |
| Alt+Tab 5번 | 12.7 / 13.3 / 13.6 / 13.6 | 117개 중 0 | — |
| 설정: 휠 스크롤 | 12.6 / 13.4 / 13.5 / 13.5 | 224개 중 0 | 31 / 31 (자체 프레임의 6 %가 두 간격을 씀. 화면은 고름) |
| 스토어 앱 페이지: 휠 스크롤, 전 | 12.8 / 13.8 / 63 / 64 | 한 번에 2개 (56–64 ms 끊김 2번) | 15–17 / 60–81 |
| 스토어 앱 페이지: 휠 스크롤, 후 | 12.9 / 13.7 / 47 / 47 | 한 번에 1–2개 (46–63 ms 끊김 1번) | 14–15 / 48–59 |
| 시작 메뉴 열고 닫기 5번 | 12.5 / 27–29 / 29 / 29 | 70개 중 1–3 | — |
| 제어 센터 열고 닫기 5번 | 12.1 / 46–62 / 62 / 62 | 78개 중 2–3, 모두 첫 열기 | — |
| 알림 배너 3번 | 13–15 / 27–28 / 28 / 28 | 52개 중 1–2 | — |
| 파일 탐색기: 포인터로 창 크기 조절 | 29 / 30 / 31 / 31 | 60–70 % | 36 / 37–40 (중앙값 15–17) |

고친 것: 스토어 앱 페이지는 스크롤 도중에 다음 타일 60개 블록을 한꺼번에 만들었고, 그때마다 화면이 약 60 ms 끊겼습니다. 이제 그 블록의 타일을 프레임마다 2개씩, 한 화면 일찍 만듭니다. 그 끊김은 4번 중 4번 없어졌습니다(전에는 10번 중 9번 있었습니다).

남은 것과 원인:

- 스토어 앱 페이지: 페이지를 처음 스크롤할 때 약 0.2 s 지점에 46–63 ms 끊김이 한 번, 대부분의 측정에서 전과 후 모두 나옵니다. Qt의 프레임 시간 로그를 켠 측정에서는 그 시점에 스토어가 하는 일이 없었습니다(프레임 준비와 그리기 0–1 ms, 합성기를 기다린 가장 긴 시간 29 ms). 타일 때문은 아니고, 원인은 찾지 못했습니다.
- 제어 센터: 로그인 뒤 첫 열기에 45–62 ms 끊김 2번, 그 뒤로는 없습니다. 8 GB 이상에서는 로그인 뒤에 패널을 보이지 않게 미리 만들어 둡니다(아니면 첫 열기가 61~139 ms, 위 참고). 테스트 VM은 5.9 GB라서 메모리를 아끼려고 일부러 하지 않는 구성입니다. 시작 메뉴의 첫 열기는 한 번 38 ms가 듭니다.
- 창 크기 조절: 크기가 바뀔 때마다 새 버퍼와 새 배치가 필요하고, 그동안 VM의 화면은 한 프레임 걸러 하나씩 나옵니다. 파일 14개인 폴더와 3,000개인 폴더의 숫자가 같아서 파일 목록 때문은 아닙니다.
- VM에서의 절반 속도: 어떤 측정에서는 장면 내내 화면이 두 간격(29 ms)마다 갱신됩니다. 스토어(홈 페이지 3번 중 3번), 설정(9번 중 2번), 최대화한 파일 탐색기(5번 중 2번), 창 이동(6번 중 1번), Alt+Tab(6번 중 1번)에서 나왔고, DelayOS 코드가 전혀 없는 OpenGL 데모 `es2gears_wayland`(2번 중 1번)와 포인터만 움직일 때도 나왔습니다. 그 측정에서도 프로그램은 12.8 ms마다 프레임을 넘기고 프레임 하나에 0–2 ms를 씁니다(스토어는 그리기 최대 6–8 ms). VMware 가상 디스플레이에서의 합성기 타이밍 문제이고, 측정마다 나왔다 안 나왔다 하며, DelayOS가 하는 일과 연결되는 것을 찾지 못했습니다. KWin은 패치하지 않습니다.

이 VM에서 확인해서 제외한 것: 스왑(25 MB 사용, 테스트 중 스왑 없음), 백그라운드 타이머(DelayOS와 시스템 타이머 중 가장 짧은 것이 1시간. `snapper-cleanup`이 1시간, 나머지는 하루나 일주일), 프레임 사이에 프로그램이 하는 일(4 ms 타이머로 기록한 GUI 스레드 멈춤: 표에 있는 경우 말고는 29 ms를 넘는 것이 없음). VM에서는 잴 수 없어서 실제 PC에서 해야 하는 것: CPU 주파수와 대기 상태, 인터럽트, 가변 주사율, 게임의 프레임 간격(VM에 게임이 없음. 위 OpenGL 데모는 한 번은 12.8 ms로 고르게, 한 번은 절반 속도로 돌았습니다).
