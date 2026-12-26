# 시스템 전체 게이밍 최적화 (2026-11-30)

리눅스 쪽에서 손댈 수 있는 모든 구성 요소(커널, 부팅, 서비스, 메모리, 저장 장치, CPU 스케줄러, GPU, Wine/Proton,
네트워크, 오디오, 패키지 빌드, DelayOS 도우미)를 게임 기준으로 다시 감사한 결과입니다. 앞선 라운드
(`reports/optimize-rounds.md`(내부 문서, 저장소에 없음), `reports/optimize-system.md`(내부 문서, 저장소에 없음),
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
| 틱 | `NO_HZ_FULL`(+ `NO_HZ_FULL_NODEF`처럼 `nohz_full=` 없으면 꺼진 상태), `CONTEXT_TRACKING_USER` | 유지. `nohz_full=`가 없으면 사용자 컨텍스트 추적은 static key로 꺼져 있어 비용 없음 |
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
| 빌드: LTO | 7.3.7-2부터 clang full LTO (이전 ThinLTO) | 라운드 17에서 직접 측정해 변경: ThinLTO인 같은 커널과 번갈아 3회씩 부팅해 비교하니 시스템 호출 비용 -12 %(218~224 ns 대 250~252 ns), hackbench 시간 -14 %. 빌드 시간 약 +20 %(줄인 시험 커널 879초 대 744초) |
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
| 처음 쓸 때까지 기다리는 로그인 프로그램 | kclockd(알람·타이머를 한 번이라도 설정했을 때만), kdeconnectd(라운드 18: 휴대폰을 페어링한 뒤에만. KDE Connect 앱을 열면 그때 시작), 파일 색인 끔(baloofilerc) |
| Firefox 기본값 (라운드 18) | `browser.sessionstore.interval` 60초(기본 15초: 프로필 쓰기와 유휴 깨우기가 4분의 1), `browser.tabs.unloadOnLowMemory` 켬(2~4 GB PC에서 OOM 킬러보다 먼저 뒤쪽 탭을 내림). `/usr/lib/firefox/browser/defaults/preferences/delayos.js`, 사용자가 바꾼 값이 우선. profile-sync-daemon은 넣지 않음: 프로필을 RAM에 두어 2 GB에 불리하고, 비정상 종료 때 최대 1시간치를 잃음 |
| 타이머 | 위 표 + delay-boot-ok, systemd-tmpfiles-clean. man-db/plocate는 기본 설치에 없음 |
| journald | 50 MB, 파일당 10 MB, 1개월, wall 끔. potato/low 등급은 메모리/200 MB(hw-tier.md) |
| coredump | 덤프당 2 GiB, 합계 1 GiB: 큰 게임이 죽어도 수 GB를 쓰지 않음 |
| ananicy-cpp | DelayOS 자체 규칙(`/etc/ananicy.d/00-delayos`)으로 D-Bus·NM·ppd·kded6를 SCHED_IDLE에서 뺌. 게임 프로세스는 GameMode가 renice |

## 4. 메모리

바꾼 것 없음. 모두 앞선 라운드에서 측정했고 다시 확인했습니다.

| 항목 | 값 | 근거 |
|---|---|---|
| zram | zstd, RAM×1(작은 RAM은 ×1.5/×2), 우선순위 100, zswap 끔(`zswap.enabled=0` + udev) | 라운드 5: lz4와 차이 잡음 안, zstd가 같은 RAM에 1/3 더 담음. potato(2코어)는 lz4 |
| `vm.swappiness` | 150 (zram이 켜지면 udev가 설정) | 라운드 5 |
| `vm.page-cluster` | 0 | zram은 읽기 묶음이 이득 없음 |
| `vm.vfs_cache_pressure` | 50 | |
| dirty | `dirty_ratio=10`, `dirty_background_ratio=3`, 느린 장치는 장치별 256/16 MB 상한 | 게임 에셋 쓰기(설치·패치)가 한 번에 몰리지 않음. 바이트 기준 값은 NVMe의 쓰기 버스트를 막아 넣지 않음 |
| THP | always + `defer+madvise` + `max_ptes_none=32` | 백그라운드에서 큰 페이지로 합칠 때 512페이지 중 빈 페이지를 최대 32개까지 채웁니다. 데스크톱 VM의 유휴 메모리가 줄었습니다. 실제 PC 게임 성능은 미측정입니다. |
| MGLRU | 켜짐, `min_ttl_ms=1000`(RAM 1.5 GB 이상, 부팅 뒤 `delay-hwtier`가 설정; 그 아래는 0) | 라운드 4. 2026-12-01: tmpfiles로 부팅 초부터 1000이던 것이 512 MB PC에서 부팅 중 OOM(검은 화면)을 일으켜 옮김(docs/bughunt/area-d.md D-1) |
| compaction | `compaction_proactiveness=0`, `watermark_boost_factor=0` | 게임 중 백그라운드 압축 없음 |
| KSM | 꺼짐(`run=0`) | 게임 메모리를 훑지 않음 |
| hugetlbfs | 커널에 있음, 예약 없음 | 쓰는 게임이 없음; 예약은 RAM을 묶어 둠 |
| 셰이더 캐시 | Mesa 10 GB, NVIDIA 10 GiB + 정리 안 함, Steam 셰이더 사전 처리 스레드 3/4 코어 | 유지. DXVK/VKD3D 상태 캐시는 GPL 이후 쓰이지 않음 |
| `vm.max_map_count` | 2147483642 | 유지 |

### Xwayland를 X11 프로그램이 처음 뜰 때 시작 (2026-12-26)

실제 PC(7800X3D, RTX 4060, RAM 32 GB)에서 로그인 뒤 220초 유휴 상태를 쟀습니다. X11 프로그램이 하나도 없는데
Xwayland가 떠 있었고, 원인은 로그인 때 시작하는 X11 전용 보조 프로그램 넷이었습니다: fcitx5(환경에 `DISPLAY`가
있으면 X에 접속), kded의 gtkconfig 모듈이 띄우는 `xsettingsd`, `kaccess`, `xembedsniproxy`.

| | 바꾸기 전 | 바꾼 뒤 |
|---|---|---|
| 프로세스 PSS 합계 | 618.9 MB | 579.2 MB |
| MemFree | 28,958 MB | 29,098 MB |
| Xwayland / kaccess / xembedsniproxy / xsettingsd | 59.6 / 12.7 / 6.3 / 약 1 MB | 실행 안 함 |
| kwin_wayland PSS | 267.7 MB | 299.5 MB |

kwin_wayland의 PSS가 오른 것은 NVIDIA·LLVM 라이브러리 페이지를 Xwayland와 나눠 세지 않게 됐기 때문이고, 실제로
쓰는 양이 늘어난 것이 아닙니다(PSS는 공유 페이지를 쓰는 프로세스 수로 나눕니다).

- `plasma-kded6.service.d/10-delay-x11-on-demand.conf`: kded를 `DISPLAY` 없이 실행합니다. kded는 xsettingsd의
  설정 파일을 계속 쓰고, 실행 중인 xsettingsd에 다시 읽으라고 알립니다(테마 전환으로 확인).
- `plasma-kaccess.service.d`, `plasma-xembedsniproxy.service.d`: 아래 스크립트가 있으면 로그인 때 시작하지 않습니다.
- `/etc/xdg/Xwayland-session.d/30-delay-x11-helpers`: KWin이 Xwayland를 시작할 때 실행합니다. xsettingsd,
  xembedsniproxy, kaccess를 그때 시작합니다.
- `delay-fcitx5.desktop`: fcitx5를 `DISPLAY` 없이 시작합니다. Xwayland가 뜨면 KDE의 `20-fcitx-x11`이 fcitx5를
  X에 연결합니다(`XIM_SERVERS = @server=fcitx` 확인).

확인한 것: X11 GTK 프로그램을 시작하면 Xwayland가 0.11초 뒤 뜨고 세 보조 프로그램이 모두 active, Steam 트레이
아이콘 표시, 라이트/다크 전환 때 xsettingsd가 설정을 다시 읽음. 확인하지 않은 것: X11 프로그램 안에서의 실제 한글
입력, XEmbed 방식 트레이 아이콘을 쓰는 오래된 프로그램. Xwayland는 한 번 뜨면 로그아웃까지 남습니다(KWin 동작).

같이 고친 것: X11로 뜬 GTK 프로그램의 창 버튼이 Breeze 화살표 모양으로 나오던 것. 버튼 그림(`window_decorations.css`)
을 kded의 GTK 모듈이 Wayland에서만 넣어 주고 있었습니다. 로그인 스크립트 `delay-aurorae-gtk.sh`가 `gtk.css`
둘째 줄에 직접 가져오게 해서 X11·Wayland 모두 같은 버튼이 나옵니다.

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
| scx_lavd | 라운드 17부터 선택 사항(설정 › CPU 스케줄러). 기본은 커널의 BORE (깨우기 지연 평균 484 µs / p99 2.8 ms, lavd는 1574 µs / 17.2 ms) | 선택 사항 (라운드 1에는 예전 커널에서 lavd 238 ms vs BORE 792 ms 앱 시작으로 측정) |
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
| NVIDIA | open 커널 모듈(GSP), `nvidia_drm modeset=1 fbdev=1`, `PreserveVideoMemoryAllocations=1`, 셰이더 캐시 10 GiB, 게임별 Reflex/`__GL_MaxFramesAllowed=1` | 유지. `NVreg_RegistryDwords` 류의 프레임 페이싱 조정은 드라이버 버전마다 다르고 검증할 GPU가 없어 넣지 않음. **열린 질문:** `usr/lib/modprobe.d/nvidia.conf`의 `NVreg_InitializeSystemMemoryAllocations=0`은 드라이버가 GPU용 시스템 메모리를 지우지 않게 함. 커널의 `init_on_alloc`이 페이지 할당기에서 나온 페이지는 지우지만 드라이버 안에서 재사용하는 페이지까지 덮는지는 확인하지 못함. "보안과 속도를 바꾸지 않음" 규칙에 걸릴 수 있어 그대로 두고 결정을 넘김 |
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

## 13. 게이밍 7개 항목 (2026-12-01, 사용자 승인 목록)

측정 VM `gopt`: VMware Workstation, EFI, 8 vCPU를 소켓 2개 × 4코어(NUMA 노드 2개, L3 2개: 게스트에 96 MB씩 보임),
8 GB, 2026-12-01 ISO의 라이브 세션, 40 GB 가상 SATA 디스크(btrfs 시험용). 저장소 파일을 ISO 파일 위에 올려 시험했습니다.
호스트(9950X3D)에서 다른 VM 2대가 함께 돌았으므로 값이 크게 흔들리고, 비교는 번갈아 잰 회차로 합니다. 측정용 프로그램
(배포하지 않음): `framebench`(게임 같은 프레임 루프: 스레드 4개가 프레임마다 24 MB 작업 집합을 무작위로 훑고, 프레임 시간으로
평균 fps, 1% low, 0.1% low, p99를 냄), `noise`(스레드마다 64 MB를 계속 훑는 배경 부하).

| # | 항목 | 결과 | 남김/뺌 |
|---|---|---|---|
| 1 | X3D 게임 전용 CCD | 1% low 2.6 → 15.7 fps(중앙값, 아래) | 남김 |
| 2 | Steam 라이브러리 btrfs 압축 끔 | 큰 파일 순차 읽기 CPU −33 %, 쓰기 CPU −39 %, 시험 데이터의 디스크 사용 4.0 → 6.0 GB | 남김 |
| 3 | CAKE / Steam 다운로드 제한 | 아래 | CAKE 뺌, Steam 자체 설정 사용 |
| 4 | 셰이더 캐시 상한, Fossilize | 설정(측정할 GPU 없음), Fossilize 일시 정지 동작 확인 | 남김 |
| 5 | AMD Anti-Lag | 이미 켜져 있음(RADV + VKD3D-Proton), 끄는 스위치만 추가 | 남김 |
| 6 | 게임 우선순위 | nice −10이 −5보다 나은 점 없음 | −10 → −5 |
| 7 | NVIDIA | 세대별 NVIDIA 권장값 확인, 셰이더 캐시 상한이 실제로 걸리게 | 남김 |

### 13.1 X3D: 게임 전용 CCD

구현과 동작은 [gaming-performance.md](gaming-performance.md) 3장. 확인(가짜 토폴로지: 비공개 마운트 네임스페이스에서
`cpu0-7/cache/index3`에 tmpfs 파일을 bind mount):

| 토폴로지 | 결과 |
|---|---|
| CPU 0-3 L3 96 MB, 4-7 L3 32 MB | system.slice, background.slice, 앱 단위 10개, 인터럽트 11개(vmxnet3 MSI-X 9개, vmwgfx, ...) → 4-7. 끄면 단위마다 이전 값(빈 값), 인터럽트마다 이전 CPU로 정확히 돌아감 |
| 반대(4-7이 V-Cache) | 0-3으로 나뉨: CCD0을 가정하지 않음 |
| L3 하나(0-7 공유), L3 둘 같은 크기(이 VM의 실제 토폴로지) | 아무것도 바꾸지 않음 |
| GameMode 게임이 도는 단위 | `AllowedCPUs=0-3`(V-Cache), 나머지 다른 CCD |

1% low, 같은 VM, 배경 부하 10스레드(system.slice 6, background.slice 2, 다른 앱 2), 4회 번갈아(25초씩, fps):

| 상태 | 평균 fps | 1% low | p99 프레임 시간 |
|---|---|---|---|
| 게이밍 모드 끔 | 39.9 / 36.3 / 17.9 / 26.6 | 3.9 / 2.3 / 2.0 / 2.9 | 167 / 273 / 455 / 259 ms |
| 게이밍 모드(부스트만, L3가 같은 토폴로지) | 17.5 / 38.7 / 33.1 / 26.8 | 2.8 / 3.2 / 3.1 / 2.5 | 302 / 262 / 290 / 235 ms |
| 게이밍 모드 + CCD 나눔 | 110.5 / 106.1 / 545.1 / 126.8 | 22.1 / 8.5 / 40.9 / 9.4 | 29 / 32 / 16 / 42 ms |
| (부하 없음) | 393 | 207 | 4.3 ms |

전환 시간(5회): `delay-gamemode-root on`은 41–50 ms에 돌아오고(전과 같음) 나누기는 도우미의 잠금을 문 채 뒤에서
0.66–1.5 s에 끝납니다(단위마다 systemctl 한 번, 나란히). `off`는 38–50 ms, 되돌리기 0.56–1.1 s. 다음 전환은 잠금 때문에 그 뒤에
실행됩니다. 게임 플래그가 남았는데 gamemoded가 죽은 경우(충돌 복구)도 `off`에서 모두 되돌아감을 확인했습니다.

VM의 vCPU 8개에 스레드 14개가 몰린 극단적인 경우라 배수 자체는 실제 PC의 값이 아닙니다. 실제 9950X3D에서는 다른 CCD가 16
스레드라 배경 작업이 넉넉히 들어가고, 이득은 배경 작업이 V-Cache와 게임 코어를 빼앗지 않는 것(캐시 오염 + 선점)입니다.
측정 중 발견: 이 VM에서 GameMode의 `pin_cores`가 게임을 2,6,7번 CPU에 묶어, V-Cache 집합(0-3)과 겹치는 CPU 하나에 스레드
5개가 몰렸습니다(L3가 같은 VM에서 GameMode가 고른 값). 실제 X3D에서는 GameMode와 DelayOS가 같은 sysfs 값(L3 크기)으로
같은 CCD를 고르므로 겹침이 CCD 전체입니다. 측정은 `~/.config/gamemode.ini`의 `pin_cores=no`로 했습니다.

### 13.2 Steam 라이브러리: btrfs 압축 끔

`/usr/lib/delayos/delay-steam-nocompress`(사용자 서비스, `delay-steam-compat`가 일할 때 한 번 실행하고
`delay-steam-nocompress.path`가(사용자 매니저가 `default.target`에서 끌어옴, 14.6) `libraryfolders.vdf`를 지켜봄): btrfs에 있는 모든 Steam 라이브러리의 `steamapps`와 그 아래
`common`/`downloading`/`temp`/`shadercache`/`workshop`/`compatdata`, `common/*`에 `btrfs property set … compression none`.
사용자가 직접 설정할 수 있는 속성입니다(root 불필요, VM 확인). CoW와 체크섬은 그대로(nodatacow 아님). 이미 쓰인 파일은 그대로이고
새로 쓰는 파일부터 적용됩니다. NTFS/exFAT/ext4 라이브러리는 건너뜁니다. VM 확인: 기본 라이브러리 즉시, Steam이
`libraryfolders.vdf`를 새로 써서(이름 바꾸기) 추가한 두 번째 라이브러리도 바로, 그 안에 새로 쓴 파일 494 MB는 압축 없음
(같은 데이터가 기본 마운트에서는 278 MB로 압축됨).

fio, 같은 btrfs(`compress=zstd:1`), 캐시 비우고 3회 번갈아, CPU는 `/proc/stat` 전체(압축 풀기는 kworker에서 돌기 때문):

| 데이터 | 압축(기본) | 압축 끔 |
|---|---|---|
| 큰 파일 2개 × 3 GB(실행 파일·라이브러리를 묶은 압축 안 된 `.pak` 같은 내용, 37 %로 압축됨) 순차 1 MB 읽기 | 3458 / 3201 / 3616 MB/s, CPU 820 / 886 / 785 jiffies | 3435 / 3564 / 3187 MB/s, CPU 548 / 546 / 612 |
| 같은 파일 64 KB 무작위 읽기 12초 | 2130 / 2075 / 2136 MB/s, CPU 4241 / 4212 / 4276 | 2168 / 2212 / 2197 MB/s, CPU 3943 / 4037 / 4067 |
| 작은 파일 75 000개(`/usr/lib` 5 GB + 1 GB 압축 불가 데이터) 전부 읽기 | 19.5 / 19.7 / 18.6 s, CPU 1823 / 1798 / 1760 | 22.1 / 20.9 / 21.6 s, CPU 1884 / 1753 / 1820 |
| 같은 6 GB 쓰기 | 34.6 s, CPU 4124 | 32.6 s, CPU 2520 |
| 디스크 사용 | 4.0 GB | 6.0 GB |

판단: 큰 에셋 파일의 로딩에서 CPU가 1/3 덜 듭니다(9950X3D라면 압축 풀기 0.4~0.5 코어·초/GB 정도가 게임 시작과 레벨
스트리밍에서 빠짐). 처리량은 이 VM에서는 호스트 캐시가 한계라 같았고, 실제 NVMe(7 GB/s)에서는 zstd 풀기가 코어당
GB/s 수준이라 압축된 쪽이 CPU에 묶일 수 있습니다. 작은 파일 많은 경우는 압축 쪽이 오히려 약간 빨랐습니다(읽을 양이 적음).
대가는 압축되던 게임 데이터의 디스크 공간(이 데이터에서 +50 %). 대부분의 게임 파일은 이미 압축되어 있어(btrfs가 압축을
시도하다 포기) 실제 증가는 더 작습니다. 원하는 사람은 `btrfs property set <라이브러리>/steamapps compression zstd`로
되돌립니다(로그인 때 다시 none이 되지 않게 하려면 `systemctl --user mask delay-steam-nocompress.service`).

### 13.3 네트워크: CAKE, Steam 다운로드

VM 안의 네트워크 네임스페이스 셋으로 집 회선을 흉내 냈습니다: PC → 공유기(업로드 40 Mbit/s, 1.5 MB FIFO 버퍼 =
흔한 공유기의 깊은 버퍼, 서버까지 기본 10 ms) → 서버. PC에서 TCP 업로드 4개(iperf3)를 20초 돌리며 20 ms마다 ping(700개).
PC 쪽 qdisc만 바꿉니다(`fq` = DelayOS 기본, `cake` = 대역폭 지정 없음, `cake bw` = `bandwidth 38mbit`, 회선의 95 %):

| 혼잡 제어 | qdisc | ping 중앙값 | p99 | 최대 | 업로드 |
|---|---|---|---|---|---|
| BBRv3(DelayOS 기본), 5회 | fq | 29.3–29.8 ms | 33.8–34.8 ms | 35–670 ms(5회 중 2회 시작 순간 1개) | 38.2 Mbit/s |
| BBRv3, 5회 | cake | 29.2–29.7 ms | 33.1–35.2 ms | 34–695 ms(5회 중 3회 시작 순간 1~2개) | 38.2 Mbit/s |
| BBRv3, 3회 | cake bw | 평균 10.4–11.2 ms | - | 12–633 ms | 35.6–36.0 Mbit/s |
| CUBIC, 2회 | fq / cake / cake bw | 평균 952–992 / 916 / 10.4 ms | - | - | 42.6 / 42.9 / 36.2 Mbit/s |

판단: 대역폭을 모르는 CAKE는 fq와 같습니다(병목은 PC가 아니라 공유기라서 PC의 qdisc에는 대기열이 생기지 않음). 효과가
있는 것은 실제 업로드 속도보다 조금 낮게 대역폭을 지정한 CAKE뿐인데(대기열이 PC로 옮겨 옴), DelayOS는 회선 속도를 모르고
잘못 지정하면 아무 효과가 없거나(높게) 업로드를 깎습니다(낮게). 또 BBR이 이미 자기 업로드의 대기열을 작게 유지합니다
(CUBIC이면 1초 가까운 지연이 BBR에서는 +20 ms). 게임 중 핑 튐의 흔한 원인인 다운로드(Steam 업데이트)는 들어오는 방향이라
PC의 송신 qdisc로는 고칠 수 없습니다. **CAKE는 넣지 않았습니다.**

Steam 다운로드: Steam 자체 설정이 있습니다. 설정 > 다운로드 > "게임 플레이 중 다운로드 허용"(기본 꺼짐)이 꺼져 있으면 Steam은
Steam 게임이 도는 동안 다운로드를 멈춥니다. DelayOS는 이 설정을 바꾸지 않습니다(사람이 켰다면 그 선택). Steam 밖의 게임(
Lutris, 버튼만 켠 경우)을 위한 cgroup 방식은 넣지 않았습니다: cgroup v2에는 `net_prio`/`net_cls`가 없고, 다운로드는
들어오는 트래픽이라 cgroup별 qdisc 분류가 되지 않으며(병목은 이미 지난 뒤), Steam이 시작한 게임은 Steam과 같은 cgroup에 있어
"Steam만"을 고를 수 없습니다(게임의 통신까지 제한됨).

### 13.4 셰이더 캐시와 Fossilize

- Mesa(RADV/ANV, AMD·Intel에서는 DXVK/VKD3D-Proton의 파이프라인도 여기): `~/.cache/mesa_shader_cache_db`, 10 GB(그대로).
- NVIDIA: `~/.cache/nvidia`, 10 GiB. `__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1`을 뺐습니다: 이 값은 크기 검사를 끄는 것이라
  10 GiB가 상한으로 작동하지 않았습니다.
- DXVK 상태 캐시와 VKD3D-Proton 캐시 파일: 기본은 게임 `.exe` 옆(읽기 전용이나 NTFS 폴더에서는 못 씀). Steam 밖(Wine,
  Lutris, umu)에서는 `~/.cache/dxvk`, `~/.cache/vkd3d-proton`(`environment.d`). 사용자 tmpfiles
  (`/usr/share/user-tmpfiles.d/delayos-shader-cache.conf`)가 폴더만 만듭니다(나이로 지우지 않음: `noatime`이라 "90일 동안 안 씀"이 "90일 동안 안 바뀜"이 되어, 캐시가 다 채워진 게임의 파일이 매일 해도 지워졌습니다. 파일은 게임당 수십 MB). Steam의
  Proton은 게임별로 `steamapps/shadercache`를 지정하고 Steam이 관리하므로 그대로입니다.
- Fossilize(`fossilize_replay`): DelayOS ananicy 규칙(`BG_CPUIO`)이 이미 nice 16 + SCHED_IDLE + 유휴 I/O로 돌립니다(이름이
  15자로 잘려도 맞는지 VM에서 같은 이름의 프로세스로 확인: `IDL`). 게이밍 모드에서 일시 정지(SIGSTOP)하고 끌 때 같은
  프로세스만 계속(SIGCONT)합니다. 자세한 규칙은 gaming-performance.md 5장. GPU가 없는 VM이라 실제 셰이더 끊김은 재지 못했습니다.

### 13.5 AMD Anti-Lag

gaming-performance.md 5장 "게임별 옵션". 요약: Mesa 26.3 RADV가 `VK_AMD_anti_lag`를 켜는 옵션 없이 제공하고 VKD3D-Proton
3.0+가 알아서 씁니다. 그래서 DelayOS가 켤 것은 없고 `amd_anti_lag=0`(끄기)만 추가했습니다. 제3자 레이어는 넣지 않았습니다.

### 13.6 게임 우선순위

배경 부하(`noise` 8스레드, nice 0, 같은 CPU) 옆에서 `framebench`를 nice 0 / −5 / −10으로, 4회 번갈아(scx_lavd Auto):

| nice | 평균 fps | 1% low |
|---|---|---|
| 0 | 101.6 / 38.1 / 72.6 / 44.4 | 21.7 / 4.0 / 6.4 / 4.4 |
| −5 | 76.0 / 59.1 / 46.7 / 66.8 | 11.2 / 7.6 / 4.1 / 12.2 |
| −10 | 78.5 / 46.4 / 45.6 / (56.7*) | 9.3 / 4.1 / 4.7 / (6.7*) |

(*ananicy가 그 회차 도중 −4로 바꿈.) 회차 간 흔들림이 nice 차이보다 큽니다. scx_lavd는 nice보다 지연 민감도로
고르므로(3장의 SCHED_IDLE 실험과 같은 결론) −10은 −5보다 나은 점이 없고, BORE(potato 등급)에서는 게임이 −10이면
같은 CPU의 KWin·PipeWire보다 앞서 버립니다. 그래서 GameMode `renice`를 10 → 5로(= ananicy "Game"과 같은 −5).
확인한 사실: GameMode는 nice가 0이 아닌 게임은 바꾸지 않습니다. Steam 게임은 `reaper`(ananicy −4)에서 −4를 물려받고,
ananicy 규칙에 있는 게임 13 528개는 −5를 받으므로 이 값은 그 밖의 게임에만 적용됩니다. I/O 우선순위 `ioprio=0`(best-effort
최고 단계)는 그대로(BFQ/mq-deadline에서만 의미, NVMe의 kyber는 무시). 실시간 오디오: PipeWire가 rtkit으로 받고, 사용자
프로그램에는 `rtprio` 한도가 없으며(limits.d 확인), Wine 11.23 wineserver는 rtkit을 쓰지 않습니다(바이너리 확인: 대신 nice
범위로 스레드 우선순위를 옮김). 넣을 것이 없었습니다.

### 13.7 NVIDIA

gaming-performance.md 4장의 표. 바꾼 것은 셰이더 캐시 정리를 다시 켠 것과 `modprobe.d/delay.conf`의 근거 주석입니다.
GPU가 없어 측정하지 못했습니다.

### 13.8 남은 것(실제 PC에서)

- 9950X3D에서 CCD 나눔의 실제 1% low(배경 작업 + 게임), 인터럽트 이동 뒤 GPU/NIC 지연(`delay-latency-test`).
- NVMe에서 btrfs 압축 유무의 게임 로딩 시간.
- RADV Anti-Lag의 실제 지연 감소(AMD GPU + VKD3D-Proton 3.x 게임), 어떤 GPU 세대에서 RADV가 확장을 내놓는지.
- Fossilize 일시 정지를 Steam 로그인 상태의 실제 셰이더 처리로(이 VM은 Steam 로그인 없음).

## 14. 2라운드: 설치·부팅·복구·업데이트·유휴 (2026-12-01)

셸/앱을 뺀 나머지(설치, 부팅, 첫 부팅, 복구 환경, 업데이트 훅, 유휴, 핫패스 도우미)를 다시 재고 줄였습니다. 앞 장들에서
이미 "이득 없음"으로 잰 것(read-ahead, unsquashfs 캐시 크기, 커널 옵션 등)은 다시 하지 않았습니다.

측정 VM `s2sys`: VMware Workstation, EFI, 4 vCPU, 6 GB, 3D 켬(vmwgfx), 60 GB 가상 SATA SSD, NAT. ISO
`delayos-2026.12.01`로 Calamares 기본값(디스크 지움, 추천 설치) 설치 후, ISO 이후 커밋된 저장소 파일(셸·앱 포함 148개,
Calamares 제외)을 덮어 "A = 이 라운드 전(HEAD)"으로 맞췄습니다. 호스트에서 다른 VM 2~3대가 함께 돌았으므로 모든 비교는
같은 시간대에 A/B를 번갈아 잰 중앙값입니다. 측정 스크립트는 배포하지 않습니다(부팅 지점은 systemd 단조 시각, 설치는
Calamares `session.log`의 작업 시각과 `PS4='+ $EPOCHREALTIME'`로 추적한 `delay-postinstall`).

### 14.1 요약

| 항목 | 전 (A) | 후 (B) | 무엇을 |
|---|---|---|---|
| 설치(파티션 → 마운트 해제, 온라인, 추천) | 136 s (135–148, n=3) | 111 s (110–113, n=3) | 14.2 |
| └ `delay-postinstall` | 66 s (64–83) | 42 s (40–44) | 14.2 |
| 부팅: 커널 → SDDM 시작 (실제 GPU 경로, 아래) | 2.52 s (2.40–2.74, n=6) | 2.39 s (2.28–2.46, n=6) | 14.3 |
| 부팅: 사용자 공간 → SDDM | 1.27 s (1.15–1.44) | 1.11 s (1.04–1.20) | 14.3 |
| 부팅: 커널 → 데스크톱(plasmashell, 자동 로그인) | 4.25 s (4.15–4.42) | 4.15 s (3.96–4.29) | 14.3 |
| `sysinit.target` (사용자 공간 기준) | 726 ms | 662 ms | 14.3 zram |
| 복구 환경: 커널 → 복구 메뉴 | 7.57 s (7.47–7.60, n=5) | 3.34 s (3.28–3.37, n=3) | 14.4 |
| 유휴: `delay-greeter-watch` 깨우기 (세션 중) | 0.2 /s | 0 (90 s 동안 0회) | 14.5 |
| 로그인마다: 자동 설치 자동 시작 항목 | 19 ms (Python 시작) | 1.2 ms (셸) | 14.6 |
| 로그인마다: Windows 전환 도우미(Windows 없음; 17라운드에서 기능 제거) | 25.4 ms | 2.6 ms | 14.6 |
| 로그인마다: Steam 기본값(Proton 설치됨) | 22.8 ms | 2.0 ms | 14.6 |
| 로그인마다: 성능 모드(일반), 환영, 사용자 생성기 | 5.7 / 7.2 / 3.6 ms | 1.9 / 1.7 / 1.9 ms | 14.6 |
| "추천 구성 다시 설치"(Minimal → Full) 목록 분류, 180개 | 33.4 s | 0.35 s | 14.7 |
| Minimal 설치의 제거 목록 검사 (`delay-edition check`) | 1.15 s | 0.35 s | 14.7 |

### 14.2 설치

A(이 라운드 전)의 첫 설치를 작업별로 나눈 것(전체 148 s):

| 작업 | 시간 |
|---|---|
| 파티션(GPT, ESP, 루트) + 복구 파티션 | 12 s |
| 이미지 풀기(`unpackfsc`) | 27–32 s |
| `delay-postinstall` | 83 s: 매체 패키지 14 s, 라이브 전용 패키지 제거 2 s, GPU 드라이버 정리 5 s, **`delay-cpu-opt enable` 60 s** |
| initramfs 4개(`delay-initramfs-all`, 동시) | 20–21 s |
| 사용자·GRUB·공장 초기화 사본·마운트 해제 | 4 s |

`delay-cpu-opt enable` 60 s의 내용(pacman.log): 업데이트 내려받기 9 s, 업그레이드 26 s 가운데 **20 s가
`90-mkinitcpio-install.hook`의 `mkinitcpio -P`**(linux-lts 6.18.65 → 6.18.66: default + fallback을 차례로), 그리고
Proton DelayOS 내려받기 20 s + 설치 4 s. 그 이미지들은 바로 뒤 Calamares의 initcpio 단계가 모두 다시 만듭니다(그것도
`initcpiocfg`가 HOOKS를 쓰기 전의 설정으로 만든 것).

바꾼 것:

1. **설치 중 mkinitcpio 훅은 커널만 복사**(`usr/local/bin/delay-postinstall`). 패키지의 훅 파일을 `/etc/pacman.d/hooks/`에
   복사하면서 `Exec`만 `env PATH=/var/lib/delay/initcpio-later:/usr/bin …/scripts/mkinitcpio install`로 바꾸고, 그 폴더의
   `mkinitcpio`는 아무것도 하지 않습니다. 그래서 훅의 다른 일(새 커널을 `/boot`로 복사, 새 커널 패키지의 preset 생성)은
   업스트림 스크립트 그대로 하고 이미지 생성만 건너뜁니다. 스크립트 끝(EXIT trap)에 지워집니다. 예전에는 훅을 `/dev/null`로
   막았다가 `delay-cpu-opt` 직전에 다시 켰기 때문에, 설치 때 새 커널·펌웨어·systemd가 있으면(배포 후 며칠이면 거의 항상)
   이미지를 두 번 만들었습니다. 확인: B 설치에서 linux-lts 6.18.66이 `/boot/vmlinuz-linux-lts`로 복사되고(파일의 버전
   문자열), 4개 이미지가 initcpio 단계에서 만들어지고, 덮어쓴 훅 파일과 임시 폴더가 남지 않음.
2. **Proton 미리 받기**(`delay-cpu-opt prefetch DIR`, 새 하위 명령). `delay-postinstall`이 pacman.conf 편집(multilib,
   ParallelDownloads, `[delayos]`)을 매체 패키지 설치 앞으로 옮기고, Proton DelayOS를 뒤에서 내려받기 시작합니다. 자기
   패키지 DB 사본(`--dbpath`)과 자기 잠금을 쓰므로 옆의 pacman과 부딪치지 않고, 설치는 하지 않으며, `enable`이 설치할
   조건(DelayOS 저장소, v3 이상 CPU)일 때만 받습니다. `enable` 직전에 기다렸다가 완성된 파일만 pacman 캐시로 옮깁니다
   (`.part` 제외; 설치 때 pacman이 서명을 다시 확인). 스크립트가 중간에 끝나면 EXIT trap이 내려받기를 멈춥니다.
   `delayos.cpuopt=off`면 하지 않습니다.

| 설치 (번갈아, 같은 라이브 세션) | A1 | B1 | A2 | B2 | A3 | B3 |
|---|---|---|---|---|---|---|
| 전체 (s) | 148 | 110 | 135 | 111 | 136 | 113 |
| `delay-postinstall` (s) | 83 | 44 | 64 | 40 | 66 | 42 |
| └ `delay-cpu-opt enable` (s) | 60.0 | 18.2 | 41.4 | 16.0 | 42.7 | 17.1 |

A1은 Proton 첫 내려받기(20 s)가 느렸고, 뒤의 회차는 미러 쪽 캐시로 9 s. 이미지 풀기(27–32 s)와 initramfs(20–21 s)는
같습니다. 오프라인 설치에는 두 변경 모두 해당이 없습니다(그때는 `enable`이 미뤄지고 내려받을 것도 없음).

재고 넣지 않은 것:

- `unsquashfs` 스레드/큐: `-p 4`(기본) 22.1/32.6 s, `-p 8` 22.2/23.1 s, `-da 512 -fr 512` 23.2/22.2 s. 차이 없음
  (optimize-system.md의 결론과 같음). 쓰는 쪽(btrfs zstd:1)이 같이 CPU를 씁니다.
- initramfs 20 s: 대부분 fallback 두 개(각 225–229 MB: autodetect 없이 모든 GPU 모듈과 펌웨어)를 mkinitcpio(bash)가
  모으는 시간. fallback은 복구 경로라 빼지 않았고, 이미지를 ISO에 미리 만들어 두는 것은 HOOKS가 설치마다(LUKS, plymouth,
  xfs) 달라 맞지 않습니다.
- 매체 패키지 설치 14 s, GPU 드라이버 정리 5 s(nvidia-dkms 제거의 depmod 3 s 포함): pacman 자체 시간.

### 14.3 부팅

VM의 `delay-render-detect`는 vmwgfx라 `eglinfo`로 물어보느라 0.6–1.1 s 걸리고 그동안 SDDM을 막습니다. 실제 GPU(amdgpu,
i915, nvidia…)에서는 바로 결정되므로, 측정은 `/etc/delay/render.conf`에 `MODE=hardware`(이 VM에서도 결과는 같은
hardware)를 두어 **실제 PC의 경로**를 재었습니다. 이렇게 하면 SDDM 앞의 경로가 드러납니다:

`basic.target` → NetworkManager(0.46 s) → `network.target` → `systemd-user-sessions`(업스트림 `After=network.target`) →
SDDM. NetworkManager 로그를 보면 그 가운데 0.25 s가 "hostname: using hostnamed" 앞의 대기였습니다: NM이 시작하며
systemd-hostnamed에 물을 때 그제서야 hostnamed가 D-Bus로 기동됩니다.

바꾼 것:

1. **NetworkManager와 함께 hostnamed 시작**: `usr/lib/systemd/system/NetworkManager.service.d/25-delay-hostnamed.conf`
   (`Wants=systemd-hostnamed.service`). 같은 일을 조금 일찍 할 뿐이고 hostnamed는 쉬면 스스로 끝납니다. 이후 NM의
   hostname 단계는 1–2 ms.
2. **zram 스왑을 `swap.target` 앞에서 빼기**: `usr/lib/systemd/system-generators/delay-zram-swap-generator`(delayos-settings-base; 처음에는 `/etc`의 고정 유닛이었음). zram-generator가
   만드는 유닛과 같고 `Before=swap.target`만 없습니다. `sysinit.target`은 `swap.target`을, 그 뒤의 모든 서비스는
   `sysinit.target`을 기다리므로, 부팅 전체가 zram 장치 만들기 + `mkswap` + `swapon`(이 VM 약 0.1 s, RAM이 클수록 김)을
   기다렸습니다. 스왑은 같은 때에 나란히 켜집니다. 유닛은 생성기의 `swap.target.wants` 링크로 당겨지므로, zram0이 설정에
   없으면(크기 0, 다른 fs-type) 아무것도 시작하지 않습니다. 이 생성기는 zram-generator를 한 번 더 돌려 그 유닛에서 `Before=swap.target` 줄만 빼므로(드롭인으로는 의존성을 뺄 수 없음) 우선순위와 옵션은
   생성기가 `zram-generator.conf`에서 쓰는 값 그대로입니다(docs/bughunt/round3-ui.md).
3. **`delay-firstboot`의 매 부팅 부분에서 프로세스 없음**: `#!/usr/bin/env bash` → `#!/bin/bash`, `grep`(2번)·`awk` →
   bash 내장. 디스크 캐시가 빈 부팅 때는 이 프로그램들을 읽어 오는 것이 시간의 대부분이었습니다(전 67–263 ms, 후 37–94 ms;
   따뜻할 때 6.0 → 1.5 ms).
4. **`delay-hwtier`**: 출력 파일 세 개에 부팅마다 `mv` 3번 + 서브셸 3번 → 처음 쓰는 파일은 `ln` 내장(하드 링크, 원자적)으로
   공개하고 `printf -v`. 바꿀 때(부팅 뒤 GPU가 생김)만 `mv`. 출력 세 파일은 전과 바이트 단위로 같음(`cmp`). 따뜻할 때
   9.3 → 4.9 ms, 부팅 중 85 → 48 ms(중앙값).

번갈아 잰 부팅 6회씩(A, B; 앞의 라운드 3회 + 확인 3회), 커널 시작부터의 초:

| | A | B |
|---|---|---|
| SDDM 시작 | 2.563 / 2.580 / 2.400 / 2.739 / 2.464 / 2.485 → **2.52** | 2.319 / 2.279 / 2.387 / 2.458 / 2.418 / 2.392 → **2.39** |
| plasmashell 준비(자동 로그인) | 4.295 / 4.257 / 4.145 / 4.421 / 4.204 / 4.235 → **4.25** | 4.092 / 3.957 / 4.251 / 4.285 / 4.176 / 4.123 → **4.15** |

나눠 본 첫 라운드(각 3회): 1+2 없이 3·4만 → SDDM 차이 없음(그때는 NM 경로가 더 김), 2까지 → −0.10 s, 1까지 → −0.24 s.
VM 기본(eglinfo가 경로에 있음)에서는 SDDM이 render-detect를 기다리므로 차이가 작게 보입니다. 실제 PC에서의 크기는
NetworkManager·hostnamed 기동 시간과 RAM 크기(zram)에 따라 다릅니다(재지 않음).

넣지 않은 것: `systemd-user-sessions`의 `After=network.target`을 없애는 것(유닛 전체를 `/etc`에 복사해야 하고, 자동 로그인은
`pam_nologin`이 `/run/nologin`을 보므로 그 전에 로그인하면 실패). `delay-render-detect`의 VM용 결과 캐시(같은 PCI ID에서 VM
설정의 3D만 바뀌는 경우를 구분할 수 없음). Plasma 환경 스크립트 5개(합 약 4 ms, 셸 쪽 파일).

첫 부팅: `delay-firstboot`의 첫 부팅 부분(로그인 화면 앞)이 Flathub를 `flatpak remote-add … https://dl.flathub.org/…`로
더했습니다. 이 명령은 `.flatpakrepo` 파일부터 내려받는데, flatpak 패키지가 같은 원격을 이미 정적 원격
(`/usr/share/flatpak/remotes.d/flathub.flatpakrepo`)으로 가져옵니다(area-d D12에서 확인). 그래서 그 파일이 없을 때만
내려받게 했습니다: 첫 로그인 화면과 라이브 매체의 매 시작이 네트워크(오프라인이면 실패까지의 시간)를 기다리지 않습니다.
새 설치(B)의 첫 부팅: `delay-firstboot` 324 ms(`flatpak config` 2회 포함), `flatpak remotes`에 flathub 있음. 같은 조건의 A 첫
부팅은 재지 못했습니다(그 설치의 저널이 회전됨). `lspci` 대신 sysfs는 첫 부팅 한 번이라 그대로 두었습니다.

### 14.4 복구 환경

복구 파티션의 이미지로 직접 부팅하며 잼(`delay-recovery-ctl reboot` → 메뉴가 뜨면 시각을 복구 파티션에 쓰고 다시 시작하는
시험용 유닛을 각 변형 이미지에 넣음; A2는 같은 xz 옵션으로 다시 묶은 원본). `systemd-analyze`로 본 원인: `ldconfig.service`
1.5 s(archiso 오버레이에서는 `ConditionNeedsUpdate`가 늘 참; 캐시는 이미지에 이미 있음), `systemd-tmpfiles-setup-dev-early`
2.4 s와 `dev-loop0` 3.0 s(xz로 묶인 이미지에서 처음 읽는 파일들), `systemd-nsresourced` 2.2 s, `systemd-homed`.

| 이미지 | 커널 → 복구 메뉴 (ms) | 크기 |
|---|---|---|
| A2: xz + BCJ (지금) | 7469 / 7578 / 7514 / 7573 / 7604 → **7573** | 333 MB |
| M: + 유닛 마스크 | 4310 / 4166 / 4301 → **4301** | 333 MB |
| Z: + zstd -19 (채택) | 3366 / 3283 / 3341 → **3341** | 347 MB (+4 %) |

바꾼 것: `recovery/build-recovery.sh`에서 `ldconfig.service`, `systemd-homed(-activate)`, `systemd-userdbd`(서비스·소켓),
`systemd-nsresourced`(서비스·소켓)를 마스크(메인 이미지는 ldconfig를 이미 마스크함), `recovery/profile/profiledef.sh`를
`-comp zstd -Xcompression-level 19 -b 1M`로. 복구 도구(pacman, grub-install, mkinitcpio, sysfiles)도 모두 이 이미지에서
읽히므로 메뉴 뒤의 작업에도 같은 방향입니다(따로 재지 않음). **ISO 빌드가 있어야 PC에 도달**합니다(이 라운드는 빌드 없음;
VM에서는 같은 내용으로 다시 묶은 이미지로 확인, 메뉴까지 뜨는 것만 확인).

재고 바꾸지 않은 것: 시작 복구(`delay-deploy boot`)의 대부분은 initramfs 4개 다시 만들기(설치와 같은 20 s)이고, 복구는
모두 다시 만드는 것이 맞아 그대로 두었습니다. 시스템 파일 검사는 이미 병렬(`pacman -Qkk`, 100개씩, CPU 수만큼)이며
파일마다 sha256이라 디스크 읽기에 묶입니다.

### 14.5 유휴

로그인 후 60–90 s, 스냅숏에 프로세스를 만들지 않는 측정(ananicy-cpp가 새 프로세스마다 깨어나므로 측정 자체가 값을 바꿈):
전체 166 문맥 전환/s, 0.10 % CPU. 상위는 vmtoolsd(VM 전용), powerdevil, ananicy-cpp(10 /s, 업스트림), rcu/kworker.
DelayOS 쪽 상주 프로세스는 `delay-greeter-watch` 하나였습니다.

**`delay-greeter-watch`**: 세션이 떠 있는 동안(거의 언제나)은 5 s마다 깨는 대신 logind의 `SessionRemoved` 신호를 기다립니다
(`busctl monitor`, 버스가 그 신호만 넘겨줌; 감시를 시작한 뒤 처음 보므로 놓치는 신호가 없음). 로그인 화면 상태는 예전처럼
5 s 확인(그리터 하나가 죽어도 세션이 남을 수 있어 신호만 믿지 않음), busctl이 없거나 끝나면 예전 방식. 결과: 90 s 동안
스크립트 0회, busctl 0회 깨어남(전: 5 s마다), busctl PSS 1.0 MB. 세션을 통째로 끝내기(`loginctl terminate-session`) → 12 s
뒤 SDDM 다시 시작, 자동 로그인 세션이 다시 뜸(D-15의 재시험과 같은 결과).

### 14.6 로그인 경로의 도우미

**로그인마다 도는 것 전부**(DelayOS가 싣는 자동 시작 항목, Plasma 환경 스크립트, 사용자 systemd 단위)의 비용을 s2sys에서 따로
쟀습니다. 아래 표의 ms는 `bash -c`로 띄운 벽시계 시간이라 빈 `bash -c :`의 0.9 ms(프로세스 시작, 이보다 더 줄일 수 없는 바닥)가
모두에 들어 있습니다. A/B는 번갈아 40회씩 2번 돌린 중앙값(두 번 모두 같은 값 ±0.2 ms). 상태는 "할 일이 없는" 일반적인 로그인:
Windows 없음, Proton 설치됨, 환영 마법사 끝, 일반 모드, 스냅숏 부팅 아님.

| 항목 | 전 (A) | 후 (B) | 바꾼 것 |
|---|---|---|---|
| `org.delayos.WinBootSync` (`delay-winboot --session-start`; 17라운드에서 제거) | 25.4–26.5 ms (첫 회 0.8 s) | 2.6–2.7 ms | 셸 게이트 `delay-winboot-session` |
| `org.delayos.SteamCompat` (`delay-steam-compat`, Proton 있음) | 22.8 ms | 2.0 ms | 셸 게이트 `delay-steam-compat-session` + 스탬프 |
| `org.delayos.PerfMode` (`delay-perfmode login`, 일반 모드) | 5.7–6.1 ms | 1.9–2.0 ms | 스크립트 맨 앞에서 끝냄 |
| `org.delayos.Welcome` (`delay-welcome --autostart`, 마법사 끝) | 7.2–7.7 ms | 1.7–1.9 ms | 셸 게이트 `delay-welcome-session` |
| 사용자 생성기 `delayos-oomd-generator` (사용자 매니저 시작마다) | 3.6–3.7 ms | 1.9–2.0 ms | `cat`/`mkdir`/heredoc 대신 내장 명령 |
| 환경 `delay-render.sh` | 1.9 ms | 0.9–1.0 ms | `$(cat …)` 대신 `read` |
| `org.delayos.AutoInstall` | 0.96 ms | (그대로) | 앞 라운드에서 셸화 |
| `org.delayos.SnapshotBoot` | 0.96 ms | (그대로) | |
| `org.delayos.WinSetupNotify` | 0.93 ms | (그대로) | 파일 하나 확인 |
| 환경 `delay-hwtier.sh`, `delay-aurorae-gtk.sh` | 0.98 ms | (그대로) | 내장 명령뿐 |
| 환경 `delay-desktop-menu.sh` | 1.8 ms | (그대로) | 파일 시간 비교 2번(앞 라운드) |
| 환경 `delay-windowkeys.sh` | 1.7 ms | (그대로) | `grep` 1회, 0.8 ms라 `$(<파일)` 같은 bash 전용 문법의 위험을 질 만큼 아님 |
| 사용자 단위 `delay-steam-nocompress.path`/`.service` | 로그인 때 `delay-steam-compat`가 `systemctl --user`로 시작(위 22.8 ms 안) | 사용자 매니저가 `default.target`에서 끌어옴, 유휴(inotify) | 아래 |

게이트의 순비용(바닥 0.9 ms를 뺀 값)은 0.8–1.8 ms. 0이 아닌 이유는 게이트 자신이 bash 프로세스이기 때문이고(AutoInstall과
같은 바닥), winboot는 거기에 펌웨어 변수 1개 읽기(VM에서 0.4 ms)가 더해집니다.

**Windows 전환 (`delay-winboot-session`; 17라운드에서 기능 제거, 기록으로 남김)**: Python은 아래 중 하나일 때만 뜸. (1) 전환이 걸려 있음(`/var/lib/delayos/winboot/armed`:
일어나지 않은 전환이 다음 재부팅에서 터지지 않게 `disarm`해야 함), (2) 사용자에게 `delayos-wingame-*.desktop` 시작 메뉴 항목이
있음(갱신하거나, Windows가 없어졌으면 지움), (3) UEFI 부팅 목록(`Boot####` 이름들과 `BootOrder`)이 Windows가 없다고 확인된
마지막 때와 다름(Windows 설치는 항목을 더하고 `BootOrder`를 바꿈), 또는 Windows가 있음(게임 목록을 로그인마다 갱신, 예전과
같음), (4) UEFI가 아님(Python 쪽이 udev로 NTFS를 봄). 라이브 매체는 (1)(2)가 없으면 바로 끝. "Windows가 없다"는
`delay-winboot --session-start`가 종료 코드 10으로 알리고(`windows_hint()`가 거짓이고 메뉴 정리까지 끝난 뒤), 게이트가 그때의
목록을 `~/.cache/delayos/winboot-nowindows.stamp`에 적음. 목록 안의 `Windows Boot Manager` 글자는 셸에서 찾지 않음: efivar는
`read()`마다 펌웨어를 부르므로 bash의 NUL 구분 읽기(`read -d ''`, 바이트 단위)로는 첫 시도가 9 s 걸렸고, "목록이 바뀌었나"만 보면
변수 1개(`BootOrder`)와 이름 목록(읽기 없음)이면 충분.

**Steam 기본값 (`delay-steam-compat-session`)**: `delay-steam-compat`(Python)는 `~/.cache/delayos/steam-compat.stamp`가 아래보다
새로울 때만 건너뜀. 스탬프는 데스크톱 언어(`LC_ALL|LC_MESSAGES|LANG`)와 "Proton 폴더 있음/첫 Steam 시작 준비 필요" 두 가지를
적고, 실행이 끝나 종료 코드 0일 때만 쓰임(Steam이 떠 있어 3이거나 쓰기 실패 1이면 다음 로그인에 다시 시도).
다음 중 하나라도 스탬프보다 새로우면 다시 실행: `/var/lib/pacman/local`(패키지 설치/업데이트/제거: Proton, Steam; 실제
`pacman -S`로 mtime이 바뀌는 것 확인), `/usr/share/steam/compatibilitytools.d`, `~/.local/share/Steam/compatibilitytools.d`
(ProtonUp-Qt가 도구를 더함), Steam의 `config.vdf`(Steam은 끝날 때마다 다시 씀: 기본값이 빠졌을 수 있음). Proton 폴더도 없고
`~/.steam/registry.vdf`를 미리 써 줄 일도 없으면 예전처럼 바로 끝. 이 일이 하던 `delay-steam-nocompress.path` 시작은 이제
`usr/lib/systemd/user/default.target.d/10-delay-steam-nocompress.conf`(`Wants=`)가 맡고, 단위에는 Steam이 설치된
경우에만 시작하는 조건을 붙임(사용자 매니저를 다시 시작해 `active`로 끌려오는 것, `libraryfolders.vdf` 변경에 서비스가 도는 것 확인).
`delay-steam-nocompress.service`를 로그인마다 한 번 돌리던 것은 스탬프가 새로울 때(위 조건) 한 번만으로 줄었고, 라이브러리를 더하면 `.path`가
즉시 돌림.

**PerfMode**: `delay-perfmode login`은 스크립트 맨 앞에서 모드 파일(내 파일 → `/etc/delay/mode.conf`)을 `mode_of()`와 같은 규칙으로
bash 내장 명령만 써서 읽고, 모드가 일반이고 절전이 남긴 전원 프로필 파일이 없으면 끝냄(`sed`·`tail`·긴 스크립트 해석이 6 → 2 ms).
옛 `saved_mode()`와 13가지 경우(없음, 일반, 게이밍, 주석 뒤 절전, 맨 단어, 엉터리 값, 둘 다 있음, 시스템 기본값만, 빈 값, 마지막
줄이 이김, 전원 파일 있음)를 대조해 결정이 모두 같음. 일반이 아니면 예전 경로 그대로.

**Welcome**: 사용자 `~/.config/delayosrc`의 `[Welcome]`에 `Done=true`가 있으면 끝(KConfig 겹침에서 첫 파일이므로 Python의
답과 같음), 없으면(처음 로그인, 시스템 기본값만 있음, 라이브) `delay-welcome --autostart`로 넘김.

**확인한 것**(s2sys, 사용자 `test`, Windows 항목은 `efibootmgr`로 만든 가짜 "Windows Boot Manager"): 첫 실행은 Python이 돌고 스탬프를
쓴 뒤 다음부터 Python 없음; 가짜 Windows 항목을 더하면 목록이 달라져 Python이 돌고(`windows_hint()` 참), 항목을 지우면
한 번 더 돌고 다시 건너뜀; `armed`가 있으면 항상 Python(root로 실행해 `disarm`되고 게임 목록 캐시가 생기는 것까지 확인; 사용자
세션이 없는 VM에서는 `pkexec`가 사용자로는 안 되므로 root로); 낡은 시작 메뉴 항목은 Python이 지움. Steam: 새 사용자(config·
registry 없음)에서 `proton-delayos`가 `"0"`에 쓰이고 `registry.vdf`는 `koreana`, `steam_dev.cfg` 생성; Steam이 `"0"` 없이 `config.vdf`를
다시 쓰면 다음 로그인에 복구; 사용자 자신의 기본값(`GE-Proton9-1`)은 유지; Steam이 실행 중이면 쓰지 않고 스탬프도 없음(종료 코드 3),
끝난 뒤 쓰임; ProtonUp-Qt가 도구 폴더를 더하면 다시 실행. 이 VM의 Steam은 시험용 껍데기(`/usr/bin/steam` 41바이트)라 실제 Steam
창은 열지 않았습니다.

앞 라운드: `org.delayos.AutoInstall.desktop`은 셸이 `/proc/cmdline`을 읽어 `delay.autoinstall=1`일 때만 Python을 띄움(19 → 1.2 ms),
`org.delayos.SnapshotBoot.desktop`은 `grep` 대신 `case`(2.2 → 1.2 ms).
18라운드: DelayOS 항목 8개(디스플레이 기본값, 성능 모드, Steam 기본값, VM 화면 맞춤, 시작하기, 스냅샷 안내, Windows 설치 안내, 자동 설치)를 `org.delayos.Session.desktop` → `/usr/lib/delayos/delay-session-start` 하나로 합쳤습니다. 작업 관리자의 시작 앱에는 DelayOS 한 줄만 보이고, 로그인할 때 systemd 사용자 유닛도 8개가 아니라 1개만 시작합니다. 작업마다 셸 검사는 그대로이고 서로 기다리지 않고 함께 실행됩니다.

### 14.7 Minimal ↔ Full (`delay-edition`)

목록의 패키지마다 `pacman -Qq`(로컬 DB 전체를 읽음, 40 ms)와, "추천 구성 다시 설치"에서는 `pacman -Si`(모든 동기화 DB를 읽음,
170 ms)를 따로 불렀습니다. 바꾼 것: 설치 여부는 목록 전체를 `pacman -T` 한 번(provides까지 `pacman -Qq`와 같은 답; `-T`가
실패하면 예전처럼 하나씩), 저장소 여부는 `pacman -Slq` 한 번(`-Si`는 provides를 보지 않으므로 같은 답), Minimal 적용에서
`screen`이 이미 계산한 전체 목록의 `-Rs --print` 결과를 다시 계산하지 않음. 확인: `check` 출력 바이트 단위 동일, 섞인 목록
(설치됨, provides로만 있는 `sh`, 저장소에만 있는 것, 없는 이름, AUR)에서 restore의 분류 동일.

| | 전 | 후 |
|---|---|---|
| `delay-edition check` (Minimal 설치 때의 검사와 같은 일) | 1141 / 1157 / 1170 ms | 351 / 367 / 353 ms |
| restore의 분류, 이름 6개 | 559–572 ms | 304–351 ms |
| restore의 분류, 이름 180개 | 33 352 ms | 347 ms |

### 14.8 업데이트 훅 (재기만 함)

DelayOS 훅은 모두 좁은 트리거(패키지 이름 또는 경로)라 관계없는 트랜잭션에서는 돌지 않습니다. 돌 때의 비용(3회, ms):
`delay-cache-build` 700–910(앱/셸 업데이트 때만), `delay-grub-ko setup --migrate` 7(메뉴가 예전 것일 때만 grub-mkconfig,
첫 회 1533), `delay-winsetup sb-kernel` 63–98(커널 업데이트 때만), `delay-wine-fonts` 7, plymouth 테마 7, 나머지 1–2.
참고: `grub-mkconfig` 790–820, `systemctl daemon-reload` 250, snapper 스냅숏 생성+삭제 31–76. 바꿀 것 없음.

### 14.9 확인하지 못한 것 / 실기기에서

- 복구 이미지 변경(zstd, 마스크)은 ISO 빌드가 있어야 PC에 들어갑니다. VM에서는 같은 내용으로 다시 묶은 이미지로 메뉴가
  뜨는 것까지만 확인했고, 메뉴의 각 기능(시작 복구, 시스템 파일 검사, 초기화)을 새 이미지로 돌려 보지는 않았습니다.
- 부팅 수치는 실제 GPU 경로를 흉내 낸 VM 값입니다. 실제 PC의 NetworkManager·hostnamed 기동 시간, 큰 RAM의 zram swapon 시간은
  재지 않았습니다.
- 설치의 이득은 온라인 설치에서만이며, 크기는 그날 저장소의 업데이트(커널·펌웨어가 있는지)와 Proton 내려받기 속도에 따라
  달라집니다. Minimal 오프라인 설치(136 s)는 다시 재지 않았습니다(`delay-edition`의 검사 시간만, 14.7).
- 로그인 도우미(14.6): winboot·steam-compat·perfmode·welcome·생성기는 해결됨(셸 게이트). 남은 것은 실기기에서만: Windows가
  실제로 있는 PC(UEFI 항목을 읽는 시간, 로그인마다 도는 Python 쪽), 실제 펌웨어에서의 `BootOrder` 읽기 시간(VM 0.4 ms; VM
  NVRAM은 가끔 약 1 s 멈춤: A·B 둘 다 최대값에서 보임), 실제 Steam 클라이언트가 `config.vdf`를 다시 쓴 뒤의 복구.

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

## 라운드 15 (2026-12-04)

docs/reports/round15-system.md, round15-iso.md, round15-apps.md, round15-kernel.md.

- 1장의 "다음 커널 빌드 때" 후보 중 `ACPI_DEBUG`, `X86_BOOTPARAM_MEMORY_CORRUPTION_CHECK`, `DEBUG_SHIRQ`, `PM_DEBUG`는 7.3.7-1에서 꺼졌습니다. 모듈 6397 → 5976개.
- zram 크기 상한 16 GiB(관리 표가 4 KiB마다 16바이트를 미리 잡음: 32 GB PC에서 약 70 MB, 64 GB에서 약 200 MB 절약).
- delay-eac-facts는 부팅 1분 뒤 타이머로(로그인 중 Python 약 1초 제거). delay-dmiinfo는 DMI 표가 같으면 캐시를 씀(19~25 ms → 3.9 ms). delay-render-detect 대기 44 → 18 ms. delay-snapshot post-boot는 평소 부팅에서 바로 끝남. 첫 부팅 flatpak 설정은 백그라운드.
- 설치기는 디스크에 쓰지 않을 라이브 initramfs·memtest를 더 이상 복사하지 않습니다.
- ISO: 라이브 이미지 xz+BCJ, 라이브 initramfs에서 kms·PXE 훅 제거, Python 테스트·API 문서 제외, 복구 환경에서 쓸 수 없는 모듈 제거(round15-iso.md).
  ISO 5,167,906,816 → **4,913,561,600 바이트**(−254 MB, −4.9 %), 복구 환경 383 → 255 MB.
- 설치 확인(VMware, "DelayOS 설치" 더블클릭 → 디스크 지우기 → 재부팅): 설치 약 7분, 실패한 유닛 0,
  부팅 5.0 s(커널 1.07 + initrd 0.64 + 사용자 공간 3.29), scx_lavd·BBRv3 동작, ananicy 규칙 이름 중복 0,
  게이밍 모드 켜기 0.09 s, 끄면 scx_lavd 복원, 설정·앱 지원(EAC) 페이지 정상. journal 오류는 VM 전용 vmwgfx
  `vmw_kms_fb_create -22`뿐(bughunt D25와 같음).
## 라운드 20~21 선택 스위치 (2026-12-11)

모두 기본은 꺼짐입니다. 켜기: `sudo touch /etc/delayos/<이름>`, 끄기: `sudo rm /etc/delayos/<이름>`. (재부팅)은 재부팅 뒤, (grub)은 `sudo grub-mkconfig -o /boot/grub/grub.cfg` 후 재부팅, (initramfs)는 `sudo mkinitcpio -P` 후 재부팅해야 적용됩니다. 아직 실제 PC에서 측정하지 않았습니다.

| 스위치 | 하는 일 | 대가 |
|---|---|---|
| `game-cpu-topology` | Wine에 게임이 쓰는 CCD·P코어 스레드만 알림 | 16스레드 넘게 쓰는 게임은 손해일 수 있음 |
| `nv-desktop-clock` | 데스크톱에서 NVIDIA 그래픽 클럭 하한을 최대의 1/3로 (파일에 `mem`이 있으면 메모리 클럭도 고정) | 대기 전력 15~40W |
| `usb-no-lpm` | 마우스·키보드 USB 2 링크 절전 끄기 (다시 꽂기) | 전력 조금 더 |
| `nowbt` | SSD 쓰기 조절 끄기 (재부팅) | 쓰기가 몰릴 때 읽기가 기다릴 수 있음 |
| `mthp` | 16/64KiB 대형 페이지 (재부팅) | 메모리 조금 더 |
| `min-free` | 할당이 몰릴 때를 위한 여유 메모리 늘리기 (재부팅) | RAM의 0.4% |
| `smt-off` | 8코어 이상에서 SMT 끄기 (재부팅) | 멀티스레드 속도 최대 30% 감소 |
| `cpuidle-no-deep` | 데스크톱에서 10µs보다 느린 절전 상태 끄기 (재부팅) | 대기 전력·발열 증가 |
| `cpu-performance` | 전원 연결 시 최고 성능 전원 프로필 | 대기 전력 5~20W |
| `vk-icd-trim` | 없는 그래픽카드의 Vulkan 드라이버를 불러오지 않음 (다시 로그인) | 고정된 PC에서는 없음 |
| `steam-cef-flags` | Steam을 `-cef-disable-gpu-compositing`으로 실행 (다시 로그인) | Steam 화면을 CPU가 그림 |
| `engine-delay-game` | Delay 엔진으로 연 프로그램에 delay-game 게임 설정 적용 | 런처도 전원 모드를 바꿈 |
| `game-malloc` | 게임의 glibc 메모리 할당 기준값 키우기 | 게임마다 최대 256MiB 더 |
| `aur-native` | AUR 빌드에 `-march=native` | 디스크를 다른 CPU로 옮기면 그 패키지가 멈춤 |
| `no-5level`, `rcu-expedited`, `iommu-passthrough`, `kfence-off` | 커널 옵션 (grub) | 커널 설명 참고 |
| `grub-console` | GRUB 텍스트 모드, 글꼴 안 불러옴 (grub) | 메뉴가 일반 텍스트 |
| `initramfs-no-vconsole` | 암호화 없는 루트에서 initramfs 키맵·글꼴 생략 (initramfs) | 비상 셸은 미국 키맵 |

gaming.conf 키: `fps_cap=auto`(VRR에서 주사율 바로 아래로 제한), `steam_overlay=0`, `steam_fossilize=0`, `dgpu=0`.
