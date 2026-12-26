# System-Wide Gaming Optimization (2026-11-30)

This is the result of re-auditing every component that can be touched on the Linux side (kernel, boot, services, memory, storage, CPU scheduler, GPU, Wine/Proton,
network, audio, package builds, DelayOS helpers) from a gaming standpoint. Items already measured and applied in earlier rounds
(`reports/optimize-rounds.md` (internal, not in the repository), `reports/optimize-system.md` (internal, not in the repository),
[latency.md](latency.md), [hw-tier.md](hw-tier.md)) were not redone, only verified.

Rules (same as the earlier rounds):

- Security is not traded for speed: no `mitigations=off`, Secure Boot and LSM stay as they are.
- The 9950X3D's boost is not cut: no `idle=poll`, no C-state limits.
- Only changes whose gain is outside the noise are kept. Anything that could not be measured or gave no gain is listed under "Not added", with the reason.

## Test Environment

- VM `sysopt`: VMware Workstation, EFI, 4 vCPU, 4 GB, 3D off (llvmpipe: graphics load becomes CPU load as-is), virtual SATA
  disk, kernel `linux-delayos 7.3.6-3`. System configuration files were set to those from the commit before this round (HEAD) and the tier was
  pinned to `TIER=high` (scx_lavd loaded, same path as a gaming PC). Auto-login (for measurement, not in the image).
- Three other VMs on the host (9950X3D) (a shell test, a Windows install test, and one more computer) ran at the same time. As a result, single
  values fluctuate widely, and every comparison is the median of A/B runs taken alternately in the same time window (A = before this round, B = after this round).
- Measurement scripts (not distributed): boot points are systemd monotonic timestamps (`sddm.service` start, user
  `plasma-plasmashell.service` active); idle is `/proc/stat` and `perf stat -e sched:sched_wakeup` for 30 seconds starting 2 minutes after login;
  `cyclictest` (SCHED_FIFO 90 and SCHED_OTHER, 1 ms, 4 threads, 20 seconds, under `stress-ng --cpu 8` load), `hackbench -g 8 -l 2000`
  median of 5 runs, `glmark2-wayland --off-screen` (llvmpipe, CPU-bound rendering like a game), and `fio` (buffered sequential / 4k random reads,
  cache dropped).

## Summary of Results

The system was already close to the measurement limit thanks to the earlier rounds. This round kept three changes:

1. **Background jobs stop as soon as a game starts**, the list of stopped jobs is expanded (fstrim, snapshots, updatedb, etc.), and they stay stopped
   until the game ends even if the button is turned off (Chapter 3).
2. **AUR builds**: debug packages off, zstd 10. Compile build 35 → 21 s, large package 60 → 4 s (Chapter 11).
3. **Removed false corruption reports from the system file check right after installation** (memtest86+, see "Additional fixes" below).

Everything else was left as is, with reasons and measurements recorded. The kernel was not rebuilt (Chapter 1).

Full regression check, values measured in the same VM by rebooting in the order A B A B A B with A (before) / B (after) (median of 3 runs, range in parentheses):

| Metric | Before | After |
|---|---|---|
| Kernel → end of user space (excluding firmware) | 5.51 s (5.16–5.64) | 5.30 s (5.22–5.59) |
| Kernel → SDDM | 5.79 s (4.92–5.81) | 5.44 s (5.10–5.57) |
| Kernel → desktop (plasmashell) | 7.53 s (6.50–7.72) | 7.26 s (7.02–7.34) |
| Login → desktop | 1.74 s (1.59–1.91) | 1.82 s (1.77–1.91) |
| Idle CPU (30 s) | 0.11 % (0.10–0.15) | 0.12 % (0.12–0.12) |
| Idle wakeups (`sched_wakeup`/s) | 77 (74–83) | 77 (77–82) |
| Idle context switches / interrupts (/s) | 178 / 552 | 171 / 655 |
| Idle memory use | 1160 MB | 1146 MB |
| cyclictest SCHED_FIFO p99, idle | 610 µs | 683 µs |
| cyclictest SCHED_FIFO p99, 8-CPU load | 17.9 ms | 16.6 ms |
| cyclictest SCHED_OTHER p99, load | 17.9 ms | 18.7 ms |
| hackbench 8 groups × 2000 (median of 5 runs) | 4.88 s | 4.31 s |
| glmark2 llvmpipe (game-like CPU load) | 2561 | 2540 |

