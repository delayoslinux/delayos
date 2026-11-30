# 시스템 전체 게이밍 최적화 (2026-11-30)

리눅스 쪽에서 손댈 수 있는 모든 구성 요소(커널, 부팅, 서비스, 메모리, 저장 장치, CPU 스케줄러, GPU, Wine/Proton,
네트워크, 오디오, 패키지 빌드, DelayOS 도우미)를 게임 기준으로 다시 감사한 결과입니다. 앞선 라운드
([reports/optimize-rounds.md](reports/optimize-rounds.md), [reports/optimize-system.md](reports/optimize-system.md),
[latency.md](latency.md), [hw-tier.md](hw-tier.md))에서 이미 측정하고 넣은 것은 다시 하지 않고 확인만 했습니다.

규칙(앞선 라운드와 같음):

- 보안을 속도와 바꾸지 않음: `mitigations=off` 없음, Secure Boot·LSM 그대로.
- 9950X3D의 부스트를 깎지 않음: `idle=poll`, C-state 제한 없음.
- 측정해서 이득이 잡음 밖인 것만 남김. 측정할 수 없거나 이득이 없던 것은 이유와 함께 "넣지 않음"에 적음.

## 측정 환경

- VM `sysopt`: VMware Workstation, EFI, 4 vCPU, 4 GB, 3D 끔(llvmpipe: 그래픽 부하가 그대로 CPU 부하), 가상 SATA
  디스크, 커널 `linux-delayos 7.3.6-3`. 시스템 설정 파일은 이 라운드 전 커밋(HEAD)의 것으로 맞추고 등급은
  `TIER=high`로 고정(scx_lavd 로드, 게이밍 PC와 같은 경로). 자동 로그인(측정용, 이미지에는 없음).
- 호스트(9950X3D)에서 다른 VM 3대(셸 테스트, Windows 설치 테스트, 컴퓨터 하나 더)가 함께 돌았습니다. 그래서 단일
  수치는 크게 흔들리고, 비교는 모두 같은 시간대에 번갈아 잰 A/B(A = 이 라운드 전, B = 이 라운드 후)의 중앙값입니다.
- 측정 스크립트(배포하지 않음): 부팅 지점은 systemd 단조 시각(`sddm.service` 시작, 사용자
  `plasma-plasmashell.service` 활성), 유휴는 로그인 2분 뒤 30초 동안 `/proc/stat`과 `perf stat -e sched:sched_wakeup`,
  `cyclictest`(SCHED_FIFO 90과 SCHED_OTHER, 1 ms, 4스레드, 20초, `stress-ng --cpu 8` 부하), `hackbench -g 8 -l 2000`
  5회 중앙값, `glmark2-wayland --off-screen`(llvmpipe, 게임처럼 CPU에 묶인 렌더링), `fio`(버퍼 순차/4k 랜덤 읽기,
  캐시 비움).

## 결과 요약

시스템은 앞선 라운드들로 이미 측정 한계 가까이 와 있었습니다. 이번에 남긴 변경은 셋입니다:

1. **게임만 시작해도 백그라운드 작업이 멈춤**, 멈추는 목록 확대(fstrim, 스냅샷, updatedb 등), 버튼을 꺼도 게임이 끝날
   때까지 유지 (3장).
2. **AUR 빌드**: debug 패키지 끔, zstd 10. 컴파일 빌드 35 → 21 s, 큰 패키지 60 → 4 s (11장).
3. **설치 직후 시스템 파일 검사의 거짓 손상** 제거(memtest86+, 아래 "추가 수정").

나머지는 이유와 측정을 적고 그대로 두었습니다. 커널은 다시 빌드하지 않았습니다(1장).

전체 회귀 확인, 같은 VM에서 A(전)/B(후)를 A B A B A B 순서로 재부팅하며 잰 값(3회 중앙값, 괄호는 범위):

| 지표 | 전 | 후 |
|---|---|---|
| 커널 → 사용자 공간 끝 (펌웨어 제외) | 5.51 s (5.16–5.64) | 5.30 s (5.22–5.59) |
| 커널 → SDDM | 5.79 s (4.92–5.81) | 5.44 s (5.10–5.57) |
| 커널 → 데스크톱(plasmashell) | 7.53 s (6.50–7.72) | 7.26 s (7.02–7.34) |
| 로그인 → 데스크톱 | 1.74 s (1.59–1.91) | 1.82 s (1.77–1.91) |
| 유휴 CPU (30 s) | 0.11 % (0.10–0.15) | 0.12 % (0.12–0.12) |
| 유휴 깨우기 (`sched_wakeup`/s) | 77 (74–83) | 77 (77–82) |
| 유휴 문맥 전환 / 인터럽트 (/s) | 178 / 552 | 171 / 655 |
| 유휴 메모리 사용 | 1160 MB | 1146 MB |
| cyclictest SCHED_FIFO p99, 유휴 | 610 µs | 683 µs |
| cyclictest SCHED_FIFO p99, CPU 8개 부하 | 17.9 ms | 16.6 ms |
| cyclictest SCHED_OTHER p99, 부하 | 17.9 ms | 18.7 ms |
| hackbench 8 그룹 × 2000 (5회 중앙값) | 4.88 s | 4.31 s |
| glmark2 llvmpipe (게임 같은 CPU 부하) | 2561 | 2540 |

