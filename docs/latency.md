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
| `usbhid.mousepoll=1 kbpoll=1 jspoll=1` | 커널 옵션 | usbhid가 커널에 내장(`CONFIG_USB_HID=y`)이라 모듈 옵션이 아니라 커널 옵션이어야 함. 8 ms(125 Hz)를 요구하는 키보드·패드·일반 마우스가 1 ms로 폴링됨: 평균 3.5 ms, 최악 7 ms 단축. 1000 Hz 이상 게이밍 마우스는 이미 1 ms라 변화 없음 |
| `audit=0` | 커널 옵션 | auditd가 없어 아무도 읽지 않는 커널 감사. 지연 이득은 잡음 수준이지만 부팅마다 저널에 쌓이던 `audit:` 줄이 사라짐(적용 후 1줄). 보안 기능 손실 없음(규칙도 소비자도 없었음) |
| USB HID 자동 절전 끔 | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` | 절전한 HID 장치는 첫 입력 전에 원격 깨우기 + 포트 재개(수 ms)가 필요. 키보드·마우스·패드만 `power/control=on` (VM에서 확인) |
| 게임만 즉시 표시(`MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`) | `delay-game` | vsync 대기열 1–2 프레임 제거. KWin의 "전체 화면 tearing 허용"(`kwinrc AllowTearing=true`, 이미 기본값)과 함께 완성된 프레임이 바로 나감. 데스크톱 앱이 찢어지므로 시스템 전체에는 넣지 않음. `present_mode=fifo`로 끔. gamescope 안에서는 설정하지 않음 |
| NVIDIA: `__GL_MaxFramesAllowed=1`, Reflex (`PROTON_ENABLE_NVAPI=1`, `DXVK_ENABLE_NVAPI=1`) | `delay-game` (NVIDIA 드라이버가 있을 때만) | GL 대기열 1프레임, D3D11/12 게임은 dxvk-nvapi를 통해 Reflex 사용 |
| 프레임 제한 `fps_cap=N` → `DXVK_FRAME_RATE`, `VKD3D_FRAME_RATE` | `delay-game` | VRR에서 주사율보다 몇 fps 낮게 묶을 때 MangoHud의 sleep 방식 대신 DXVK/VKD3D-Proton 자체 제한(프레임 페이싱이 더 고름) |
| `PROTON_ENABLE_WAYLAND=1` | `delay-game` (`proton_wayland=0`으로 끔) | XWayland를 거치지 않음. Proton 10+/GE/CachyOS에서 동작. 실행기·오버레이·한글 입력이 안 되는 게임은 끄면 X11 경로로 돌아감 |
| `SDL_VIDEODRIVER=wayland,x11` | `delay-game` | SDL2 게임을 Wayland로, 안 되면 X11로. 단독 `wayland`는 일부 SDL2 게임을 깨뜨림. SDL3는 원래 Wayland 우선 |
| 타이머 슬랙 1 ns | `delay-game` (`/proc/<pid>/timerslack_ns`, fork/exec로 상속) | 기본 50 µs. 프레임 제한기와 sleep이 요청한 시각에 깨어남(0은 "기본값으로"라서 1) |
| gamescope 사전 설정 `--immediate-flips --force-grab-cursor` | `delay-game` (gamescope를 켰을 때만) | gamescope는 기본으로 vblank를 기다려 최대 1프레임 추가. 기본으로는 쓰지 않음(주사율에 묶이는 게임에서만 켜는 선택 사항) |
| `WINEDEBUG=-all` | `etc/environment.d/90-delayos.conf` | Wine 전용 변수라 다른 앱에 영향 없음. 일부 게임의 핫패스에서 찍히던 fixme 로그 제거 |
| PipeWire 퀀텀 256 (48 kHz에서 5.3 ms) | `delay-gamemode` (게이밍 모드, `audio_quantum=`로 조정/0이면 끔) | pipewire-pulse 게임은 10–40 ms 버퍼를 요청하고 그래프가 가장 큰 값을 따름. 게이밍 모드를 끄면 원래 값으로 복원 (VM에서 0→256→0 확인) |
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
| KWin `LatencyPolicy` 더 낮게 | 이미 `Low`. Plasma 6에는 이 설정 화면이 없고 KWin이 렌더 시점을 측정해 스스로 잡으므로 더 낮은 값의 효과를 확인할 수 없음(VM 미측정). 직접 스캔아웃은 전체 화면 게임에서 KWin 기본 동작 |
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

## 되돌리기

- 커널 옵션: `/etc/default/grub`의 `GRUB_CMDLINE_LINUX_DEFAULT`에서 지우고 `sudo grub-mkconfig -o /boot/grub/grub.cfg`.
  (`usbhid.mousepoll=1`이 맞지 않는 오래된 장치가 있으면 그 옵션만 지우면 됩니다.)
- 게임별: `~/.config/delayos/gaming.conf`에 `present_mode=fifo`, `proton_wayland=0`, `fps_cap=141`,
  `audio_quantum=0`, `mouse_flat=0` 같은 줄을 넣거나, Steam 시작 옵션에 `DELAY_PRESENT_MODE=fifo delay-game %command%`.