All are within run-to-run variation (this round's changes are not on the boot, idle, or scheduling paths). The latency values inside the VM (p99 of hundreds of µs to tens of ms) are
dominated by how long the host pauses the vCPU (same as latency.md).

## 1. Kernel Configuration (`kernel/linux-delayos/config`, PKGBUILD)

The full `.config` (12,863 lines) was reviewed from a gaming perspective. **Nothing was changed, and the kernel was not rebuilt.** The remaining candidates all have
runtime costs below the measurement limit, so they do not justify a new kernel package (about 1 hour to build, hundreds of MB for a user update).

| Item | State | Verdict |
|---|---|---|
| HZ | 1000 | Keep. Most favorable for game frame limiters and sleep precision |
| Preemption | `PREEMPT` full + `PREEMPT_DYNAMIC`, not lazy | Keep (latency.md) |
| Tick | `NO_HZ_FULL` (+ `NO_HZ_FULL_NODEF`: off unless `nohz_full=` is given), `CONTEXT_TRACKING_USER` | Keep. Without `nohz_full=`, user context tracking is disabled via a static key and costs nothing |
| RCU | `PREEMPT_RCU`, `RCU_BOOST`, `RCU_NOCB_CPU` (off by default), `RCU_LAZY` + off by default | Keep |
| Scheduler | BORE 7.0.0 + `SCHED_CLASS_EXT` (scx_lavd), `SCHED_AUTOGROUP`, `SCHED_CORE`, `UCLAMP` | Keep |
| THP / MGLRU | `TRANSPARENT_HUGEPAGE_ALWAYS`, `LRU_GEN_ENABLED` | Keep (measured in round 6) |
| futex / ntsync | `FUTEX` + futex2 (`futex_waitv`), `NTSYNC=m` (loaded at boot) | Keep |
| BPF | `BPF_JIT_ALWAYS_ON`, `BPF_LSM`, BTF | Keep (required for sched-ext) |
| Debug options with high runtime cost | `LOCKDEP`/`PROVE_LOCKING`, `KASAN`, `KCSAN`, `UBSAN`, `SLUB_DEBUG_ON`, `DEBUG_PREEMPT`, `PAGE_TABLE_CHECK`, `DEBUG_PAGEALLOC`: all off | Verified |
| Debug features that are enabled but idle | ftrace (`DYNAMIC_FTRACE`: call sites are patched to nop), tracers (tracepoints, only when enabled), `SCHEDSTATS` (static key, off by default), `SLUB_DEBUG` (off without `slub_debug=`), `DYNAMIC_DEBUG` (static key), `PAGE_POISONING` (only when `page_poison=1`) | Keep: no cost while idle, used by perf, bpftrace, and `delay-latency-test` |
| KFENCE | 100 ms sampling | Keep: cost under 1 % (upstream measurement), catches memory errors on real PCs |
| `INIT_ON_ALLOC_DEFAULT_ON` | On | Keep (security: new pages from the page allocator are zeroed) |
| Security mitigations | all `MITIGATION_*`, `mitigations=auto` | Keep (rule) |
| Module compression | zstd, all | Keep: decompressed once at load |
| Build: LTO | clang full LTO since 7.3.7-2 (was ThinLTO) | Changed in round 17 after measuring it ourselves: against the same kernel with ThinLTO, three alternating boots each, syscall cost -12 % (218-224 ns vs 250-252 ns) and hackbench time -14 %. Build time about +20 % (879 s vs 744 s for the trimmed test kernel) |
| Build: optimization | `-O3` (`KCFLAGS`), `-Copt-level=3` (Rust) | Keep |
| Build: CPU level | ISO kernel `generic_v1`, repository `-v3`/`-v4`/`-znver4` | Keep (compatibility.md) |
| Build: AutoFDO / Propeller | `_autofdo`, `_propeller` (optional), real-PC profile via `delay-kprofile` | Keep: the VM profile is within noise (hackbench 3–4 %). A real 9950X3D profile is needed (waiting for the user to run it) |
| initramfs | systemd hook, zstd, 16.5 MiB (round 13) | Keep |

Candidates not added (no measurable gain worth a rebuild): `ACPI_DEBUG=n` (ACPICA debug output checks; only when AML runs, Arch also enables it),
`X86_BOOTPARAM_MEMORY_CORRUPTION_CHECK=n` (checks the lowest 64 KB every 60 seconds), `DEBUG_SHIRQ=n` (only on IRQ register/free),
`PM_DEBUG=n` (no runtime path), `SCHED_STACK_END_CHECK=n` (one comparison per schedule; stack overflow detection, so on the security side).
They can be added together the next time the kernel is rebuilt for another reason.

## 2. Boot

| Item | State | Verdict |
|---|---|---|
| Power → desktop path | After rounds 2, 3, 10, and 13, DelayOS has no wait longer than 0.1 s (optimize-rounds.md) | Re-verified: same |
| `delay-render-detect` | Decides immediately on a real GPU (amdgpu/i915/xe/nvidia/nouveau). Only on VMware/virtio does it ask via `eglinfo` (1.06 s in this VM) | Keep: does not apply to real PCs |
| `delay-hwtier` | 7 ms (VM), reads sysfs without spawning processes | Keep |
| `delay-eac-facts` | 1.0 s during boot, `Nice=10`, idle I/O | Keep. On a 2-core PC it shares CPU with SDDM startup: not measurable (within noise on 4 vCPUs) |
| GRUB | Hidden menu, 1 s (needed to open the recovery menu, recovery.md) | Keep |
| Plymouth | `plymouth-quit-wait` is only an indicator that it is waiting for SDDM, not a cost | Keep |
| fstab | `noatime,compress=zstd:1,space_cache=v2,discard=async,commit=120`, subvolumes are mounted by initramfs | Keep |

The boot points are in the summary table below (this round's changes are not on the boot path: for regression checking).

## 3. Services and Background Jobs

**Change 1: background jobs also stop when a game starts** (`usr/local/bin/delay-gamemode-root`).
Previously only the top-bar "Gaming" (게이밍) button stopped the timers and irqbalance, and games started with `delay-game`/`gamemoderun` (the GameMode hook)
received only the hardware boost. Also, turning the button off restarted them even while the game was still running. Now, whichever of the two
turns on first stops them, and whichever ends last restarts them. The list was also widened (units that are not installed are skipped):

| Unit | What happens if it runs during a game |
|---|---|
| `fstrim.timer` | TRIM on all SSDs (weekly): I/O burst, and on some drives reads stall during TRIM |
| `delay-snapshot-daily.timer`, `snapper-timeline/cleanup.timer` | btrfs snapshot creation/deletion: commits and btrfs-cleaner |
| `updatedb.timer`, `plocate-updatedb.timer` | Walks the entire file system |
| `man-db.timer`, `pkgfile-update.timer`, `logrotate.timer`, `shadow.timer`, `paccache.timer` | Daily/weekly housekeeping |
| `archlinux-keyring-wkd-sync.timer` | Network + gpg |
| `packagekit`, `fwupd`, `irqbalance` | Same as before |

`delay-boot-ok.timer` (the boot success counter for the recovery menu) and `systemd-tmpfiles-clean.timer` (lightweight, and being a monotonic timer it
runs immediately when restarted) are left alone. `Persistent=` timers catch up once after the game ends on runs missed while they were stopped (restarting
alone does not trigger a run, confirmed with the VM journal).

Verified in the same order in the VM (`gmtest`: game hook → button → button off → game ends), state of the 6 units enabled in this VM (fstrim, shadow,
keyring refresh, daily snapshot, snapper-cleanup timer, irqbalance):

| Moment | Before (HEAD) | After |
|---|---|---|
| GameMode game starts (without the button) | all 6 running | all 6 stopped |
| Game ends | unchanged | all 6 restarted |
| Button on + game | only snapper-cleanup and irqbalance stopped (the others were not in the list) | all 6 stopped |
| Button off, game continues | all restarted (during a game) | stay stopped (a `paused:` line in `status`) |
| Game-start hook time (asynchronous, the game does not wait, median of 15 runs × 3 boots) | 14.3 ms | 15.7 ms (two more systemctl calls) |
| Game-end hook time | 9.5 ms | 10.2 ms |

**Tried and removed: lowest priority for maintenance jobs** (a drop-in of
`Nice=19` + `CPUSchedulingPolicy=idle` + `IOSchedulingClass=idle` for fstrim, keyring refresh, and snapper-timeline). Next to a game-like load (glmark2, llvmpipe),
the same background job (`stress-ng --cpu 4 --hdd 1`) was run alternately at default priority and at this priority (score, higher is better):

| Scheduler | Alone | Background job at default priority | Background job at idle priority |
|---|---|---|---|
| scx_lavd (default, 3 runs) | 752 / 762 / 766 | 397 / 382 / 414 | 404 / 413 / 376 |
| BORE (potato tier, 2 runs) | 751 / 759 | 215 / 263 | 165 / 124 |

scx_lavd barely honors nice/SCHED_IDLE (it chooses by latency sensitivity), and on BORE it was actually worse. With no gain, it was
not added. Background jobs during a game are blocked by the timer stop above. (Side note: under the same load, lavd preserves the game-side
score 1.7 times better than BORE. Same conclusion as round 1.)

Verified only:

| Item | State |
|---|---|
| Enabled system units | sddm, NetworkManager (+dispatcher), bluetooth (starts only when an adapter is present), irqbalance, ananicy-cpp, power-profiles-daemon, systemd-oomd, scx_loader, rtkit, thermald (works on Intel only), delay-firstboot/eac-facts/snapshot-boot/boot-ok, VM tools (conditional). Socket/path activation: cups, avahi, ModemManager, userdbd, grub-btrfsd, flatpak cleanup (earlier rounds) |
| Login programs that wait for first use | kclockd (only once an alarm or timer was set), kdeconnectd (round 18: only once a phone was paired; the KDE Connect app starts it on demand), file indexing off (baloofilerc) |
| Firefox defaults (round 18) | `browser.sessionstore.interval` 60 s (default 15 s: a quarter of the profile writes and idle wake-ups), `browser.tabs.unloadOnLowMemory` on (2-4 GB PCs unload background tabs before the OOM killer acts); `/usr/lib/firefox/browser/defaults/preferences/delayos.js`, user values win. profile-sync-daemon was not added: it holds the profile in RAM (bad for 2 GB) and loses up to an hour on a crash |
| Timers | The table above + delay-boot-ok, systemd-tmpfiles-clean. man-db/plocate are not in the default install |
| journald | 50 MB, 10 MB per file, 1 month, wall off. For potato/low tiers, memory/200 MB (hw-tier.md) |
| coredump | 2 GiB per dump, 1 GiB total: even if a large game dies it does not write several GB |
| ananicy-cpp | DelayOS's own rules (in `/etc/ananicy.d/00-delayos`) that remove D-Bus, NM, ppd, and kded6 from SCHED_IDLE. Game processes are reniced by GameMode |

## 4. Memory

Nothing changed. Everything was measured in earlier rounds and re-verified.

| Item | Value | Basis |
|---|---|---|
| zram | zstd, RAM×1 (×1.5/×2 for small RAM), priority 100, zswap off (`zswap.enabled=0` + udev) | Round 5: difference from lz4 within noise, zstd fits 1/3 more in the same RAM. potato (2 cores) uses lz4 |
| `vm.swappiness` | 150 (set by udev when zram is enabled) | Round 5 |
| `vm.page-cluster` | 0 | Batching reads gives zram no benefit |
| `vm.vfs_cache_pressure` | 50 | |
| dirty | `dirty_ratio=10`, `dirty_background_ratio=3`, slow devices get a per-device cap of 256/16 MB | Game asset writes (installs, patches) do not pile up all at once. Byte-based values were not used because they block NVMe write bursts |
| THP | always + `defer+madvise` + `max_ptes_none=32` | Background collapse may fill up to 32 empty pages per 512-page region. Lower idle memory in desktop VM tests. Game performance on physical hardware remains unmeasured. |
| MGLRU | On, `min_ttl_ms=1000` (RAM 1.5 GB or more, set by `delay-hwtier` after boot; 0 below that) | Round 4. 2026-12-01: the value of 1000 from early boot via tmpfiles caused an OOM during boot (black screen) on a 512 MB PC, so it was moved (docs/bughunt/area-d.md D-1) |
| compaction | `compaction_proactiveness=0`, `watermark_boost_factor=0` | No background compaction during games |
| KSM | Off (`run=0`) | Does not scan game memory |
| hugetlbfs | In the kernel, no reservation | No game uses it; a reservation ties up RAM |
| Shader cache | Mesa 10 GB, NVIDIA 10 GiB + never cleaned, Steam shader pre-processing threads 3/4 of cores | Keep. DXVK/VKD3D state caches are no longer used since GPL |
| `vm.max_map_count` | 2147483642 | Keep |

### Xwayland starts with the first X11 program (2026-12-26)

Measured on a real PC (7800X3D, RTX 4060, 32 GB RAM), 220 s idle after login. Xwayland was running with no X11
program open. Four X11-only helpers started at login were the cause: fcitx5 (connects to X when `DISPLAY` is in
its environment), `xsettingsd` started by kded's gtkconfig module, `kaccess` and `xembedsniproxy`.

| | Before | After |
|---|---|---|
| PSS total of all processes | 618.9 MB | 579.2 MB |
| MemFree | 28,958 MB | 29,098 MB |
| Xwayland / kaccess / xembedsniproxy / xsettingsd | 59.6 / 12.7 / 6.3 / about 1 MB | not running |
| kwin_wayland PSS | 267.7 MB | 299.5 MB |

kwin_wayland's PSS is higher because the NVIDIA and LLVM library pages are no longer split with Xwayland; it
does not use more (PSS divides a shared page by the number of processes that map it).

- `plasma-kded6.service.d/10-delay-x11-on-demand.conf`: kded runs without `DISPLAY`. It still writes
  xsettingsd's file and tells a running xsettingsd to reload (checked with a theme switch).
- `plasma-kaccess.service.d`, `plasma-xembedsniproxy.service.d`: not started at login while the script below exists.
- `/etc/xdg/Xwayland-session.d/30-delay-x11-helpers`: run by KWin when it starts Xwayland; starts xsettingsd,
  xembedsniproxy and kaccess then.
- `delay-fcitx5.desktop`: fcitx5 starts without `DISPLAY`. When Xwayland starts, KDE's `20-fcitx-x11` connects
  fcitx5 to X (`XIM_SERVERS = @server=fcitx` checked).

Checked: an X11 GTK program brings Xwayland up after 0.11 s with all three helpers active, Steam's tray icon
shows, xsettingsd reloads on a light/dark switch. Not checked: typing Korean inside an X11 program, old programs
with XEmbed tray icons. Once started, Xwayland stays until logout (KWin's behaviour).

Fixed with it: GTK programs on X11 showed Breeze's chevrons as window buttons. The pictures
(`window_decorations.css`) came from kded's GTK module, on Wayland only. The login script
`delay-aurorae-gtk.sh` now imports them from the second line of `gtk.css`, so X11 and Wayland show the same buttons.

## 5. Storage and I/O

| Item | State | Verdict |
|---|---|---|
| I/O scheduler | NVMe kyber, SATA SSD mq-deadline, HDD bfq | Keep (earlier rounds; cannot be re-evaluated with a VM disk) |
| read-ahead | Kernel default 128 KB, only an HDD root gets 2 MB (hw-tier) | **Not added**: 128/512/2048 KB were measured alternately 3 times each (table below), but the differences were smaller than the run-to-run variation |
| btrfs | `noatime,compress=zstd:1,space_cache=v2,discard=async,commit=120`, no autodefrag | Keep. zstd:1 decompresses at GB/s speeds so it does not slow game loading, and btrfs skips compression for already-compressed assets |
| TRIM | `discard=async` + weekly fstrim | Keep. fstrim now stops during games (Chapter 3) |
| NVMe power | `nvme_core.default_ps_max_latency_us=0` (APST off) | Keep |
| Snapshots | Daily + before/after pacman | Stopped during games (Chapter 3) |

read-ahead, mq-deadline, 1 GiB file, cache dropped, 3 alternating runs (VM disk, on top of the host cache):

| read_ahead_kb | Sequential read MB/s | 4k random read IOPS |
|---|---|---|
| 128 (kernel default) | 1458 / 2245 / 2364 | 9254 / 9497 / 9492 |
| 512 | 2003 / 2359 / 2077 | 9287 / 9273 / 9611 |
| 2048 | 1490 / 2142 / 2392 | 8952 / 9112 / 9809 |

Left as an item to re-measure on a real NVMe.

## 6. CPU and Scheduler

| Item | State | Verdict |
|---|---|---|
| amd-pstate | active (EPP), balance_performance normally, performance in gaming | Keep |
| X3D | `amd_x3d_mode=cache`, GameMode `pin_cores=yes` | Keep |
| scx_lavd | Opt-in since round 17 (Settings › CPU scheduler); the default is the kernel's BORE (wake-up latency 484 µs avg / 2.8 ms p99 vs lavd 1574 µs / 17.2 ms) | Opt-in (round 1 had measured lavd 238 ms vs BORE 792 ms app launch on the older kernel) |
| BORE | Default tunables | When sched-ext is loaded, lavd schedules ordinary tasks, so BORE values only matter on the potato tier |
| Timer slack | Games 1 ns (`delay-game`) | Keep |
| `sched_autogroup` | On | Keep. No effect when sched-ext is loaded |
| split lock | `split_lock_detect=off`, `split_lock_mitigate=0` | Keep |
| IRQ affinity | irqbalance, stopped during games | Keep. GameMode games now stop it too (Chapter 3) |
| ananicy | Chapter 3 above | Keep |

## 7. GPU Stack

| Item | State | Verdict |
|---|---|---|
| AMD | Mesa 26.3 RADV (ACO, GPL by default), `power_dpm_force_performance_level=high` while gaming | Keep. The VM has no AMD GPU, so comparison with the profile mode (`pp_power_profile_mode` 3D_FULL_SCREEN) needs real hardware |
| NVIDIA | Open kernel module (GSP), `nvidia_drm modeset=1 fbdev=1`, `PreserveVideoMemoryAllocations=1`, shader cache 10 GiB, per-game Reflex/`__GL_MaxFramesAllowed=1` | Keep. Frame-pacing tweaks such as `NVreg_RegistryDwords` differ by driver version and there is no GPU to verify them, so they were not added. **Open question:** `NVreg_InitializeSystemMemoryAllocations=0` in `usr/lib/modprobe.d/nvidia.conf` stops the driver from clearing system memory for the GPU. The kernel's `init_on_alloc` clears pages coming from the page allocator, but it could not be confirmed whether that also covers pages the driver reuses internally. It may conflict with the "security is not traded for speed" rule, so it was left as is and the decision is passed on |
| Intel | i915/xe defaults (GuC submission by default) | Defaults are best; no options to change |
| Vulkan implicit layers | `MESA_device_select` (always, lightweight), MangoHud (only when `MANGOHUD=1`), gamescope WSI (only inside gamescope) | No unnecessary layers on the hot path |
| gamescope | Installed, not used by default (latency.md) | Keep |

## 8. Wine / Proton

| Item | State | Verdict |
|---|---|---|
| Synchronization | ntsync module + `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`, `WINEFSYNC=1` as fallback (futex_waitv) | Keep |
| Large address space (LAA) | Proton forces it by default | **Not added**: `WINE_LARGE_ADDRESS_AWARE` is a variable that does not exist in Arch `wine-staging` 11.23 (the string could not be found in the binary) |
| fd/memory-lock limits | nofile: system services 2048:2097152, apps started from the desktop 1024:1048576 (systemd user manager default; Wine/Proton raise the soft limit to the hard limit at startup (ntdll `set_max_limit`)), TTY login 1048576 (`limits.d`). memlock unlimited | Keep (2026-12-01 bughunt D: `DefaultLimitNOFILE=1048576` in `/etc/systemd/system.conf.d/10-delay.conf` was a line that was never applied because of file name ordering, so it was removed; the actual values are unchanged) |
| DXVK/VKD3D | Proton built-in values (GPL), no async fork | Keep (anti-cheat) |
| X3D topology | GameMode `pin_cores` | Not forced via `WINE_CPU_TOPOLOGY` (varies per game) |
| Steam | Default compatibility tool set automatically, shader pre-processing threads | Keep |

## 9. Network

Nothing changed: BBRv3 + fq, `tcp_fastopen=3`, `tcp_mtu_probing=1`, `tcp_slow_start_after_idle=0`, `netdev_max_backlog=4096`,
NIC interrupt coalescing 0/EEE off while gaming, Wi-Fi power saving off (when plugged in), resolved cache (LLMNR off).
Not added: larger socket buffers (game UDP packets are a few hundred bytes so the default buffers are enough, and Steam download speed cannot be
measured through the VM NAT), forced ECN (`tcp_ecn=1`: some routers drop ECN packets), busy polling (latency.md).

## 10. Audio

Nothing changed: PipeWire default quantum (1024 on real hardware, capped at 512 while gaming: latency.md), rtkit + `limits.d` (SCHED_FIFO/RR), Bluetooth codecs
LDAC/aptX/LC3/AAC installed. Lowering the quantum further requires measuring dropouts on a real sound card (the VM sound card has xrun even when idle).

## 11. Package Build Flags

**Change 2: AUR/makepkg builds** (`etc/makepkg.conf.d/delayos.conf`): debug packages off, zstd `--ultra -20` → `-10`.
Since pacman 6.1, Arch's `makepkg.conf` has `debug` in `OPTIONS`, so every AUR build compiled with `-g` and compressed an extra `-debug` package that nobody
installs. Packages built on this PC are never downloaded, so build time matters more than the size gain of `--ultra -20`. `makepkg` as a user in the VM, alternating runs (seconds):

| Setting | sqlite compile (package count, size) | Compressing a 250 MB prebuilt package (-bin type) (size) |
|---|---|---|
| A: before (debug, `--ultra -20`) | 34.7 / 35.4 (2 packages, 9.0 MB) | 56.1 / 63.4 (51.9 MB) |
| B: debug off | 20.4 / 22.1 (1 package, 1.7 MB) | 61.6 / 60.0 |
| C: debug off + zstd 3 | 21.7 / 20.6 | 2.3 / 2.4 (78.5 MB) |
| **D: debug off + zstd 10 (adopted)** | 20.9 / 19.4 / 20.6 | 3.3 / 4.6 / 3.5 (69.8 MB) |

Compile build −41 %, large package −94 %. The 35 % larger package files remain only in the AUR helper's cache and installation speed is the same.
The ISO build host also uses this file (`build.sh`): AUR packages are installed into the image, so the ISO size stays the same and
the ISO build gets faster.

Verified only: the `[delayos]` repository build (`tools/repo-common.sh`) already uses `-O3`, LTO, `!debug`, per-level `-march` (v3/v4/znver4),
and zstd -19 (size matters because these packages are downloaded). DelayOS's Python apps are precompiled to `.pyc` in the ISO build (`compileall`).
Rust: Arch's `rust.conf` is read after this file and overrides `RUSTFLAGS`, but cargo's release profile already uses `opt-level=3`.

## 12. DelayOS Helpers (Boot, Login, Game Start/End Paths)

VM, 3 boots alternating, median of each boot (ms):

| Helper | When | Before | After | Lower bound |
|---|---|---|---|---|
| `delay-game` (up to the game exec) | Game start | 1.94 / 1.95 / 1.84 | 1.86 / 1.87 / 1.82 | `env /bin/true` 0.81–0.86 |
| `delay-gamemode-root game-start` | GameMode hook, asynchronous | 14.3 / 15.6 / 14.2 | 14.7 / 15.7 / 19.6 | D-Bus (power profile, scx_loader), systemctl |
| `delay-gamemode-root game-end` | Same | 9.4 / 9.9 / 9.5 | 9.8 / 10.2 / 11.1 | Same |
| `delay-hwtier` | Boot, before SDDM | 6.6 / 7.4 / 6.8 | 7.2 / 6.7 / 6.9 | bash startup + sysfs |
| `delay-render-detect` | Boot, before SDDM | Real GPU: immediate. VMware: 1.06 s (eglinfo) | Same | |

Why it was not reduced to 0.1 ms: the remaining time is process execution itself (one `env /bin/true` takes 0.9 ms in the VM) and the D-Bus round trip.
Rewriting `delay-game` in C would save about 1 ms (bash startup), but that is once per game, and `gamemoderun`, which runs right after,
is itself a shell script. GameMode runs the game-start hook asynchronously, so the game does not wait.

Gaming Mode switching (top-bar button, Meta+G) and opening `.exe` files, second check (2026-12-01, VM 4 vCPU, old and new files alternating 8 times, median):

| Path | Before | After | What was reduced |
|---|---|---|---|
| `delay-gamemode on` | 89 ms (81–103) | 79 ms (70–85) | Below |
| `delay-gamemode off` | 77 ms (72–88) | 61 ms (57–72) | Below |
| `sudo delay-gamemode-root on` / `off` (the GameMode hook uses the same path) | 54 / 40 ms | 44 / 35 ms | Below |
| `delay-open FILE.exe` (up to the launcher exec) | 5.3 ms | 4.0 ms | Two processes, `basename` and `env`, replaced with shell builtins |

- Most of the remaining time is `sudo` itself (`sudo -n true` takes 19–24 ms in this VM) and the helper's D-Bus round trip. `sudo`'s PAM session
  (pam_systemd, pam_limits, pam_unix) is turned off for this helper only (`Defaults!/usr/local/bin/delay-gamemode-root !pam_session`,
  24 → 19 ms). Authentication, sudoers rules, and sudo's COMMAND log are unchanged.
- Unit state uses a single `busctl … ListUnitsByNames` (3 ms) instead of `systemctl is-active` (9 ms). Unit stop/start (`systemctl`,
  9 ms) is not waited on by the switch (it holds the helper's lock and finishes in the background, so the next switch still runs after it).
- Mouse acceleration profiles are applied per device in parallel (about 50 ms → 10 ms across 8 input devices in sequence), and the animation speed
  is set by editing kdeglobals in the shell and sending the KConfig change signal directly instead of using
  `kwriteconfig6` (a Qt program, 26 ms); `gaming.conf` uses one shell pass instead of two awk calls, and `pkill` runs in the background.
- Not reduced: `delay-game` (1.4 ms, all of it bash startup; unchanged at 2.0 ms before and after) and the first Android start (13 s, which is Android's own boot).

## 13. Seven Gaming Items (2026-12-01, user-approved list)

Test VM `gopt`: VMware Workstation, EFI, 8 vCPUs as 2 sockets × 4 cores (2 NUMA nodes, 2 L3 caches: the guest sees 96 MB each),
8 GB, live session of the 2026-12-01 ISO, 40 GB virtual SATA disk (for btrfs testing). The repository files were laid over the ISO files for testing.
Two other VMs ran on the host (9950X3D) at the same time, so values fluctuate widely, and comparisons use alternating runs. Measurement programs
(not distributed): `framebench` (a game-like frame loop: 4 threads randomly walk a 24 MB working set each frame, and from the frame times it reports
average fps, 1% low, 0.1% low, and p99), and `noise` (background load where each thread keeps walking 64 MB).

| # | Item | Result | Kept/Dropped |
|---|---|---|---|
| 1 | X3D game-dedicated CCD | 1% low 2.6 → 15.7 fps (median, below) | Kept |
| 2 | Turn off btrfs compression for the Steam library | Large-file sequential read CPU −33 %, write CPU −39 %, disk use of the test data 4.0 → 6.0 GB | Kept |
| 3 | CAKE / Steam download limit | Below | CAKE dropped, Steam's own setting used |
| 4 | Shader cache cap, Fossilize | Configuration (no GPU to measure), Fossilize pause behavior verified | Kept |
| 5 | AMD Anti-Lag | Already on (RADV + VKD3D-Proton), only an off switch added | Kept |
| 6 | Game priority | nice −10 is no better than −5 | −10 → −5 |
| 7 | NVIDIA | Checked NVIDIA's per-generation recommended values, made the shader cache cap actually apply | Kept |

### 13.1 X3D: Game-Dedicated CCD

Implementation and behavior are in [gaming-performance.md](gaming-performance.md) Chapter 3. Verification (fake topology: tmpfs files bind-mounted onto
`cpu0-7/cache/index3` in a private mount namespace):

| Topology | Result |
|---|---|
| CPU 0-3 L3 96 MB, 4-7 L3 32 MB | system.slice, background.slice, 10 app units, 11 interrupts (9 vmxnet3 MSI-X, vmwgfx, ...) → 4-7. When turned off, each unit goes back to its previous value (empty), and each interrupt returns exactly to its previous CPU |
| Reverse (4-7 has the V-Cache) | Split to 0-3: CCD0 is not assumed |
| One L3 (0-7 shared), two L3s of equal size (this VM's real topology) | Nothing is changed |
| Unit the GameMode game runs in | `AllowedCPUs=0-3` (V-Cache), the rest on the other CCD |

1% low, same VM, 10 background load threads (6 in system.slice, 2 in background.slice, 2 in other apps), 4 alternating runs (25 seconds each, fps):

| State | Average fps | 1% low | p99 frame time |
|---|---|---|---|
| Gaming Mode off | 39.9 / 36.3 / 17.9 / 26.6 | 3.9 / 2.3 / 2.0 / 2.9 | 167 / 273 / 455 / 259 ms |
| Gaming Mode (boost only, same-L3 topology) | 17.5 / 38.7 / 33.1 / 26.8 | 2.8 / 3.2 / 3.1 / 2.5 | 302 / 262 / 290 / 235 ms |
| Gaming Mode + CCD split | 110.5 / 106.1 / 545.1 / 126.8 | 22.1 / 8.5 / 40.9 / 9.4 | 29 / 32 / 16 / 42 ms |
| (No load) | 393 | 207 | 4.3 ms |

Switch time (5 runs): `delay-gamemode-root on` returns in 41–50 ms (same as before) and the split finishes in the background, holding the helper's lock,
in 0.66–1.5 s (one systemctl per unit, in parallel). `off` takes 38–50 ms and the revert 0.56–1.1 s. Because of the lock, the next switch
runs after that. It was also confirmed that if the game flag is left behind but gamemoded died (crash recovery), everything is restored on `off`.

This is an extreme case with 14 threads crowded onto the VM's 8 vCPUs, so the multipliers themselves are not values for a real PC. On a real 9950X3D the other CCD has 16
threads, so background work fits comfortably, and the gain is that background work no longer takes the V-Cache and game cores (cache pollution + preemption).
Found during measurement: in this VM, GameMode's `pin_cores` pinned the game to CPUs 2, 6, and 7, and 5 threads piled onto the one CPU that overlaps the V-Cache set (0-3)
(a value GameMode chose on a VM with the same L3). On a real X3D, GameMode and DelayOS choose the same CCD from the same sysfs value (L3 size),
so the overlap is the whole CCD. Measurements were taken with `pin_cores=no` in `~/.config/gamemode.ini`.

### 13.2 Steam Library: btrfs Compression Off

`/usr/lib/delayos/delay-steam-nocompress` (a user service, run once when `delay-steam-compat` does its work, and
`delay-steam-nocompress.path` (pulled in by the user manager from `default.target`, 14.6) watches `libraryfolders.vdf`): for every Steam library on btrfs, it runs `btrfs property set … compression none` on `steamapps` and the following under it:
`common`/`downloading`/`temp`/`shadercache`/`workshop`/`compatdata`, and on `common/*`.
This is a property users can set themselves (no root needed, confirmed in the VM). CoW and checksums stay (not nodatacow). Files already written are unchanged and
it applies from newly written files onward. NTFS/exFAT/ext4 libraries are skipped. Confirmed in the VM: the default library immediately, a second library added when Steam
rewrote `libraryfolders.vdf` (via rename) also immediately, and the 494 MB of newly written files in it were uncompressed
(the same data compressed to 278 MB on the default mount).

fio, same btrfs (`compress=zstd:1`), cache dropped, 3 alternating runs, CPU from the whole `/proc/stat` (because decompression runs in kworkers):

| Data | Compressed (default) | Compression off |
|---|---|---|
| 2 large files × 3 GB (content like an uncompressed `.pak` bundling executables and libraries, compresses to 37 %) sequential 1 MB reads | 3458 / 3201 / 3616 MB/s, CPU 820 / 886 / 785 jiffies | 3435 / 3564 / 3187 MB/s, CPU 548 / 546 / 612 |
| Same files, 64 KB random reads for 12 seconds | 2130 / 2075 / 2136 MB/s, CPU 4241 / 4212 / 4276 | 2168 / 2212 / 2197 MB/s, CPU 3943 / 4037 / 4067 |
| Reading all of 75,000 small files (`/usr/lib` 5 GB + 1 GB incompressible data) | 19.5 / 19.7 / 18.6 s, CPU 1823 / 1798 / 1760 | 22.1 / 20.9 / 21.6 s, CPU 1884 / 1753 / 1820 |
| Writing the same 6 GB | 34.6 s, CPU 4124 | 32.6 s, CPU 2520 |
| Disk use | 4.0 GB | 6.0 GB |

Assessment: loading large asset files costs 1/3 less CPU (on a 9950X3D, about 0.4 to 0.5 core-seconds per GB of decompression is removed from game launch and level
streaming). Throughput was the same in this VM because the host cache is the limit; on a real NVMe (7 GB/s), zstd decompression is on the order of
GB/s per core, so the compressed side may become CPU-bound. For many small files, the compressed side was actually slightly faster (less to read).
The price is disk space for game data that used to be compressed (+50 % on this data). Most game files are already compressed (btrfs tries
compression and gives up), so the real increase is smaller. Those who want it back can run `btrfs property set <library>/steamapps compression zstd`
(and to keep it from becoming none again at login, `systemctl --user mask delay-steam-nocompress.service`).

### 13.3 Network: CAKE, Steam Downloads

A home connection was simulated with three network namespaces in the VM: PC → router (40 Mbit/s upload, 1.5 MB FIFO buffer =
the deep buffer of a typical router, 10 ms to the server by default) → server. 4 TCP uploads (iperf3) ran for 20 seconds from the PC with a ping every 20 ms (700 pings).
Only the PC-side qdisc was changed (`fq` = DelayOS default, `cake` = no bandwidth specified, `cake bw` = `bandwidth 38mbit`, 95 % of the link):

| Congestion control | qdisc | ping median | p99 | max | Upload |
|---|---|---|---|---|---|
| BBRv3 (DelayOS default), 5 runs | fq | 29.3–29.8 ms | 33.8–34.8 ms | 35–670 ms (1 sample at the start in 2 of 5 runs) | 38.2 Mbit/s |
| BBRv3, 5 runs | cake | 29.2–29.7 ms | 33.1–35.2 ms | 34–695 ms (1 to 2 samples at the start in 3 of 5 runs) | 38.2 Mbit/s |
| BBRv3, 3 runs | cake bw | mean 10.4–11.2 ms | - | 12–633 ms | 35.6–36.0 Mbit/s |
| CUBIC, 2 runs | fq / cake / cake bw | mean 952–992 / 916 / 10.4 ms | - | - | 42.6 / 42.9 / 36.2 Mbit/s |

Assessment: CAKE without a known bandwidth is the same as fq (the bottleneck is the router, not the PC, so no queue forms in the PC's qdisc). The only
one with an effect is CAKE with a bandwidth set slightly below the real upload speed (the queue moves to the PC), but DelayOS does not know the line speed, and
a wrong value has no effect (too high) or cuts upload (too low). Also, BBR already keeps the queue from its own uploads small
(the delay of nearly 1 second under CUBIC is +20 ms under BBR). Downloads (Steam updates), a common cause of ping spikes during games, are incoming
traffic, so they cannot be fixed with the PC's send qdisc. **CAKE was not added.**

Steam downloads: Steam has its own setting. If Settings > Downloads > "Allow downloads during gameplay" (off by default) is off, Steam
pauses downloads while a Steam game is running. DelayOS does not change this setting (if a person turned it on, that is their choice). A cgroup approach for games outside Steam (
Lutris, or when only the button is on) was not added: cgroup v2 has no `net_prio`/`net_cls`, downloads are
incoming traffic so per-cgroup qdisc classification does not work (the bottleneck has already been passed), and games started by Steam are in the same cgroup as Steam,
so "Steam only" cannot be selected (the game's own traffic would be limited too).

### 13.4 Shader Cache and Fossilize

- Mesa (RADV/ANV; on AMD and Intel the DXVK/VKD3D-Proton pipelines go here too): `~/.cache/mesa_shader_cache_db`, 10 GB (unchanged).
- NVIDIA: `~/.cache/nvidia`, 10 GiB. `__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1` was removed: this value turns off the size check, so
  10 GiB did not work as a cap.
- DXVK state cache and VKD3D-Proton cache files: by default next to the game `.exe` (cannot be written in read-only or NTFS folders). Outside Steam (Wine,
  Lutris, umu) they go to `~/.cache/dxvk`, `~/.cache/vkd3d-proton` (`environment.d`). User tmpfiles
  (`/usr/share/user-tmpfiles.d/delayos-shader-cache.conf`) only create the folders (no deletion by age: with `noatime`, "not used for 90 days" becomes "not modified for 90 days", so files of games with a fully populated cache were deleted even if played daily. The files are tens of MB per game). Steam's
  Proton specifies `steamapps/shadercache` per game and Steam manages it, so it is unchanged.
- Fossilize (`fossilize_replay`): the DelayOS ananicy rule (`BG_CPUIO`) already runs it at nice 16 + SCHED_IDLE + idle I/O (to confirm it matches even though the name is
  truncated to 15 characters, a process with the same name was checked in the VM: `IDL`). In Gaming Mode it is paused (SIGSTOP), and when Gaming Mode is turned off only the same
  processes are continued (SIGCONT). For the detailed rules see gaming-performance.md Chapter 5. The VM has no GPU, so actual shader stutter could not be measured.

### 13.5 AMD Anti-Lag

gaming-performance.md Chapter 5, "Per-game options". Summary: Mesa 26.3 RADV provides `VK_AMD_anti_lag` without any option to enable it, and VKD3D-Proton
3.0+ uses it on its own. So there is nothing for DelayOS to turn on, and only `amd_anti_lag=0` (turn off) was added. No third-party layer was added.

### 13.6 Game Priority

Next to background load (`noise`, 8 threads, nice 0, same CPUs), `framebench` was run at nice 0 / −5 / −10, 4 runs alternating (scx_lavd Auto):

| nice | Average fps | 1% low |
|---|---|---|
| 0 | 101.6 / 38.1 / 72.6 / 44.4 | 21.7 / 4.0 / 6.4 / 4.4 |
| −5 | 76.0 / 59.1 / 46.7 / 66.8 | 11.2 / 7.6 / 4.1 / 12.2 |
| −10 | 78.5 / 46.4 / 45.6 / (56.7*) | 9.3 / 4.1 / 4.7 / (6.7*) |

(*ananicy changed it to −4 partway through that run.) Run-to-run variation is larger than the nice difference. scx_lavd chooses by latency sensitivity rather than
nice (same conclusion as the SCHED_IDLE experiment in Chapter 3), so −10 is no better than −5, and on BORE (potato tier) a game at −10 would
get ahead of KWin and PipeWire on the same CPU. So the GameMode `renice` goes from 10 to 5 (= the same −5 as the ananicy "Game" rule).
Facts verified: GameMode does not change games whose nice is not 0. Steam games inherit −4 from `reaper` (ananicy −4),
and the 13,528 games in the ananicy rules get −5, so this value applies only to other games. I/O priority `ioprio=0` (the highest best-effort
level) is unchanged (meaningful only with BFQ/mq-deadline; NVMe's kyber ignores it). Real-time audio: PipeWire gets it via rtkit, user
programs have no `rtprio` limit (confirmed in limits.d), and the Wine 11.23 wineserver does not use rtkit (confirmed in the binary: it moves thread priority through the nice
range instead). There was nothing to add.

### 13.7 NVIDIA

The table in gaming-performance.md Chapter 4. What changed is that shader cache cleanup was turned back on and the rationale comments in `modprobe.d/delay.conf`.
It could not be measured because there is no GPU.

### 13.8 Remaining (on a Real PC)

- Real 1% low of the CCD split on a 9950X3D (background work + game), and GPU/NIC latency after the interrupt move (`delay-latency-test`).
- Game load time with and without btrfs compression on NVMe.
- Real latency reduction from RADV Anti-Lag (AMD GPU + VKD3D-Proton 3.x games), and which GPU generations get the extension from RADV.
- Fossilize pause against real shader processing while logged in to Steam (this VM has no Steam login).

## 14. Round 2: Installation, Boot, Recovery, Updates, Idle (2026-12-01)

Everything except the shell/apps (installation, boot, first boot, recovery environment, update hooks, idle, hot-path helpers) was re-measured and trimmed. Items in the preceding chapters
already measured as "no gain" (read-ahead, unsquashfs cache size, kernel options, etc.) were not redone.

Test VM `s2sys`: VMware Workstation, EFI, 4 vCPU, 6 GB, 3D on (vmwgfx), 60 GB virtual SATA SSD, NAT. After installing the ISO
`delayos-2026.12.01` with Calamares defaults (erase disk, recommended install), the repository files committed after the ISO (148 including the shell and apps,
excluding Calamares) were laid over it to set "A = before this round (HEAD)". Two or three other VMs ran on the host at the same time, so every comparison is the
median of A/B runs alternated in the same time window. The measurement scripts are not distributed (boot points are systemd monotonic timestamps; for the install,
task times in Calamares `session.log` and `delay-postinstall` traced with `PS4='+ $EPOCHREALTIME'`).

### 14.1 Summary

| Item | Before (A) | After (B) | What |
|---|---|---|---|
| Install (partition → unmount, online, recommended) | 136 s (135–148, n=3) | 111 s (110–113, n=3) | 14.2 |
| └ `delay-postinstall` | 66 s (64–83) | 42 s (40–44) | 14.2 |
| Boot: kernel → SDDM start (real-GPU path, below) | 2.52 s (2.40–2.74, n=6) | 2.39 s (2.28–2.46, n=6) | 14.3 |
| Boot: user space → SDDM | 1.27 s (1.15–1.44) | 1.11 s (1.04–1.20) | 14.3 |
| Boot: kernel → desktop (plasmashell, auto-login) | 4.25 s (4.15–4.42) | 4.15 s (3.96–4.29) | 14.3 |
| `sysinit.target` (relative to user space) | 726 ms | 662 ms | 14.3 zram |
| Recovery environment: kernel → recovery menu | 7.57 s (7.47–7.60, n=5) | 3.34 s (3.28–3.37, n=3) | 14.4 |
| Idle: `delay-greeter-watch` wakeups (during a session) | 0.2 /s | 0 (0 times in 90 s) | 14.5 |
| Per login: auto-install autostart entry | 19 ms (Python startup) | 1.2 ms (shell) | 14.6 |
| Per login: Windows switch helper (no Windows; feature removed in round 17) | 25.4 ms | 2.6 ms | 14.6 |
| Per login: Steam defaults (Proton installed) | 22.8 ms | 2.0 ms | 14.6 |
| Per login: performance mode (normal), welcome, user generator | 5.7 / 7.2 / 3.6 ms | 1.9 / 1.7 / 1.9 ms | 14.6 |
| "Reinstall recommended configuration" (Minimal → Full) list classification, 180 items | 33.4 s | 0.35 s | 14.7 |
| Removal list check for a Minimal install (`delay-edition check`) | 1.15 s | 0.35 s | 14.7 |

### 14.2 Installation

The first install of A (before this round) broken down by task (148 s total):

| Task | Time |
|---|---|
| Partitioning (GPT, ESP, root) + recovery partition | 12 s |
| Unpacking the image (`unpackfsc`) | 27–32 s |
| `delay-postinstall` | 83 s: media packages 14 s, removing live-only packages 2 s, GPU driver cleanup 5 s, **`delay-cpu-opt enable` 60 s** |
| 4 initramfs images (`delay-initramfs-all`, concurrent) | 20–21 s |
| User, GRUB, factory-reset copy, unmount | 4 s |

What the 60 s of `delay-cpu-opt enable` consists of (pacman.log): update download 9 s, upgrade 26 s of which **20 s is
`mkinitcpio -P` from `90-mkinitcpio-install.hook`** (linux-lts 6.18.65 → 6.18.66: default + fallback in sequence), and
Proton DelayOS download 20 s + install 4 s. Calamares's initcpio step right after rebuilds all of those images anyway (and those were also built with the configuration from before
`initcpiocfg` wrote HOOKS).

What changed:

1. **During installation, the mkinitcpio hook only copies the kernel** (`usr/local/bin/delay-postinstall`). It copies the package's hook file to `/etc/pacman.d/hooks/`
   with only `Exec` changed to `env PATH=/var/lib/delay/initcpio-later:/usr/bin …/scripts/mkinitcpio install`, and the `mkinitcpio` in that folder
   does nothing. So the hook's other jobs (copying the new kernel to `/boot`, generating presets for new kernel packages) are done
   by the upstream script as is, and only image generation is skipped. It is deleted at the end of the script (EXIT trap). Previously the hook was
   blocked with `/dev/null` and re-enabled just before `delay-cpu-opt`, so whenever the install had a new kernel, firmware, or systemd (almost always a few days after release),
   the images were built twice. Verified: in the B install, linux-lts 6.18.66 is copied to `/boot/vmlinuz-linux-lts` (version
   string in the file), the 4 images are built in the initcpio step, and neither the overwritten hook file nor the temporary folder remains.
2. **Prefetching Proton** (`delay-cpu-opt prefetch DIR`, a new subcommand). `delay-postinstall` moves the pacman.conf edits (multilib,
   ParallelDownloads, `[delayos]`) ahead of the media package installation and starts downloading Proton DelayOS in the background. It uses its own
   copy of the package DB (`--dbpath`) and its own lock so it does not collide with the pacman next to it, it does not install anything, and it downloads only when the conditions
   under which `enable` will install it hold (DelayOS repository, CPU v3 or higher). It waits just before `enable` and moves only completed files into the pacman cache
   (excluding `.part`; pacman re-verifies signatures at install). If the script ends midway, the EXIT trap stops the download.
   It is not done when `delayos.cpuopt=off`.

| Install (alternating, same live session) | A1 | B1 | A2 | B2 | A3 | B3 |
|---|---|---|---|---|---|---|
| Total (s) | 148 | 110 | 135 | 111 | 136 | 113 |
| `delay-postinstall` (s) | 83 | 44 | 64 | 40 | 66 | 42 |
| └ `delay-cpu-opt enable` (s) | 60.0 | 18.2 | 41.4 | 16.0 | 42.7 | 17.1 |

In A1 the first Proton download (20 s) was slow, and in later runs it was 9 s because of the mirror-side cache. Image unpacking (27–32 s) and initramfs (20–21 s) are
the same. Neither change applies to offline installs (then `enable` is deferred and there is nothing to download).

Measured and not added:

- `unsquashfs` threads/queues: `-p 4` (default) 22.1/32.6 s, `-p 8` 22.2/23.1 s, `-da 512 -fr 512` 23.2/22.2 s. No difference
  (same conclusion as optimize-system.md). The writing side (btrfs zstd:1) uses CPU at the same time.
- initramfs 20 s: mostly the time mkinitcpio (bash) takes to gather the two fallback images (225–229 MB each: all GPU modules and firmware without autodetect).
  The fallback is a recovery path so it was not removed, and prebuilding the images into the ISO does not fit because HOOKS differ per install (LUKS, plymouth,
  xfs).
- Media package installation 14 s, GPU driver cleanup 5 s (including 3 s of depmod from removing nvidia-dkms): pacman's own time.

### 14.3 Boot

The VM's `delay-render-detect` uses vmwgfx, so it asks via `eglinfo`, which takes 0.6–1.1 s and blocks SDDM meanwhile. On a real GPU (amdgpu,
i915, nvidia…) it decides immediately, so for measurement `MODE=hardware` (the same result as in this VM) was placed in `/etc/delay/render.conf` to time **the path of a real PC**.
This exposes the path in front of SDDM:

`basic.target` → NetworkManager (0.46 s) → `network.target` → `systemd-user-sessions` (upstream `After=network.target`) →
SDDM. In the NetworkManager log, 0.25 s of that was the wait before "hostname: using hostnamed": when NM starts and asks
systemd-hostnamed, only then is hostnamed started over D-Bus.

What changed:

1. **Start hostnamed together with NetworkManager**: `usr/lib/systemd/system/NetworkManager.service.d/25-delay-hostnamed.conf`
   (`Wants=systemd-hostnamed.service`). It only does the same job slightly earlier, and hostnamed exits on its own when idle. After that, NM's
   hostname step takes 1–2 ms.
2. **Take the zram swap out from before `swap.target`**: `usr/lib/systemd/system-generators/delay-zram-swap-generator` (delayos-settings-base; it was originally a fixed unit in `/etc`). It is the same as the unit zram-generator
   creates, minus `Before=swap.target`. `sysinit.target` waits for `swap.target`, and every service after it waits for
   `sysinit.target`, so the whole boot waited for creating the zram device + `mkswap` + `swapon` (about 0.1 s in this VM, longer with more RAM).
   The swap is now enabled in parallel at the same time. The unit is pulled in by the generator's `swap.target.wants` link, so if zram0 is not in the configuration
   (size 0, a different fs-type), nothing starts. This generator runs zram-generator once more and removes only the `Before=swap.target` line from its unit (a drop-in cannot remove a dependency), so the priority and options are
   exactly the values the generator uses from `zram-generator.conf` (docs/bughunt/round3-ui.md).
3. **No processes in the every-boot part of `delay-firstboot`**: `#!/usr/bin/env bash` → `#!/bin/bash`, `grep` (twice) and `awk` →
   bash builtins. On a boot with an empty disk cache, reading in these programs was most of the time (before 67–263 ms, after 37–94 ms;
   when warm, 6.0 → 1.5 ms).
4. **`delay-hwtier`**: for the three output files, `mv` 3 times + 3 subshells every boot → a first-time file is
   published with the `ln` builtin (hard link, atomic) and `printf -v`. `mv` only when changing (a GPU appears after boot). The three output files are byte-for-byte identical to before (`cmp`). When warm,
   9.3 → 4.9 ms, during boot 85 → 48 ms (median).

6 alternating boots each (A, B; 3 from the earlier round + 3 confirmation), seconds from kernel start:

| | A | B |
|---|---|---|
| SDDM start | 2.563 / 2.580 / 2.400 / 2.739 / 2.464 / 2.485 → **2.52** | 2.319 / 2.279 / 2.387 / 2.458 / 2.418 / 2.392 → **2.39** |
| plasmashell ready (auto-login) | 4.295 / 4.257 / 4.145 / 4.421 / 4.204 / 4.235 → **4.25** | 4.092 / 3.957 / 4.251 / 4.285 / 4.176 / 4.123 → **4.15** |

The first round, split out (3 runs each): only 3 and 4 without 1+2 → no SDDM difference (the NM path was longer then), up to 2 → −0.10 s, up to 1 → −0.24 s.
With the VM default (eglinfo on the path), SDDM waits for render-detect, so the difference looks small. The size on a real PC
depends on NetworkManager/hostnamed startup time and the RAM size (zram) (not measured).

Not added: removing `After=network.target` from `systemd-user-sessions` (the whole unit would have to be copied into `/etc`, and auto-login
checks `/run/nologin` via `pam_nologin`, so logging in before that fails). A VM result cache for `delay-render-detect` (it cannot tell apart the case where only the VM's 3D
setting changes with the same PCI ID). The 5 Plasma environment scripts (about 4 ms total, files on the shell side).

First boot: the first-boot part of `delay-firstboot` (before the login screen) added Flathub with `flatpak remote-add … https://dl.flathub.org/…`.
This command first downloads the `.flatpakrepo` file, but the flatpak package already provides the same remote as a static remote
(`/usr/share/flatpak/remotes.d/flathub.flatpakrepo`) (confirmed in area-d D12). So it now downloads only when that file is absent:
the first login screen and every start of the live media no longer wait for the network (including the time until failure when offline).
First boot of the new install (B): `delay-firstboot` 324 ms (including 2 `flatpak config` calls), flathub is in `flatpak remotes`. The first boot of A under the same
conditions could not be measured (that install's journal had rotated). sysfs instead of `lspci` is a single first-boot use, so it was left as is.

### 14.4 Recovery Environment

Timed by booting directly from the image on the recovery partition (`delay-recovery-ctl reboot` → a test unit that, when the menu appears, writes the time to the recovery partition and restarts was put into each variant image; A2 is the original repacked with the same xz options). Causes seen with `systemd-analyze`: `ldconfig.service`
1.5 s (in the archiso overlay `ConditionNeedsUpdate` is always true; the cache is already in the image), `systemd-tmpfiles-setup-dev-early`
2.4 s and `dev-loop0` 3.0 s (files read for the first time from the xz-packed image), `systemd-nsresourced` 2.2 s, `systemd-homed`.

| Image | Kernel → recovery menu (ms) | Size |
|---|---|---|
| A2: xz + BCJ (current) | 7469 / 7578 / 7514 / 7573 / 7604 → **7573** | 333 MB |
| M: + unit masks | 4310 / 4166 / 4301 → **4301** | 333 MB |
| Z: + zstd -19 (adopted) | 3366 / 3283 / 3341 → **3341** | 347 MB (+4 %) |

What changed: in `recovery/build-recovery.sh`, mask `ldconfig.service`, `systemd-homed(-activate)`, `systemd-userdbd` (service and socket), and
`systemd-nsresourced` (service and socket) (the main image already masks ldconfig), and in `recovery/profile/profiledef.sh` use
`-comp zstd -Xcompression-level 19 -b 1M`. The recovery tools (pacman, grub-install, mkinitcpio, sysfiles) are all
read from this image too, so work after the menu moves in the same direction (not measured separately). **It reaches PCs only with an ISO build** (this round has no build;
in the VM it was verified with an image repacked with the same contents, and only that the menu appears was confirmed).

Measured and not changed: most of start-up recovery (`delay-deploy boot`) is rebuilding the 4 initramfs images (the same 20 s as installation), and recovery
should rebuild everything, so it was left as is. The system file check is already parallel (`pacman -Qkk`, 100 at a time, as many as the CPU count) and
does sha256 per file, so it is bound by disk reads.

### 14.5 Idle

60–90 s after login, measured without creating processes in the snapshot (ananicy-cpp wakes for every new process, so the measurement itself would change the value):
166 context switches/s in total, 0.10 % CPU. The top ones are vmtoolsd (VM only), powerdevil, ananicy-cpp (10 /s, upstream), and rcu/kworker.
The only resident process on the DelayOS side was `delay-greeter-watch`.

**`delay-greeter-watch`**: while a session is up (almost always), instead of waking every 5 s it waits for logind's `SessionRemoved` signal
(`busctl monitor`, the bus passes only that signal; it is first seen after the watch starts, so no signal is missed). In the login screen state it checks every
5 s as before (one greeter dying can leave a session behind, so it does not trust the signal alone), and if busctl is missing or exits it falls back to the old method. Result: over 90 s,
0 script wakeups and 0 busctl wakeups (before: every 5 s), busctl PSS 1.0 MB. Ending a whole session (`loginctl terminate-session`) → SDDM restarts
12 s later and the auto-login session comes back up (same result as the retest of D-15).

### 14.6 Helpers on the Login Path

**Everything that runs at every login** (the autostart entries DelayOS ships, the Plasma environment scripts, and the user systemd units) was measured separately on s2sys. The ms in the table below
are wall-clock time launched via `bash -c`, so the 0.9 ms of an empty `bash -c :` (process startup, a floor that cannot be reduced further) is
included in all of them. A/B is the median of 2 rounds of 40 alternating runs (both rounds gave the same value ±0.2 ms). The state is a typical login with "nothing to do":
no Windows, Proton installed, welcome wizard finished, normal mode, not a snapshot boot.

| Item | Before (A) | After (B) | What changed |
|---|---|---|---|
| `org.delayos.WinBootSync` (`delay-winboot --session-start`; removed in round 17) | 25.4–26.5 ms (first run 0.8 s) | 2.6–2.7 ms | Shell gate `delay-winboot-session` |
| `org.delayos.SteamCompat` (`delay-steam-compat`, Proton present) | 22.8 ms | 2.0 ms | Shell gate `delay-steam-compat-session` + stamp |
| `org.delayos.PerfMode` (`delay-perfmode login`, normal mode) | 5.7–6.1 ms | 1.9–2.0 ms | Finishes at the very start of the script |
| `org.delayos.Welcome` (`delay-welcome --autostart`, wizard finished) | 7.2–7.7 ms | 1.7–1.9 ms | Shell gate `delay-welcome-session` |
| User generator `delayos-oomd-generator` (every user manager start) | 3.6–3.7 ms | 1.9–2.0 ms | Builtins instead of `cat`/`mkdir`/heredoc |
| Environment `delay-render.sh` | 1.9 ms | 0.9–1.0 ms | `read` instead of `$(cat …)` |
| `org.delayos.AutoInstall` | 0.96 ms | (unchanged) | Converted to shell in an earlier round |
| `org.delayos.SnapshotBoot` | 0.96 ms | (unchanged) | |
| `org.delayos.WinSetupNotify` | 0.93 ms | (unchanged) | Checks one file |
| Environment `delay-hwtier.sh`, `delay-aurorae-gtk.sh` | 0.98 ms | (unchanged) | Builtins only |
| Environment `delay-desktop-menu.sh` | 1.8 ms | (unchanged) | Two file time comparisons (earlier round) |
| Environment `delay-windowkeys.sh` | 1.7 ms | (unchanged) | One `grep`, 0.8 ms, not enough to justify the risk of bash-only syntax such as `$(<file)` |
| User units `delay-steam-nocompress.path`/`.service` | At login `delay-steam-compat` started it with `systemctl --user` (inside the 22.8 ms above) | Pulled in by the user manager from `default.target`, idle (inotify) | Below |

The net cost of a gate (the value minus the 0.9 ms floor) is 0.8–1.8 ms. It is not zero because the gate is itself a bash process (the same floor as AutoInstall),
and winboot adds one firmware variable read on top (0.4 ms in the VM).

**Windows switch (`delay-winboot-session`; the feature was removed in round 17, kept here as a record)**: Python starts only in one of the following cases. (1) A switch is armed (`/var/lib/delayos/winboot/armed`:
it must be `disarm`ed so that a switch that did not happen does not fire on the next reboot), (2) the user has a `delayos-wingame-*.desktop` start-menu entry
(to update it, or to delete it if Windows is gone), (3) the UEFI boot list (the `Boot####` names and `BootOrder`) differs from the last time Windows was confirmed absent
(a Windows install adds entries and changes `BootOrder`), or Windows is present (the game list is refreshed at every login, same as before),
(4) not UEFI (the Python side looks at NTFS via udev). On live media it ends immediately unless (1) or (2) applies. "No Windows" is
reported by `delay-winboot --session-start` with exit code 10 (after `windows_hint()` is false and menu cleanup is done), and the gate writes the then-current
list to `~/.cache/delayos/winboot-nowindows.stamp`. The text `Windows Boot Manager` in the list is not searched for in the shell: efivar
calls the firmware on every `read()`, so with bash's NUL-delimited read (`read -d ''`, byte by byte) the first attempt took 9 s, and for "has the list changed" only
one variable (`BootOrder`) and the list of names (no reads) are enough.

**Steam defaults (`delay-steam-compat-session`)**: `delay-steam-compat` (Python) is skipped only when `~/.cache/delayos/steam-compat.stamp` is newer than everything below.
The stamp records two things, the desktop language (`LC_ALL|LC_MESSAGES|LANG`) and "Proton folder present / first Steam start preparation needed", and
is written only when the run finished with exit code 0 (if it is 3 because Steam is running, or 1 because the write failed, it is retried at the next login).
It runs again if any of the following is newer than the stamp: `/var/lib/pacman/local` (package install/update/removal: Proton, Steam; confirmed that the mtime changes with a real
`pacman -S`), `/usr/share/steam/compatibilitytools.d`, `~/.local/share/Steam/compatibilitytools.d`
(ProtonUp-Qt adds tools), and Steam's `config.vdf` (Steam rewrites it every time it exits: the defaults may have gone missing). If there is no Proton folder and
no need to pre-write `~/.steam/registry.vdf`, it ends immediately as before. Starting `delay-steam-nocompress.path`, which this job used to do, is now handled by
`usr/lib/systemd/user/default.target.d/10-delay-steam-nocompress.conf` (`Wants=`), and the unit gets a condition to start only
when Steam is installed (confirmed that restarting the user manager pulls it to `active`, and that the service runs on a `libraryfolders.vdf` change).
Running `delay-steam-nocompress.service` once at every login was reduced to once only when the stamp is newer (the condition above), and when a library is added the `.path`
runs it immediately.

**PerfMode**: `delay-perfmode login` reads the mode file (my file → `/etc/delay/mode.conf`) at the very start of the script using the same rule as `mode_of()`
with bash builtins only, and ends if the mode is normal and there is no power-profile file left by power saving (`sed`, `tail`, and parsing a long script, 6 → 2 ms).
It was compared against the old `saved_mode()` over 13 cases (none, normal, gaming, power saving after a comment, a bare word, a garbage value, both present, system default only, empty value, last
line wins, power file present) and every decision is identical. If the mode is not normal, the old path is used as is.

**Welcome**: if the user's `~/.config/delayosrc` has `Done=true` in `[Welcome]`, it ends (it is the first file in the KConfig overlay, so it matches the Python
answer), and if not (first login, only the system default present, live) it hands off to `delay-welcome --autostart`.

**Verified** (s2sys, user `test`, the Windows entry was a fake "Windows Boot Manager" made with `efibootmgr`): on the first run Python runs and writes the stamp,
and afterward no Python; adding a fake Windows entry changes the list so Python runs (`windows_hint()` true), and deleting the entry
runs it once more and then skips again; if `armed` exists it is always Python (run as root, confirmed that it `disarm`s and creates the game list cache; on a VM
without a user session `pkexec` does not work as the user, so as root); stale start-menu entries are removed by Python. Steam: for a new user (no config or
registry), `proton-delayos` is written to `"0"`, `registry.vdf` gets `koreana`, and `steam_dev.cfg` is created; if Steam rewrites `config.vdf` without `"0"`, it is
repaired at the next login; the user's own default (`GE-Proton9-1`) is kept; if Steam is running it does not write and there is no stamp (exit code 3),
and it writes after Steam exits; if ProtonUp-Qt adds a tools folder it runs again. Steam in this VM is a test shell (`/usr/bin/steam`, 41 bytes), so no real Steam
window was opened.

Earlier round: `org.delayos.AutoInstall.desktop` has the shell read `/proc/cmdline` and launch Python only when `delay.autoinstall=1` (19 → 1.2 ms),
and `org.delayos.SnapshotBoot.desktop` uses `case` instead of `grep` (2.2 → 1.2 ms).
Round 18: the eight DelayOS entries (display defaults, performance mode, Steam defaults, VM autofit, welcome, snapshot notice, Windows setup notice, automatic installation) are one, `org.delayos.Session.desktop` → `/usr/lib/delayos/delay-session-start`. Task Manager's startup apps list one DelayOS line instead of eight, and a login starts one systemd user unit for them instead of eight. Each task keeps its own shell test and runs side by side with the others.

### 14.7 Minimal ↔ Full (`delay-edition`)

For each package in the list, `pacman -Qq` (reads the whole local DB, 40 ms) was called separately, and for "Reinstall recommended configuration", `pacman -Si` (reads all sync DBs,
170 ms) as well. What changed: installed status is checked with a single `pacman -T` for the whole list (the same answer as `pacman -Qq` including provides; if `-T`
fails it falls back to one by one as before), repository presence with a single `pacman -Slq` (`-Si` does not look at provides, so the same answer), and when applying Minimal,
the `-Rs --print` result of the full list that `screen` has already computed is not computed again. Verified: `check` output byte-for-byte identical, and the classification of restore identical on a mixed list
(installed, `sh` which exists only via provides, repository-only, nonexistent names, AUR).

| | Before | After |
|---|---|---|
| `delay-edition check` (the same job as the check at Minimal install) | 1141 / 1157 / 1170 ms | 351 / 367 / 353 ms |
| Classification in restore, 6 names | 559–572 ms | 304–351 ms |
| Classification in restore, 180 names | 33 352 ms | 347 ms |

### 14.8 Update Hooks (Measured Only)

The DelayOS hooks all have narrow triggers (a package name or path), so they do not run in unrelated transactions. Cost when they run (3 runs, ms):
`delay-cache-build` 700–910 (only on app/shell updates), `delay-grub-ko setup --migrate` 7 (grub-mkconfig only when the menu is old,
first run 1533), `delay-winsetup sb-kernel` 63–98 (only on kernel updates), `delay-wine-fonts` 7, plymouth theme 7, the rest 1–2.
For reference: `grub-mkconfig` 790–820, `systemctl daemon-reload` 250, snapper snapshot create+delete 31–76. Nothing to change.

### 14.9 What Could Not Be Verified / On Real Hardware

- The recovery image changes (zstd, masks) reach PCs only with an ISO build. In the VM, only the appearance of the menu was verified with an image repacked with
  the same contents, and the individual menu functions (start-up recovery, system file check, reset) were not run with the new image.
- The boot numbers are VM values that imitate a real-GPU path. NetworkManager/hostnamed startup time on a real PC and zram swapon time with large RAM were
  not measured.
- The install gain applies only to online installs, and its size depends on that day's repository updates (whether there are kernels or firmware) and Proton download speed.
  A Minimal offline install (136 s) was not re-measured (only the `delay-edition` check time, 14.7).
- Login helpers (14.6): winboot, steam-compat, perfmode, welcome, and the generator are resolved (shell gates). What remains can only be checked on real hardware: a PC where Windows
  actually exists (the time to read UEFI entries, the Python side running at every login), `BootOrder` read time on real firmware (0.4 ms in the VM; the VM
  NVRAM occasionally stalls for about 1 s: seen at the maximum in both A and B), and recovery after a real Steam client rewrites `config.vdf`.

## Additional Fixes: Post-Install Check (Carried Over from the ISO Smoke Test)

Verified on a VM freshly installed from the public ISO `delayos-2026.11.30` (Calamares defaults, erase disk).

| Problem | Cause | Fix | Verification |
|---|---|---|---|
| `delay-sysfiles check` reports 4 corrupted / 7 files on a new install | mkarchiso empties the live image's `/boot`, and the installer puts back only the kernel. So `/boot/*-ucode.img` of `amd-ucode` and `intel-ucode` and the files of `memtest86+` (-efi) exist only in the package DB. The microcode is put into the initramfs by the mkinitcpio `microcode` hook (Early CPIO 1.06 MiB in the image), so there is no real loss | Added `/boot/*-ucode.img` and `/boot/memtest86+` to the default ignore list of `delay-sysfiles` (if the files exist, GRUB reads the microcode once more). `delay-postinstall` removes the two memtest86+ packages, which are for the ISO boot menu (`rm_try`, confirmed no package depends on them) | Same install: before 4/7 → after 0/0, on both the installed system and the recovery environment |
| `keyring=broken` in the recovery environment, `ok` in the booted system | Not reproducible: on a new install from the same ISO, the real recovery environment (booted as DELAYOS-RE, menu item 2) also shows `keyring=ok`. Even when the recovery image is brought up in a chroot with the clock −10 hours/−3 years, no `/dev`·`/proc`, and no `HOME`, all 495 keys are read | Removed room for the result to vary by environment: the keyring is copied into a temporary GnuPG home and read (independent of lock files, agent/keyboxd sockets, trustdb writes, and the recovery environment's `~/.gnupg`), clock differences are ignored (`--ignore-time-conflict`, the recovery environment has no network time), and the trustdb is not checked. If gpg fails, the reason is left in `/run/delay-sysfiles/keyring.err` and the first line is shown on screen | New script: booted system `ok`, recovery image chroot `ok`, the temporary home is deleted |
| Login and sudo fail with the password entered at install (test tooling) | Not a product problem | None | A 34-character password with many symbols (`'`, `\`, `$`, `&`, `;`, `<>`, `~`, etc.) was entered in Calamares **with Korean input mode on** (top bar indicator "한", meaning Korean) and installed: SDDM login, vmrun guest login (PAM), and `sudo -S` all succeeded. The password field does not use the input method |

## Handed Off to Other Owners

- **Shell/UX**: This round did not touch shell-side files and found no new shell problems. The performance mode "Gaming" (게이밍)
  calls `delay-gamemode on`, so it receives the expanded timer stops as is (no shell change needed).
- **Recovery**: `delay-deploy recovery create /` does not regenerate `grub.cfg` after creating the partition, so
  `delay-recovery-ctl status` showed "Boot menu entry: none" and `delay-recovery-ctl reboot` went to a normal boot.
  It is fine after `grub-mkconfig` (a new install VM, created by growing the disk to 80 GB).
- **Recovery/testing**: The disk of the VM used for the system file check test (`sfc`) had no `/home/test`, so the Plasma session had been ending
  immediately and restarting more than 1000 times (`@home` is empty). It needs to be checked whether this came from the reinstall/reset path of that test.
- **Test tooling** (`tools/vm`): `Find-Agent` in `autotest.ps1` only looks at 192.168.42.128–160, but NAT gave .171. VNC port
  5961 is shared by `edmin` and `optapp`, so the second VM's VNC does not open (`vmware.log`: bind address already in use).
- **Decision needed**: NVIDIA `NVreg_InitializeSystemMemoryAllocations=0` (Chapter 7).

## What Can Only Be Verified on Real Hardware

- This round's actual gain (timers not running during games) is a functional check, and a frame-time effect arises only when that work actually overlaps
  (weekly fstrim, daily snapshot). It was not measured in the VM.
- read-ahead, I/O scheduler, btrfs `commit`, NVMe APST: re-measure on a real NVMe/SATA SSD.
- AMD GPU: compare `power_dpm_force_performance_level=high` while gaming with `pp_power_profile_mode` (3D_FULL_SCREEN).
- NVIDIA: frame-pacing registry options, and the performance difference of `InitializeSystemMemoryAllocations`.
- Real-time latency p99 target (< 100 µs), USB polling, audio quantum (`delay-latency-test` in latency.md).
- AutoFDO/Propeller kernel: a `sudo delay-kprofile` profile is needed on a real 9950X3D.

## Round 20–21 opt-in switches (2026-12-11)

Each switch is off by default. Turn it on with `sudo touch /etc/delayos/<name>` and turn it off with `sudo rm /etc/delayos/<name>`. Switches marked (reboot) take effect after a reboot; (grub) needs `sudo grub-mkconfig -o /boot/grub/grub.cfg` and a reboot; (initramfs) needs `sudo mkinitcpio -P` and a reboot. None is measured on real hardware yet.

| Switch | What it does | Cost |
|---|---|---|
| `game-cpu-topology` | Wine is told only the game's CCD/P-core threads exist | Games that scale past 16 threads may lose |
| `nv-desktop-clock` | NVIDIA graphics clock floor at 1/3 of max on the desktop (`mem` in the file also pins memory) | 15–40 W idle |
| `usb-no-lpm` | USB 2 link sleep off for mice and keyboards (replug) | Slightly more power |
| `nowbt` | Write-back throttling off on SSDs (reboot) | Reads may wait behind write bursts |
| `mthp` | 16/64 KiB anonymous huge pages (reboot) | A little more RAM |
| `min-free` | More free memory kept for allocation bursts (reboot) | 0.4 % of RAM |
| `smt-off` | SMT off on 8+ core CPUs (reboot) | Up to 30 % less multi-thread speed |
| `cpuidle-no-deep` | Idle states slower than 10 µs off on the desktop (reboot) | More idle power and heat |
| `cpu-performance` | Performance power profile on mains | 5–20 W idle |
| `vk-icd-trim` | Vulkan drivers for absent GPUs not loaded (log in again) | None on a fixed PC |
| `steam-cef-flags` | Steam starts with `-cef-disable-gpu-compositing` (log in again) | Steam pages draw on the CPU |
| `engine-delay-game` | Programs opened with Delay Engine get delay-game's game settings | Launchers also switch power mode |
| `game-malloc` | Larger glibc malloc thresholds for games | Up to 256 MiB more per game |
| `aur-native` | AUR builds use `-march=native` | Packages crash if the disk moves to another CPU |
| `no-5level`, `rcu-expedited`, `iommu-passthrough`, `kfence-off` | Kernel options (grub) | See the kernel notes |
| `grub-console` | GRUB in text mode, no font load (grub) | Plain-text menu |
| `initramfs-no-vconsole` | No keymap/font in the initramfs, plain root only (initramfs) | Emergency shell keeps the US keymap |

gaming.conf keys: `fps_cap=auto` (VRR cap just below the refresh rate), `steam_overlay=0`, `steam_fossilize=0`, `dgpu=0`.