모두 회차 간 흔들림 안입니다(이 라운드의 변경은 부팅·유휴·스케줄링 경로에 없음). VM 안의 지연 수치(p99 수백 µs~수십 ms)는
호스트가 vCPU를 멈추는 시간이 좌우합니다(latency.md와 같음).

## 1. 커널 설정 (`kernel/linux-delayos/config`, PKGBUILD)

전체 `.config`(12 863줄)를 게임 관점에서 훑었습니다. **바꾼 것 없음, 커널 다시 빌드하지 않음.** 남은 후보는 모두
실행 중 비용이 측정 한계 아래라 새 커널 패키지(빌드 약 1시간, 사용자 업데이트 수백 MB)를 정당화하지 못합니다.

| 항목 | 상태 | 판정 |
|---|---|---|
| HZ | 1000 | 유지. 게임 프레임 제한기·sleep 정밀도에 가장 유리 |
| 선점 | `PREEMPT` full + `PREEMPT_DYNAMIC`, lazy 아님 | 유지 (latency.md) |
| 틱 | `NO_HZ_FULL`(+ `NO_HZ_FULL_NODEF`처럼 `nohz_full=` 없으면 꺼진 상태), `CONTEXT_TRACKING_USER` | 유지. `nohz_full=`가 없으면 사용자 컨텍스트 추적은 static key로 꺼져 있어 비용 없음 (CachyOS와 같음) |
| RCU | `PREEMPT_RCU`, `RCU_BOOST`, `RCU_NOCB_CPU`(기본 꺼짐), `RCU_LAZY`+기본 꺼짐 | 유지 |
| 스케줄러 | BORE 7.0.0 + `SCHED_CLASS_EXT`(scx_lavd), `SCHED_AUTOGROUP`, `SCHED_CORE`, `UCLAMP` | 유지 |
| THP / MGLRU | `TRANSPARENT_HUGEPAGE_ALWAYS`, `LRU_GEN_ENABLED` | 유지 (라운드 6 측정) |
| futex / ntsync | `FUTEX` + futex2(`futex_waitv`), `NTSYNC=m`(부팅 때 로드) | 유지 |
| BPF | `BPF_JIT_ALWAYS_ON`, `BPF_LSM`, BTF | 유지 (sched-ext에 필요) |
| 실행 중 비용이 큰 디버그 옵션 | `LOCKDEP`/`PROVE_LOCKING`, `KASAN`, `KCSAN`, `UBSAN`, `SLUB_DEBUG_ON`, `DEBUG_PREEMPT`, `PAGE_TABLE_CHECK`, `DEBUG_PAGEALLOC`: 모두 꺼짐 | 확인 |
| 켜져 있지만 쉬는 디버그 기능 | ftrace(`DYNAMIC_FTRACE`: 호출 지점이 nop으로 바뀜), 트레이서들(트레이스포인트, 켤 때만), `SCHEDSTATS`(static key, 기본 꺼짐), `SLUB_DEBUG`(`slub_debug=` 없으면 꺼짐), `DYNAMIC_DEBUG`(static key), `PAGE_POISONING`(`page_poison=1`일 때만) | 유지: 쉬는 동안 비용 없음, perf·bpftrace·`delay-latency-test`가 씀 |
| KFENCE | 100 ms 표본 | 유지: 비용 1 % 미만(업스트림 측정), 메모리 오류를 실제 PC에서 잡음 |
| `INIT_ON_ALLOC_DEFAULT_ON` | 켜짐 | 유지 (보안: 페이지 할당기에서 나오는 새 페이지를 0으로) |
| 보안 완화 | `MITIGATION_*` 전부, `mitigations=auto` | 유지 (규칙) |
| 모듈 압축 | zstd, 전부 | 유지: 로드할 때 한 번 풀기 |
| 빌드: LTO | clang ThinLTO 기본, `_use_llvm_lto=full` 선택 가능 | 유지. Full LTO는 빌드 시간·메모리가 몇 배인데 커널에서의 이득이 1 % 안팎(CachyOS 측정)이라 기본값으로 두지 않음 |
| 빌드: 최적화 | `-O3`(`KCFLAGS`), `-Copt-level=3`(Rust) | 유지 |
| 빌드: CPU 수준 | ISO 커널 `generic_v1`, 저장소 `-v3`/`-v4`/`-znver4` | 유지 (compatibility.md) |
| 빌드: AutoFDO / Propeller | `_autofdo`, `_propeller`(선택), `delay-kprofile`로 실제 PC 프로필 | 유지: VM 프로필은 잡음 안(hackbench 3–4 %). 실제 9950X3D 프로필이 필요(사용자 실행 대기) |
| initramfs | systemd 훅, zstd, 16.5 MiB(라운드 13) | 유지 |

넣지 않은 후보(빌드할 만한 측정 이득 없음): `ACPI_DEBUG=n`(ACPICA 디버그 출력 검사; AML이 돌 때만, Arch도 켬),
`X86_BOOTPARAM_MEMORY_CORRUPTION_CHECK=n`(60초마다 하위 64 KB 검사), `DEBUG_SHIRQ=n`(IRQ 등록·해제 때만),
`PM_DEBUG=n`(실행 경로 없음), `SCHED_STACK_END_CHECK=n`(스케줄마다 비교 하나, 스택 넘침 탐지라 보안 쪽).
다음에 다른 이유로 커널을 다시 빌드할 때 함께 넣어도 됩니다.

## 2. 부팅

| 항목 | 상태 | 판정 |
|---|---|---|
| 전원 → 데스크톱 경로 | 라운드 2·3·10·13 이후 DelayOS가 가진 0.1 s 넘는 대기 없음(optimize-rounds.md) | 다시 확인: 같음 |
| `delay-render-detect` | 실제 GPU(amdgpu/i915/xe/nvidia/nouveau)면 바로 결정. VMware/virtio에서만 `eglinfo`로 물어봄(이 VM에서 1.06 s) | 유지: 실제 PC에는 해당 없음 |
| `delay-hwtier` | 7 ms(VM), 프로세스 없이 sysfs 읽기 | 유지 |
| `delay-eac-facts` | 부팅 중 1.0 s, `Nice=10`, 유휴 I/O | 유지. 2코어 PC에서는 SDDM 시작과 CPU를 나눔: 측정 불가(4 vCPU에서 잡음 안) |
| GRUB | 숨은 메뉴 1 s(복구 메뉴를 열려면 필요, recovery.md) | 유지 |
| Plymouth | `plymouth-quit-wait`는 SDDM을 기다리는 표시일 뿐 비용 아님 | 유지 |
| fstab | `noatime,compress=zstd:1,space_cache=v2,discard=async,commit=120`, 서브볼륨은 initramfs가 마운트 | 유지 |

부팅 지점은 아래 요약 표(이 라운드의 변경은 부팅 경로에 없음: 회귀 확인용)에 있습니다.

## 3. 서비스와 백그라운드 작업

**바꾼 것 1 — 게임이 시작될 때도 백그라운드 작업을 멈춤** (`usr/local/bin/delay-gamemode-root`).
예전에는 상단바 "게이밍" 버튼만 타이머와 irqbalance를 멈췄고, `delay-game`/`gamemoderun`으로 시작한 게임(GameMode 훅)은
하드웨어 부스트만 받았습니다. 또 버튼을 끄면 게임이 아직 돌고 있어도 다시 시작했습니다. 지금은 둘 중 처음 켜지는 것이
멈추고 마지막으로 끝나는 것이 다시 시작합니다. 목록도 넓혔습니다(설치되어 있지 않은 것은 건너뜀):

| 단위 | 게임 중에 하면 생기는 일 |
|---|---|
| `fstrim.timer` | 모든 SSD에 TRIM(주 1회): I/O 폭주, 일부 드라이브는 TRIM 중 읽기가 멈춤 |
| `delay-snapshot-daily.timer`, `snapper-timeline/cleanup.timer` | btrfs 스냅샷 생성/삭제: 커밋과 btrfs-cleaner |
| `updatedb.timer`, `plocate-updatedb.timer` | 파일 시스템 전체 탐색 |
| `man-db.timer`, `pkgfile-update.timer`, `logrotate.timer`, `shadow.timer`, `paccache.timer` | 일일/주간 정리 |
| `archlinux-keyring-wkd-sync.timer` | 네트워크 + gpg |
| `packagekit`, `fwupd`, `irqbalance` | 이전과 같음 |

`delay-boot-ok.timer`(복구 메뉴의 부팅 성공 카운터)와 `systemd-tmpfiles-clean.timer`(가볍고, 단조 타이머라 다시
시작하면 바로 실행됨)는 남깁니다. `Persistent=` 타이머는 멈춘 동안 놓친 실행을 게임이 끝난 뒤 한 번 따라잡습니다(다시
시작만으로 실행되지는 않음, VM 저널로 확인).

VM에서 같은 순서로 확인(`gmtest`: 게임 훅 → 버튼 → 버튼 끔 → 게임 끝), 이 VM에 켜져 있는 6개 단위(fstrim, shadow,
키링 갱신, 일일 스냅샷, snapper-cleanup 타이머, irqbalance)의 상태:

| 순간 | 전 (HEAD) | 후 |
|---|---|---|
| GameMode 게임 시작 (버튼 없이) | 6개 모두 실행 중 | 6개 모두 멈춤 |
| 게임 끝 | 그대로 | 6개 모두 다시 시작 |
| 버튼 켬 + 게임 | snapper-cleanup, irqbalance만 멈춤 (그 밖의 것은 목록에 없음) | 6개 모두 멈춤 |
| 버튼 끔, 게임은 계속 | 모두 다시 시작 (게임 중인데) | 멈춘 채 (`status`에 `paused:` 줄) |
| 게임 시작 훅 시간 (비동기, 게임은 기다리지 않음, 중앙값 15회 × 3부팅) | 14.3 ms | 15.7 ms (systemctl 두 번 추가) |
| 게임 끝 훅 시간 | 9.5 ms | 10.2 ms |

**시도했다가 뺀 것 — 유지 보수 작업에 가장 낮은 우선순위**(fstrim, 키링 갱신, snapper-timeline에
`Nice=19` + `CPUSchedulingPolicy=idle` + `IOSchedulingClass=idle` drop-in). 게임 같은 부하(glmark2, llvmpipe) 옆에서
같은 배경 작업(`stress-ng --cpu 4 --hdd 1`)을 기본 우선순위와 이 우선순위로 번갈아 돌렸습니다(점수, 높을수록 좋음):

| 스케줄러 | 혼자 | 배경 작업 기본 우선순위 | 배경 작업 idle 우선순위 |
|---|---|---|---|
| scx_lavd (기본, 3회) | 752 / 762 / 766 | 397 / 382 / 414 | 404 / 413 / 376 |
| BORE (potato 등급, 2회) | 751 / 759 | 215 / 263 | 165 / 124 |

scx_lavd는 nice/SCHED_IDLE을 거의 반영하지 않고(지연 민감도로 고름), BORE에서는 오히려 나빴습니다. 이득이 없으므로
넣지 않았습니다. 게임 중의 배경 작업은 위의 타이머 정지로 막습니다. (곁가지: 같은 부하에서 lavd가 BORE보다 게임 쪽
점수를 1.7배 지켜 줍니다. 라운드 1의 결론과 같음.)

확인만 한 것:

| 항목 | 상태 |
|---|---|
| 켜진 시스템 단위 | sddm, NetworkManager(+dispatcher), bluetooth(어댑터가 있을 때만 시작), irqbalance, ananicy-cpp, power-profiles-daemon, systemd-oomd, scx_loader, rtkit, thermald(Intel만 동작), delay-firstboot/eac-facts/snapshot-boot/boot-ok, VM 도구(조건부). 소켓/경로 활성화: cups, avahi, ModemManager, userdbd, grub-btrfsd, flatpak 정리(앞선 라운드) |
| 타이머 | 위 표 + delay-boot-ok, systemd-tmpfiles-clean. man-db/plocate는 기본 설치에 없음 |
| journald | 50 MB, 파일당 10 MB, 1개월, wall 끔. potato/low 등급은 메모리/200 MB(hw-tier.md) |
| coredump | 덤프당 2 GiB, 합계 1 GiB: 큰 게임이 죽어도 수 GB를 쓰지 않음 |
| ananicy-cpp | CachyOS 규칙 + D-Bus·NM·ppd·kded6를 SCHED_IDLE에서 뺀 DelayOS 규칙. 게임 프로세스는 GameMode가 renice |

## 4. 메모리

바꾼 것 없음. 모두 앞선 라운드에서 측정했고 다시 확인했습니다.

| 항목 | 값 | 근거 |
|---|---|---|
| zram | zstd, RAM×1(작은 RAM은 ×1.5/×2), 우선순위 100, zswap 끔(`zswap.enabled=0` + udev) | 라운드 5: lz4와 차이 잡음 안, zstd가 같은 RAM에 1/3 더 담음. potato(2코어)는 lz4 |
| `vm.swappiness` | 150 (zram이 켜지면 udev가 설정) | 라운드 5 |
| `vm.page-cluster` | 0 | zram은 읽기 묶음이 이득 없음 |
| `vm.vfs_cache_pressure` | 50 | |
| dirty | `dirty_ratio=10`, `dirty_background_ratio=3`, 느린 장치는 장치별 256/16 MB 상한 | 게임 에셋 쓰기(설치·패치)가 한 번에 몰리지 않음. 바이트 기준 값은 NVMe의 쓰기 버스트를 막아 넣지 않음 |
| THP | always + `defer+madvise` + `max_ptes_none=409` | 라운드 6: 할당이 많은 작업 3–25 % 빠름 |
| MGLRU | 켜짐, `min_ttl_ms=1000`(RAM 1.5 GB 이상, 부팅 뒤 `delay-hwtier`가 설정; 그 아래는 0) | 라운드 4. 2026-12-01: tmpfiles로 부팅 초부터 1000이던 것이 512 MB PC에서 부팅 중 OOM(검은 화면)을 일으켜 옮김(docs/bughunt/area-d.md D-1) |
| compaction | `compaction_proactiveness=0`, `watermark_boost_factor=0` | 게임 중 백그라운드 압축 없음 |
| KSM | 꺼짐(`run=0`) | 게임 메모리를 훑지 않음 |
| hugetlbfs | 커널에 있음, 예약 없음 | 쓰는 게임이 없음; 예약은 RAM을 묶어 둠 |
| 셰이더 캐시 | Mesa 10 GB, NVIDIA 10 GiB + 정리 안 함, Steam 셰이더 사전 처리 스레드 3/4 코어 | 유지. DXVK/VKD3D 상태 캐시는 GPL 이후 쓰이지 않음 |
| `vm.max_map_count` | 2147483642 | 유지 |

## 5. 저장 장치와 I/O

| 항목 | 상태 | 판정 |
|---|---|---|
| I/O 스케줄러 | NVMe kyber, SATA SSD mq-deadline, HDD bfq | 유지 (앞선 라운드; VM 디스크로는 다시 판단 불가) |
| read-ahead | 커널 기본 128 KB, HDD 루트만 2 MB(hw-tier) | **넣지 않음**: 128/512/2048 KB를 번갈아 3회씩 재었지만(아래 표) 차이가 회차 간 흔들림보다 작음 |
| btrfs | `noatime,compress=zstd:1,space_cache=v2,discard=async,commit=120`, autodefrag 없음 | 유지. zstd:1의 풀기는 GB/s급이라 게임 로딩을 늦추지 않고, 이미 압축된 에셋은 btrfs가 압축을 건너뜀 |
| TRIM | `discard=async` + 주간 fstrim | 유지. 이제 fstrim은 게임 중에는 멈춤(3장) |
| NVMe 전원 | `nvme_core.default_ps_max_latency_us=0`(APST 끔) | 유지 |
| 스냅샷 | 일일 + pacman 전후 | 게임 중에는 멈춤(3장) |

read-ahead, mq-deadline, 1 GiB 파일, 캐시 비우고 3회 번갈아(VM 디스크, 호스트 캐시 위):

| read_ahead_kb | 순차 읽기 MB/s | 4k 랜덤 읽기 IOPS |
|---|---|---|
| 128 (커널 기본) | 1458 / 2245 / 2364 | 9254 / 9497 / 9492 |
| 512 | 2003 / 2359 / 2077 | 9287 / 9273 / 9611 |
| 2048 | 1490 / 2142 / 2392 | 8952 / 9112 / 9809 |

실제 NVMe에서 다시 잴 항목으로 남깁니다.

## 6. CPU와 스케줄러

| 항목 | 상태 | 판정 |
|---|---|---|
| amd-pstate | active(EPP), 평소 balance_performance, 게이밍 performance | 유지 |
| X3D | `amd_x3d_mode=cache`, GameMode `pin_cores=yes` | 유지 |
| scx_lavd | Auto, 게이밍 `--performance`, potato는 BORE | 유지 (라운드 1: lavd 238 ms vs BORE 792 ms 앱 시작) |
| BORE | 기본 튜너블 | sched-ext가 로드되면 일반 작업은 lavd가 스케줄하므로 BORE 값은 potato 등급에서만 의미 |
| 타이머 슬랙 | 게임 1 ns(`delay-game`) | 유지 |
| `sched_autogroup` | 켜짐 | 유지. sched-ext가 로드되면 영향 없음 |
| split lock | `split_lock_detect=off`, `split_lock_mitigate=0` | 유지 |
| IRQ 친화성 | irqbalance, 게임 중 정지 | 유지. 이제 GameMode 게임도 멈춤(3장) |
| ananicy | 위 3장 | 유지 |

## 7. GPU 스택

| 항목 | 상태 | 판정 |
|---|---|---|
| AMD | Mesa 26.3 RADV(ACO, GPL 기본), 게이밍 중 `power_dpm_force_performance_level=high` | 유지. VM에는 AMD GPU가 없어 프로필 모드(`pp_power_profile_mode` 3D_FULL_SCREEN)와의 비교는 실기기 필요 |
| NVIDIA | open 커널 모듈(GSP), `nvidia_drm modeset=1 fbdev=1`, `PreserveVideoMemoryAllocations=1`, 셰이더 캐시 10 GiB, 게임별 Reflex/`__GL_MaxFramesAllowed=1` | 유지. `NVreg_RegistryDwords` 류의 프레임 페이싱 조정은 드라이버 버전마다 다르고 검증할 GPU가 없어 넣지 않음. **열린 질문:** `usr/lib/modprobe.d/nvidia.conf`의 `NVreg_InitializeSystemMemoryAllocations=0`(cachyos-settings에서 온 값)은 드라이버가 GPU용 시스템 메모리를 지우지 않게 함. 커널의 `init_on_alloc`이 페이지 할당기에서 나온 페이지는 지우지만 드라이버 안에서 재사용하는 페이지까지 덮는지는 확인하지 못함. "보안과 속도를 바꾸지 않음" 규칙에 걸릴 수 있어 그대로 두고 결정을 넘김 |
| Intel | i915/xe 기본값(GuC 제출 기본) | 기본값이 최선; 바꿀 옵션 없음 |
| Vulkan 암시적 레이어 | `MESA_device_select`(항상, 가벼움), MangoHud(`MANGOHUD=1`일 때만), gamescope WSI(gamescope 안에서만) | 핫패스에 불필요한 레이어 없음 |
| gamescope | 설치됨, 기본 사용 안 함(latency.md) | 유지 |

## 8. Wine / Proton

| 항목 | 상태 | 판정 |
|---|---|---|
| 동기화 | ntsync 모듈 + `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`, 대체로 `WINEFSYNC=1`(futex_waitv) | 유지 |
| 큰 주소 공간(LAA) | Proton은 기본으로 강제 | **넣지 않음**: `WINE_LARGE_ADDRESS_AWARE`는 Arch `wine-staging` 11.23에 없는 변수(바이너리에서 문자열을 찾지 못함) |
| fd/메모리 잠금 한도 | nofile: 시스템 서비스 2048:2097152, 데스크톱에서 시작한 앱 1024:1048576(systemd 사용자 관리자 기본값; Wine/Proton은 시작할 때 소프트 한도를 하드 한도까지 올림(ntdll `set_max_limit`)), TTY 로그인 1048576(`limits.d`). memlock 무제한 | 유지 (2026-12-01 bughunt D: `/etc/systemd/system.conf.d/10-delay.conf`의 `DefaultLimitNOFILE=1048576`은 파일 이름 순서 때문에 한 번도 적용되지 않았던 줄이라 지움, 실제 값은 그대로) |
| DXVK/VKD3D | Proton 내장 값(GPL), async 포크 없음 | 유지 (안티치트) |
| X3D 토폴로지 | GameMode `pin_cores` | `WINE_CPU_TOPOLOGY`로 강제하지 않음(게임마다 다름) |
| Steam | 기본 호환 도구 자동 설정, 셰이더 사전 처리 스레드 | 유지 |

## 9. 네트워크

바꾼 것 없음: BBRv3 + fq, `tcp_fastopen=3`, `tcp_mtu_probing=1`, `tcp_slow_start_after_idle=0`, `netdev_max_backlog=4096`,
게이밍 중 NIC 인터럽트 병합 0/EEE 끔, Wi-Fi 절전 끔(전원 연결), resolved 캐시(LLMNR 끔).
넣지 않은 것: 소켓 버퍼 확대(게임 UDP 패킷은 수백 바이트라 기본 버퍼로 충분하고, Steam 다운로드 속도는 VM NAT로
측정 불가), ECN 강제(`tcp_ecn=1`: 일부 공유기가 ECN 패킷을 버림), busy polling(latency.md).

## 10. 오디오

바꾼 것 없음: PipeWire 기본 퀀텀(실기기 1024, 게이밍 중 상한 512: latency.md), rtkit + `limits.d`(SCHED_FIFO/RR), 블루투스 코덱
LDAC/aptX/LC3/AAC 설치. 퀀텀을 더 낮추는 것은 실제 사운드 카드에서 끊김을 재야 함(VM 사운드 카드는 유휴에도 xrun).

## 11. 패키지 빌드 플래그

**바꾼 것 2 — AUR/makepkg 빌드** (`etc/makepkg.conf.d/delayos.conf`): debug 패키지 끔, zstd `--ultra -20` → `-10`.
Arch의 `makepkg.conf`는 pacman 6.1부터 `OPTIONS`에 `debug`가 있어, 모든 AUR 빌드가 `-g`로 컴파일하고 아무도 설치하지
않는 `-debug` 패키지를 하나 더 압축했습니다. 이 PC에서 만든 패키지는 내려받는 일이 없으므로 `--ultra -20`의 크기 이득보다
빌드 시간이 중요합니다. VM에서 사용자로 `makepkg`, 번갈아 잰 값(초):

| 설정 | sqlite 컴파일 (패키지 수, 크기) | 250 MB 미리 빌드된 패키지(-bin 형) 압축 (크기) |
|---|---|---|
| A: 전 (debug, `--ultra -20`) | 34.7 / 35.4 (2개, 9.0 MB) | 56.1 / 63.4 (51.9 MB) |
| B: debug 끔 | 20.4 / 22.1 (1개, 1.7 MB) | 61.6 / 60.0 |
| C: debug 끔 + zstd 3 | 21.7 / 20.6 | 2.3 / 2.4 (78.5 MB) |
| **D: debug 끔 + zstd 10 (채택)** | 20.9 / 19.4 / 20.6 | 3.3 / 4.6 / 3.5 (69.8 MB) |

컴파일 빌드 −41 %, 큰 패키지 −94 %. 패키지 파일이 35 % 큰 것은 AUR 도우미의 캐시에만 남고 설치 속도는 같습니다.
ISO 빌드 호스트도 이 파일을 씁니다(`build.sh`): AUR 패키지는 이미지 안에 설치되어 들어가므로 ISO 크기는 그대로이고
ISO 빌드가 빨라집니다.

확인만 한 것: `[delayos]` 저장소 빌드(`tools/repo-common.sh`)는 이미 `-O3`, LTO, `!debug`, 수준별 `-march`(v3/v4/znver4),
zstd -19(내려받는 패키지라 크기가 중요). DelayOS의 Python 앱은 ISO 빌드에서 `.pyc`로 미리 컴파일됨(`compileall`).
Rust: Arch의 `rust.conf`가 이 파일 다음에 읽혀 `RUSTFLAGS`를 덮지만, cargo의 release 프로필이 이미 `opt-level=3`.

## 12. DelayOS 도우미 (부팅·로그인·게임 시작/끝 경로)

VM, 3부팅씩 번갈아, 각 부팅의 중앙값(ms):

| 도우미 | 언제 | 전 | 후 | 하한 |
|---|---|---|---|---|
| `delay-game` (게임 exec 직전까지) | 게임 시작 | 1.94 / 1.95 / 1.84 | 1.86 / 1.87 / 1.82 | `env /bin/true` 0.81–0.86 |
| `delay-gamemode-root game-start` | GameMode 훅, 비동기 | 14.3 / 15.6 / 14.2 | 14.7 / 15.7 / 19.6 | D-Bus(전원 프로필, scx_loader), systemctl |
| `delay-gamemode-root game-end` | 같음 | 9.4 / 9.9 / 9.5 | 9.8 / 10.2 / 11.1 | 같음 |
| `delay-hwtier` | 부팅, SDDM 전 | 6.6 / 7.4 / 6.8 | 7.2 / 6.7 / 6.9 | bash 시작 + sysfs |
| `delay-render-detect` | 부팅, SDDM 전 | 실제 GPU: 즉시. VMware: 1.06 s(eglinfo) | 같음 | |

0.1 ms로 줄이지 않은 이유: 남은 시간은 프로세스 실행 자체(VM에서 `env /bin/true` 한 번 0.9 ms)와 D-Bus 왕복입니다.
`delay-game`을 C로 다시 쓰면 약 1 ms(bash 시작)를 아끼지만 게임마다 한 번이고, 바로 다음에 실행되는 `gamemoderun`
자체가 셸 스크립트입니다. 게임 시작 훅은 GameMode가 비동기로 돌려 게임이 기다리지 않습니다.

게이밍 모드 전환(상단바 버튼, Meta+G)과 `.exe` 열기, 2차 점검(2026-12-01, VM 4 vCPU, 옛 파일과 새 파일을 번갈아 8회, 중앙값):

| 경로 | 전 | 후 | 무엇을 줄였나 |
|---|---|---|---|
| `delay-gamemode on` | 89 ms (81–103) | 79 ms (70–85) | 아래 |
| `delay-gamemode off` | 77 ms (72–88) | 61 ms (57–72) | 아래 |
| `sudo delay-gamemode-root on` / `off` (GameMode 훅도 같은 경로) | 54 / 40 ms | 44 / 35 ms | 아래 |
| `delay-open FILE.exe` (실행기 exec 직전까지) | 5.3 ms | 4.0 ms | `basename`과 `env` 프로세스 두 개를 셸 내장으로 |

- 남은 시간의 대부분은 `sudo` 자체(이 VM에서 `sudo -n true` 19–24 ms)와 도우미의 D-Bus 왕복입니다. `sudo`의 PAM 세션
  (pam_systemd, pam_limits, pam_unix)은 이 도우미에만 끔(`Defaults!/usr/local/bin/delay-gamemode-root !pam_session`,
  24 → 19 ms). 인증, sudoers 규칙, sudo의 COMMAND 로그는 그대로입니다.
- 유닛 상태는 `systemctl is-active`(9 ms) 대신 `busctl … ListUnitsByNames` 한 번(3 ms). 유닛 정지/시작(`systemctl`,
  9 ms)은 전환이 기다리지 않습니다(도우미의 잠금을 물고 뒤에서 끝나므로 다음 전환은 여전히 그 뒤에 실행).
- 마우스 가속 프로필은 장치마다 나란히(입력 장치 8개에서 차례로 약 50 ms → 10 ms), 애니메이션 속도는
  `kwriteconfig6`(Qt 프로그램, 26 ms) 대신 셸에서 kdeglobals를 고치고 KConfig 변경 신호를 직접 보냄,
  `gaming.conf`는 awk 두 번 대신 셸에서 한 번, `pkill`은 뒤에서.
- 줄이지 않은 것: `delay-game`(1.4 ms, bash 시작이 전부. 전후 2.0 ms로 같음)과 Android 첫 시작(13 s, Android 부팅 자체).

## 추가 수정: 설치 직후 점검 (ISO 스모크 테스트에서 넘어온 것)

공개 ISO `delayos-2026.11.30`로 새로 설치한 VM(Calamares 기본값, 디스크 지움)에서 확인했습니다.

| 문제 | 원인 | 수정 | 확인 |
|---|---|---|---|
| `delay-sysfiles check`가 새 설치에서 손상 4개 / 파일 7개 | mkarchiso가 라이브 이미지의 `/boot`를 비우고, 설치 프로그램은 커널만 다시 넣음. 그래서 `amd-ucode`, `intel-ucode`의 `/boot/*-ucode.img`와 `memtest86+`(-efi)의 파일이 패키지 DB에만 있음. 마이크로코드는 mkinitcpio `microcode` 훅이 initramfs에 넣으므로(이미지의 Early CPIO 1.06 MiB) 실제 손실은 없음 | `delay-sysfiles` 기본 무시 목록에 `/boot/*-ucode.img`, `/boot/memtest86+`를 추가(파일이 있으면 GRUB이 마이크로코드를 한 번 더 읽음). `delay-postinstall`이 ISO 부팅 메뉴용인 memtest86+ 두 패키지를 지움(`rm_try`, 의존하는 패키지 없음 확인) | 같은 설치에서 전 4개/7개 → 후 0개/0개, 설치된 시스템과 복구 환경 둘 다 |
| 복구 환경에서 `keyring=broken`, 부팅한 시스템에서는 `ok` | 재현되지 않음: 같은 ISO의 새 설치에서 실제 복구 환경(DELAYOS-RE로 부팅, 메뉴 2번)도 `keyring=ok`. 복구 이미지를 chroot로 띄워 시계 −10시간/−3년, `/dev`·`/proc` 없음, `HOME` 없음을 각각 시험해도 키 495개가 모두 읽힘 | 환경에 따라 결과가 달라질 여지를 없앰: 키링을 임시 GnuPG 홈으로 복사해서 읽고(잠금 파일, 에이전트/keyboxd 소켓, trustdb 쓰기, 복구 환경의 `~/.gnupg`와 무관), 시계 차이 무시(`--ignore-time-conflict`, 복구 환경엔 네트워크 시간이 없음), trustdb 검사 안 함. gpg가 실패하면 이유를 `/run/delay-sysfiles/keyring.err`에 남기고 화면에 첫 줄을 보여 줌 | 새 스크립트: 부팅한 시스템 `ok`, 복구 이미지 chroot `ok`, 임시 홈은 지워짐 |
| 설치 때 입력한 암호로 로그인·sudo 실패(테스트 도구) | 제품 문제 아님 | 없음 | 기호가 많은 34자 암호(`'`, `\`, `$`, `&`, `;`, `<>`, `~` 등)를 Calamares에서 **한글 입력 모드를 켠 채**(상단바 표시 "한") 입력해 설치: SDDM 로그인, vmrun 게스트 로그인(PAM), `sudo -S` 모두 성공. 암호 칸은 입력기를 쓰지 않음 |

## 다른 담당에게 넘긴 것

- **셸/UX**: 이 라운드에서 셸 쪽 파일은 건드리지 않았고 새로 찾은 셸 문제는 없습니다. 성능 모드 "게이밍"은
  `delay-gamemode on`을 부르므로 늘어난 타이머 정지를 그대로 받습니다(셸 변경 필요 없음).
- **복구**: `delay-deploy recovery create /`가 파티션을 만든 뒤 `grub.cfg`를 다시 만들지 않아,
  `delay-recovery-ctl status`가 "부팅 메뉴 항목: 없음"이고 `delay-recovery-ctl reboot`이 일반 부팅으로 갔습니다.
  `grub-mkconfig` 뒤에는 정상(새 설치 VM, 디스크를 80 GB로 늘려 만든 경우).
- **복구/테스트**: 시스템 파일 검사 시험에 쓰던 VM(`sfc`)의 디스크는 `/home/test`가 없어 Plasma 세션이 1000번 넘게
  바로 끝나며 다시 시작하고 있었습니다(`@home`이 비어 있음). 그 시험의 재설치/초기화 경로에서 생긴 것인지 확인이
  필요합니다.
- **테스트 도구**(`tools/vm`): `autotest.ps1`의 `Find-Agent`는 192.168.42.128–160만 찾는데 NAT가 .171을 줌. VNC 포트
  5961을 `edmin`, `optapp`이 같이 써서 두 번째 VM의 VNC가 열리지 않음(`vmware.log`: bind address already in use).
- **결정 필요**: NVIDIA `NVreg_InitializeSystemMemoryAllocations=0`(7장).

## 실기기에서만 확인할 수 있는 것

- 이 라운드의 실제 이득(타이머가 게임 중에 돌지 않는 것)은 기능 확인이고, 프레임 시간 효과는 그 작업이 실제로 겹칠 때만
  생깁니다(주 1회 fstrim, 일일 스냅샷). VM에서 재지 않았습니다.
- read-ahead, I/O 스케줄러, btrfs `commit`, NVMe APST: 실제 NVMe/SATA SSD에서 다시 측정.
- AMD GPU: 게이밍 중 `power_dpm_force_performance_level=high`와 `pp_power_profile_mode`(3D_FULL_SCREEN) 비교.
- NVIDIA: 프레임 페이싱 레지스트리 옵션, `InitializeSystemMemoryAllocations`의 성능 차이.
- 실시간 지연 p99 목표(< 100 µs), USB 폴링, 오디오 퀀텀(latency.md의 `delay-latency-test`).
- AutoFDO/Propeller 커널: 실제 9950X3D에서 `sudo delay-kprofile` 프로필 필요.
