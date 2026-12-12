# Optimization audit, round 18 (2026-12-07)

Every system-level tuning item in `profile/airootfs`, `profile/packages*`, `kernel/linux-delayos` and `tools/`
was read again before the first public release, on branch `opt-audit` (based on `round18` at `32e9850`).

**How this audit was done.** Source review and static checks only: `bash -n` / `sh -n` on every script that
changed, and the changed power script run under `dash` against a fake `/sys` tree. No VM was started (the build
session owns the VMs), so nothing here was measured on a running system. "How verified" says, per row, what
was actually checked; everything that needs a running system is listed under [To test in the VM](#to-test-in-the-vm)
and [Needs real hardware](#needs-real-hardware). Numbers quoted in "why" come from earlier rounds
([en/system-optimization.md](en/system-optimization.md), [en/latency.md](en/latency.md),
[en/gaming-performance.md](en/gaming-performance.md)) or from kernel documentation, not from this audit.

**Result.** The earlier rounds had covered nearly everything. Six changes were made; the rest was confirmed
as it is. The pattern behind four of the six: settings that are right on mains power were applied on battery
too, or were restored wrongly when the power source changed during a game.

## Changes

| Item | Before | After | Why | How verified |
|---|---|---|---|---|
| NVMe idle power states (APST) on battery | Off on every power source: the boot option `nvme_core.default_ps_max_latency_us=0` is fixed for the whole boot | Off on mains power and on desktops (unchanged); the kernel's default (states with up to 100 ms wake-up) on battery. Only while the boot option is still DelayOS's `0`; a value the owner set is left alone. Gaming mode switches APST off on battery for the game's run | A laptop on battery kept its drive fully awake for nothing while nobody plays (drive-dependent, roughly 0.5 to 2 W). PCIe ASPM, Wi-Fi power saving, EEE and audio power saving already followed the power source; NVMe was the one that did not | `sh -n`; `usr/lib/delayos/delay-pcie-pm` run under `dash` on a fake `/sys`: battery → 100000, mains → 0, desktop without a mains entry → 0, own boot value → untouched, no NVMe module → no error, drive without the APST file → skipped. Not run on a real NVMe |
| SATA link power management on battery | `max_performance` on every power source (`50-sata.rules`, written once when the port appears) | `max_performance` on mains power and on desktops (unchanged); on battery the port's own value from before (kept in `/run/delay-sata-lpm.hostN`). Rule moved into `62-delay-pcie-pm.rules`, `50-sata.rules` removed. Gaming mode sets `max_performance` on battery for the game's run | SATA laptops are the oldest PCs with the smallest batteries; the link never slept there (about 0.5 to 1 W) | Same fake `/sys` run: mains → `max_performance`, battery → the saved value, four plug/unplug cycles stable, a port with `link_power_management_supported=0` untouched. Not run on real SATA hardware |
| ASPM/APST/SATA after a game when the charger changed mid-game | Gaming mode put back the values recorded at game start, so a charger plugged in or pulled during the game left the wrong link power setting until the next plug event | `boost_off` runs `delay-pcie-pm` after restoring, so the values match the power source of that moment | The recorded value belongs to the power source at game start, not at game end. The ASPM half of this existed before this audit | `bash -n`; code path read. Not run |
| Game unit and systemd-oomd | With memory running out, systemd-oomd ends the app unit under the heaviest reclaim or holding the most swap: with a game running, nearly always the game's unit (for a Steam game, Steam and all its games) | While gaming, the game's unit carries `user.oomd_avoid`: oomd is asked to pick another unit first (**preferred, not guaranteed**: when the game's unit is the only candidate oomd sees, it still ends it). Removed when the game ends; a mark the owner set is neither recorded nor removed. The kernel's own OOM killer is unchanged | The game is what the person is using; the browser or chat app next to it is the better victim. Same effect as `ManagedOOMPreference=avoid`, set as an attribute because the unit's cgroup already exists | `bash -n`; the cgroup path derivation run in bash on a sample `/proc/PID/cgroup` line. VM, 2026-12-07 (ISO 2026.12.06.1, systemd 262): the mark is set on the game's app unit, the owner matches, and it is removed when the game ends. Not shown: that oomd spares the game. In three memory-contention runs oomd's swap kill listed the marked unit as its only candidate and ended it, so the docs promise a preference only |
| inotify instances per user | 128 (kernel constant; only `max_user_watches` was raised) | `fs.inotify.max_user_instances = 1024` | Steam, each Proton prefix's services, Electron apps, browsers and KDE each open instances; the 129th fails with EMFILE ("Too many open files") although file descriptors are free. An idle instance costs nothing; memory is per watch | File read; value checked in the VM test below |
| THP settings written three times | `defrag` and `max_ptes_none` written by `etc/tmpfiles.d/delay-performance.conf` and again by `usr/lib/tmpfiles.d/thp.conf` and `thp-shrinker.conf` (same values) | Only `delay-performance.conf` | One place to change; two fewer tmpfiles writes per boot. No value changes | `grep`: nothing else references the removed files; values compared by eye (identical) |

Commits: `ddbe5a7`, `88d5536`, plus this document.

## Audited and kept

"Before" and "after" are the same for every row below; the column shows the current value.

### CPU

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| Scheduler | Kernel BORE, `CONFIG_MIN_BASE_SLICE_NS=1000000`; sched-ext only with `/var/lib/delay/scx-on` (Settings) | Round 17 measured BORE ahead of scx_lavd on wake-up latency | `kernel/linux-delayos/config`, `scx_loader.service.d/20-delay-hwtier.conf`, `etc/scx_loader.toml` read |
| Tick / preemption | HZ 1000, full preempt (dynamic), `NO_HZ_FULL` without `nohz_full=` | Earlier rounds | config read |
| Governor / EPP | amd-pstate active (mode 3), intel_pstate; power-profiles-daemon balanced; gaming mode: performance governor + EPP, boost on, turbo on, `hwp_dynamic_boost`, `scaling_max_freq` uncapped, all restored | Complete; nothing to add | `delay-gamemode-root` `boost_on`/`boost_off` read |
| X3D / hybrid | `amd_x3d_mode=cache`; while gaming the V-Cache CCD (or the P-cores) for the game, the rest on the other CCD / E-cores | Round 13 measurement | udev rule and `ccd_*` read |
| SMT | Left on | No general gain from switching it off; per-game matter | nothing sets it |
| irqbalance | On; stopped while gaming | Earlier round | `SERVICES` list read |
| Background units | DelayOS's own background units have `Nice=` 10–19 and idle I/O; session slice weight 300, game unit 400 | Complete | `grep Nice=\|IOSched` over all units |
| Timer migration, split lock, autogroup | `kernel.timer_migration=0`, `split_lock_detect=off` + `split_lock_mitigate=0`, autogroup on | Earlier rounds. `timer_migration=0` costs a little battery; accepted there | sysctl file, kernel options read |
| Idle governor | Kernel default (menu) | TEO not measured here; no change without a measurement | config read |
| NUMA balancing | Kernel default (active only with more than one NUMA node) | No effect on single-node desktops | config read |
| Kernel config | Reviewed again; the debug candidates listed in round 14 (`ACPI_DEBUG`, `PM_DEBUG`, …) are already off | No change, so no kernel rebuild | config read |

### GPU

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| NVIDIA module options | `nvidia_drm modeset=1 fbdev=1`, `PreserveVideoMemoryAllocations=1`, `TemporaryFilePath=/var/tmp`, `RMIntrLockingMode=1`; `InitializeSystemMemoryAllocations` left at NVIDIA's default (1) | Complete; the open question from round 14 is settled (security default kept) | `etc/modprobe.d/delay.conf`, `usr/lib/modprobe.d/nvidia.conf` read |
| NVIDIA GSP / power | Open modules (GSP always); suspend/resume/hibernate units; `nvidia-powerd` on laptops; `DynamicPowerManagement=0x02` where needed; runtime PM udev rule | Complete | `delay-gpu-setup` read |
| NVIDIA video decode | `libva-nvidia-driver` installed with the driver | Complete | `delay-gpu-setup` read |
| AMD | amdgpu for SI/CIK; while gaming `power_dpm_force_performance_level=high` + `3D_FULL_SCREEN` profile, restored | Complete | modprobe file, `boost_on` read |
| Intel | Defaults; while gaming the minimum GPU clock is raised to RP1/RPe | Complete | `boost_on` read |
| Shader caches | Mesa 10 GB, NVIDIA 10 GiB with cleanup on, DXVK/VKD3D caches under `~/.cache` outside Steam | Complete | `etc/environment.d/90-delayos.conf` read |
| Vulkan ICD / hybrid GPUs | Mesa device-select; apps marked for the discrete GPU go through switcheroo-control (enabled only with two GPUs); the shell launches through KIO, which honours it | Complete | `delay-gpu-setup`, `DelayShell/AppLaunch.qml` read |
| KWin | `AllowTearing=true`; blur and contrast off; VRR "automatic" and highest refresh rate once per display | Round 17 checked each key against KWin's source | `etc/xdg/kwinrc` read |

### Memory

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| zram / zswap | zstd, 1× RAM (1.5×/2× for small RAM), cap 16 GB, priority 100; zswap off (boot option + udev) | Rounds 5 and 15 | generator config, udev rule read |
| swappiness, page-cluster | 150 with zram (100 without), 0 | Round 5 | sysctl, udev read |
| Dirty limits | 10 % / 3 %, writeback 15 s; slow disks capped per device | Earlier rounds | sysctl, `61-delayos-writeback.rules` read |
| THP | always, `defer+madvise`, `max_ptes_none=409`; khugepaged collapse paused while gaming | Round 6 | tmpfiles, `boost_on` read |
| MGLRU | `enabled=5`, `min_ttl_ms=1000` from 1.5 GB RAM (set after boot) | Round 4 and the 512 MB fix. `5` leaves the page-table walk off; not re-measured | tmpfiles, `delay-hwtier` read |
| Compaction, watermarks, KSM | `compaction_proactiveness=0`, `watermark_boost_factor=0`, `watermark_scale_factor=125`, KSM off | Earlier rounds | sysctl read |
| OOM | systemd-oomd on system and user slices (80 % pressure, swap kill); session slice omitted; kernel OOM by size (`OOMScoreAdjust=0`) | Round 4; extended by the game mark above | slice drop-ins, generator read |
| Page lock, split lock, `max_map_count`, `stat_interval` | 1, off, 2147483642, 10 | Earlier rounds | sysctl read |

### Storage

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| I/O scheduler | NVMe kyber, SATA SSD / eMMC mq-deadline, HDD bfq; `rq_affinity=2` | Earlier rounds; cannot be compared on a VM disk | udev rule read |
| btrfs mount options | `noatime,compress=zstd:1,space_cache=v2,discard=async,commit=120`; Steam libraries uncompressed | Round 13. `commit=120` means up to two minutes of writes that were not fsync'ed can be lost on a power cut (fsync'ed data, such as most save games, is safe); kept as a known trade-off | `calamares/modules/mount.conf` read |
| TRIM | `discard=async` + weekly `fstrim.timer` (covers non-btrfs), paused while gaming | Earlier round | units read |
| journald | 50 MB on disk, 10 MB files, 1 month, no wall; volatile on potato + HDD | Earlier rounds | conf files read |
| Core dumps | 2 GiB each, 1 GiB total | Round 14 | conf files read |
| HDD | No head parking / spin-down; 2 MB read-ahead for an HDD root | Earlier rounds | udev rule, `delay-hwtier` read |

### Network

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| TCP | BBRv3 (kernel default) + fq; fast open, MTU probing, no slow start after idle, `tcp_notsent_lowat` 128 KiB | Round 13 | sysctl, config read |
| Buffers | `rmem_max`/`wmem_max` 16 MiB, `netdev_max_backlog` 4096 | Earlier round | sysctl read |
| Wired NIC | EEE and ASPM off on mains power; coalescing off and busy polling while gaming | Round 15 | `delay-net-latency`, `net_low` read |
| Wi-Fi power saving | Off on mains power, on on battery, off while gaming | Earlier round | `delay-wifi-pm` read |
| Wi-Fi driver options | `iwlmvm power_scheme=1`, ASPM off for MediaTek/Realtek cards | Kept. `power_scheme=1` also keeps Intel cards awake on battery; changing it needs a latency measurement on an Intel card (below) | modprobe file read |
| Wi-Fi background scans | NetworkManager's periodic scan while connected (every two minutes at most) and wpa_supplicant's roaming scan on weak signal stay | **Not changed, and not solvable in configuration**: NetworkManager only stops scanning for a connection locked to one access point, and that cannot be applied to a live connection without reconnecting. Each scan can cost tens of ms of latency | NetworkManager behaviour from its source as I remember it; not re-read, not measured |
| DNS | systemd-resolved, LLMNR off, stale answers served for a day | Earlier round | conf read |

### Boot

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| initramfs | systemd hook, zstd, `delay-boot` hook, `vmd` module; fstab mounts in the initramfs | Rounds 2, 10, 13 | `delay-boot-tune`, hook, `build.sh` read |
| Unit graph | sddm, NetworkManager, bluetooth, irqbalance, ananicy-cpp, power-profiles-daemon, systemd-oomd, rtkit, thermald (Intel only), scx_loader (conditional); cups, avahi, ModemManager, userdbd on demand; `NetworkManager-wait-online`, `ldconfig`, networkd masked; zram swap off the `sysinit` path | Rounds 2, 3, 14, 15 | `build.sh`, `delay-postinstall`, drop-ins read |
| Kernel options | `quiet … nowatchdog nvme_core.default_ps_max_latency_us=0 split_lock_detect=off zswap.enabled=0 mitigations=auto workqueue.power_efficient=false usbhid.*poll=1 audit=0 skew_tick=1` | `mitigations=off` stays opt-in. Unchanged | `delay-postinstall` read |
| Time to desktop | Not re-measured | Needs a VM | — |

### Desktop

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| Idle daemons and RAM | Baloo off, unused kded modules off, empty session at login, one DelayOS autostart entry | Audited on 2026-12-04 (`idle-ram.md` in the session notes) with no changes needed; nothing in the packages list changed that since | `packages.x86_64`, `kded5rc`, `baloofilerc`, `ksmserverrc` read |
| firewalld | Installed, not enabled; DelayOS's nftables unit runs unless the owner enables another firewall | No idle Python daemon | units read |
| Updates | Notification only, off by default; nothing installs by itself | Rule | timers read |

### Gaming

| Item | Current | Why it stays | How verified |
|---|---|---|---|
| GameMode | renice −5, ioprio 0, `pin_cores`, start/end hooks | Round 13 | `etc/gamemode.ini` read |
| Sync primitives | `ntsync` loaded, `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`, fsync fallback | Complete | modules-load, udev, environment read |
| Proton launch environment | `delay-game`: immediate present, Reflex / one queued frame, Wayland, 1 ns timer slack, Anti-Lag, newest upscaler | Round 17 | header of `usr/bin/delay-game` read (the body was not re-read line by line) |
| MangoHud | Hidden until Shift_R+F12, compact, `fps_limit_method=late` | Complete | conf read |
| Background work during games | Timers and package services paused, Fossilize stopped, restored at the end | Round 14 | `SERVICES` list read |
| Limits | nofile 1048576, memlock unlimited, nice −11/−15 | Earlier rounds | `limits.d` read |

## Not done, and why

- **The kernel PKGBUILD** (`kernel/linux-delayos*`) is derived from linux-cachyos and still shows it in places. It was
  outside the settings rename below (a change there means a kernel rebuild); `docs/cachyos/` (removed 2026-12-12) was the record of
  what was studied, including the verbatim upstream copy the licence notice points back to.
- **`iwlmvm power_scheme=1` on battery**, **Wi-Fi background scans**, **idle governor**, **`commit=120`**,
  **MGLRU `enabled=5` vs `7`**: see the rows above. Each needs a measurement on hardware this session does
  not have; none is changed on a guess.
- **Kernel config**: no change, so the kernels do not need a rebuild for this branch.

## To test in the VM

All on a fresh install of the ISO built with this branch merged.

1. `sysctl fs.inotify.max_user_instances` → `1024`.
2. `systemd-tmpfiles --cat-config | grep transparent_hugepage` shows each THP line once, and after boot
   `cat /sys/kernel/mm/transparent_hugepage/{enabled,defrag,khugepaged/max_ptes_none}` → `[always]`,
   `[defer+madvise]`, `409`.
3. `ls /usr/lib/udev/rules.d/50-sata.rules /usr/lib/tmpfiles.d/thp*.conf` → none exist;
   `udevadm verify /usr/lib/udev/rules.d/62-delay-pcie-pm.rules` → no errors.
4. `journalctl -b -p warning | grep -i 'delay-pcie-pm\|62-delay'` → empty (the script runs per SATA port, NVMe
   disk and host bridge at boot; it must stay silent). With the VM's virtual NVMe / SATA disk:
   `cat /sys/class/nvme/nvme*/power/pm_qos_latency_tolerance_us` (if the file exists) → `0`;
   `cat /sys/class/scsi_host/host*/link_power_management_policy` → `max_performance` where supported.
5. Boot time: `systemd-analyze` and `systemd-analyze blame | head` against the previous ISO. The new udev
   rule starts one short `sh` per SATA port; SDDM start must not move outside run-to-run noise.
6. Gaming mode, game unit mark. Start a game through GameMode (or `gamemoderun sleep 600` from an app
   launched from the shell), then:
   - `sudo delay-gamemode-root status` shows a "game unit kept from systemd-oomd" line with a cgroup path;
   - `getfattr -n user.oomd_avoid <that path>` → `"1"`;
   - `stat -c %u <that path>` equals `stat -c %u /sys/fs/cgroup/user.slice/user-UID.slice/user@UID.service`
     (oomd honours the mark only on a cgroup owned by root or by the owner of the session's subtree);
   - end the game: the status line is gone and `getfattr` reports no such attribute.
   - **The check that decides whether the change works** (the attribute being set does not prove oomd reads
     it): with the game unit marked, fill memory from two places at once, one inside the game's unit and one
     in another app unit (for example `systemd-run --user --scope stress-ng --vm 1 --vm-bytes 60% --vm-keep`
     for the other unit, the same started under `gamemoderun` for the game). `journalctl -u systemd-oomd`
     must show the other unit killed first. If oomd kills the game's unit first, the mark is not honoured on
     this systemd version: revert the `oom_avoid_*` part of `delay-gamemode-root` (the rest of the commit is
     independent).
     **Result, 2026-12-07:** no verdict. Three runs; each time the marked game unit was the only candidate
     in oomd's swap-kill log line and was ended. The mark stays as a preference and the docs say "preferred,
     not guaranteed".
7. Gaming mode regression: `delay-gamemode on` / `off` and a GameMode game start/end still restore every
   value (`sudo delay-gamemode-root status` empty afterwards), and `/run/delay-gamemode` has no `oomavoid`
   file left.

## Needs real hardware

- Laptop with NVMe: on battery `pm_qos_latency_tolerance_us` → `100000`, on mains → `0`, both directions on
  plug/unplug; idle power draw before/after (`powertop` or the battery's `power_now`).
- Laptop with a SATA disk: `link_power_management_policy` follows the charger; the disk still works after
  several plug/unplug cycles and after suspend.
- Charger pulled or plugged during a game: ASPM policy, APST and SATA policy match the power source after the
  game ends.
- Out-of-memory with a game running and a browser open: the browser's unit is ended first.
- Intel Wi-Fi: ping jitter with `power_scheme=1` vs the default while `power_save` is off, to decide whether
  the option can go (battery gain).
- Wi-Fi: latency spikes at NetworkManager's scan interval, to decide whether a per-game BSSID lock is worth
  building.

## Additions (requests that arrived after the first pass)

Same method as above: source review and static checks, nothing run. One change; the other requests asked for
things that are already in the tree, which the tables below record with where they are.

### Boot time

No boot log of the current test VM was available to this session, so this is from the unit graph. The
measurement itself is in the test list below (five boots each, before and after).

| Item | Before | After | Why | How verified |
|---|---|---|---|---|
| `lvm2-monitor.service` | Runs at every boot from `sysinit.target`, ordered before `local-fs-pre.target`: one start of `lvm` (scans every block device) in front of the mounts, also without any LVM | Drop-in `lvm2-monitor.service.d/10-delay-ondemand.conf`: `ConditionPathExistsGlob=/sys/block/dm-*`. Runs only when a device-mapper device exists (LVM or LUKS root activated in the initramfs) | The default install is plain btrfs. Volumes activated later are monitored by their own activation (`activation/monitoring = 1`). Expected gain: tens of ms on an SSD, more on an HDD with a cold cache; **not measured** | Unit ordering and the package's `sysinit.target.wants` link are from my memory of Arch's `lvm2` package, not read from an installed system: VM test 8 checks both |
| `NetworkManager-wait-online` | Masked in the image (`build.sh`), so `network-online.target` never waits | same | Already done (round 2). The four units that want `network-online.target` are background jobs, none before the login screen | `build.sh`, units read |
| `systemd-udev-settle` | Wanted only by `delay-autoinstall*` / `delay-winsetup-finalize` (run only for an automatic install) | same | Not on a normal boot | units read |
| initramfs hooks | Calamares `initcpiocfg` with the systemd hook: `lvm2`, `sd-encrypt`, `mdadm_udev` only when the install uses them; no nfs/iscsi/dmraid hooks | same | Already minimal; the fallback image keeps everything on purpose (recovery) | `initcpiocfg.conf`, `delay-postinstall` read |
| Plymouth | Kept | same | It is the boot screen and the hand-over to SDDM; `plymouth-quit-wait` waits for SDDM, it is not a cost (round 14) | — |
| Bluetooth, modem, printing, avahi, userdbd | bluetooth starts only with an adapter; ModemManager, cups, avahi, userdbd are socket/D-Bus/udev activated | same | Already done (rounds 2, 15) | drop-ins read |
| Wi-Fi/Ethernet at login | NetworkManager starts with `multi-user.target` in parallel with SDDM, hostnamed pre-started | same | Nothing network-related was moved later, so nothing to re-test beyond the regression check | units read |
| NVIDIA module load, firmware load, fsck of extra disks | Not visible statically | — | Needs a real PC with `systemd-analyze blame`; fstab holds only the installer's partitions, so no extra-disk fsck by default | — |

### Old / low-spec PC detection

Already exists as the hardware tier ([en/hw-tier.md](en/hw-tier.md)); nothing was added.

| Asked for | What exists | Decision |
|---|---|---|
| Detect RAM, disk type, CPU count, GPU class | `delay-hwtier` (before the login screen, 5–7 ms): RAM, CPUs/cores, GPU kind/vendor/driver/Vulkan, root disk nvme/ssd/hdd, software rendering from `delay-render-detect` → `potato / low / mid / high` | Kept |
| Once, at first boot | Every boot. A PC that gets more RAM or a GPU is back to normal defaults after one restart; a first-boot-only choice would stay wrong | Kept as it is (better than once) |
| Never override the user's choice | Look and animations come from a config layer under the user's own files (`XDG_CONFIG_DIRS`), nothing is written to `~/.config`; system values go to files named `90-delay-tier.conf`, the user's own file names win | Kept |
| Animation level | `tier/low` and `tier/potato` layers (`kdeglobals`, `kwinrc`): shorter or no animations, effects off | Kept |
| zram size / algorithm | Size by RAM (1×, 1.5× under 3 GB, 2× under 1.5 GB); lz4 on potato with ≤ 2 CPUs | Kept |
| I/O scheduler | Per device type by udev (HDD bfq, SATA SSD mq-deadline, NVMe kyber), for every disk, not only the root | Kept |
| scx_lavd profile per tier | sched-ext is off on every tier (BORE measured better, round 17); when the owner turns scx_lavd on, its "Auto" mode adapts to load and power by itself | Rejected: nothing to choose |
| Lite (sway) session as the default on weak PCs | Not automatic. The Plasma session in the potato tier was measured at 2 GB: 729 MB session PSS, no swap at idle. The Lite session has no DelayOS shell (no Control Center, dock, Korean menus), and SDDM offers it for those who want it | Rejected: the default stays the DelayOS shell |
| Log, inspect, revert | Journal line `delay-hwtier: <tier> (<reason>)`; `/usr/lib/delayos/delay-hwtier --print`; `/run/delay/hwtier.env`; `delay-diag`; override with `TIER=` in `/etc/delay/hwtier.conf` or `delay.tier=` | Kept. There is no Settings page for the override; not added (no new UI in this pass) |
| No daemon | One oneshot unit | Kept |

### Android (Waydroid) on demand

Already done in round 18's diet; nothing was changed.

| Fact | State | Where |
|---|---|---|
| In the ISO / installed system | Not installed, in Full as in Lite (about 50 MB of packages saved; no Android image is shipped, it is downloaded on first use) | `profile/packages.x86_64` (comment at "Windows / Android / Linux-distro apps"); `aur-packages.txt` keeps the two helpers only in the medium's package pool (`@pool`) |
| At boot | Nothing. `waydroid-container.service` is never enabled; the Android app starts it with the first app and stops it with the last window; older installs are migrated once by a pacman hook | `waydroid-container.service.d/10-delay.conf`, `76-delay-android-ondemand.hook`, `delay-android-helper` |
| Binder | Built into the kernel (`CONFIG_ANDROID_BINDER_IPC_RUST=y`): no module load, no binderfs mount until the container starts | kernel config |
| Entry point | The Android app reports `installed` / `initialized` and installs with one click | `apps/android/androidback.py` (state only; the QML "설치" page and its translations were not re-read in this pass) |

ISO size, installed size and boot time before/after were not re-measured: the change landed before this audit.

### Kernel ideas (evaluated against `kernel/linux-delayos/config` and the boot options)

No kernel change results from this list, so **no kernel rebuild is requested**.

| Idea | Current | Decision | Reason |
|---|---|---|---|
| `NO_HZ_FULL` + `RCU_NOCB_CPU` | Both built in; no `nohz_full=` / `rcu_nocbs=`; `CONTEXT_TRACKING_USER_FORCE` off, `RCU_NOCB_CPU_DEFAULT_ALL` off | Already as proposed | Without `nohz_full=` user context tracking sits behind a static key and the tick is the normal idle tick. Core isolation in gaming mode: **rejected as a default, not built as opt-in** — `nohz_full=` is boot-time only, and a tickless core only helps a single pinned thread, which a game is not |
| `PREEMPT_DYNAMIC` vs hard `PREEMPT` | `PREEMPT=y` + `PREEMPT_DYNAMIC=y`, default full; `PREEMPT_LAZY` off; no RT | Kept | Dynamic at "full" runs the same code paths (static calls); it only adds the ability to switch at boot |
| `HZ_1000` + `SCHED_HRTICK` | Both on | Kept | — |
| Kernel diet: debug options | `DEBUG_VM`, `DEBUG_LIST`, `DEBUG_PREEMPT`, `DEBUG_MUTEXES`, `DEBUG_SPINLOCK`, `LOCK_STAT`, `DEBUG_OBJECTS`, `KMEMLEAK`, `DEBUG_SG`, `DEBUG_NOTIFIERS`, `ACPI_DEBUG`, `PM_DEBUG` all off. On: `DEBUG_INFO_BTF` (sched-ext/BPF need it), `KPROBES`/`UPROBES`/`DYNAMIC_FTRACE` (BPF, perf; no cost while unused), `DEBUG_WX` and `DEBUG_RODATA_TEST` (one check at boot), `DEBUG_BUGVERBOSE` (file/line in a BUG report) | Kept | Nothing left with a runtime cost |
| Kernel diet: legacy drivers | InfiniBand, ATM, ARCnet, FDDI already off. JFS, HFS, AFFS, NTFS, PCMCIA are modules | Kept | A module that is never loaded costs disk space only; removing them saves a few MB of package and can strand someone's old disk or card |
| `NUMA=n` | `NUMA=y` | Rejected | As the request says |
| Module compression / signing | zstd for all modules, in-kernel decompression; signatures ECDSA + SHA-512, `MODULE_SIG_FORCE` off in this kernel (the anti-cheat kernel has its own config) | Kept | Signature check is once per module load |
| `nowatchdog` / `nmi_watchdog=0` | `nowatchdog` on the command line, `kernel.nmi_watchdog=0`, watchdog modules blacklisted | Already there | — |
| `tsc=reliable`, `clocksource=tsc` | Not set | Rejected | Breaks PCs with an unstable TSC; the kernel picks TSC when it is stable |
| `pcie_aspm=off` | Not on the command line; ASPM policy "performance" at runtime on mains power and in gaming mode, firmware's choice on battery | Rejected as a boot option | The runtime policy gives the same links-awake state without the laptop battery cost |
| `processor.max_cstate=1` | Not set | Rejected, also as opt-in | Deep C-states are what lets the other cores boost; limiting them lowers single-thread clocks on Ryzen and Intel (rule since round 14: no C-state limits) |
| AutoFDO / Propeller / BOLT | PKGBUILD switches `_autofdo`, `_propeller` exist, off; `delay-kprofile` collects a profile on a real PC | Not doable now | Needs an LBR/branch profile from real hardware under a game-like load; a VM has no LBR, and round 14's VM profile was within noise |
| Per-generation kernels (Alder/Raptor/Arrow Lake, Zen 3) | generic, v3, v4, znver4, znver5 | Rejected | `-march` beyond the ISA level changes little in kernel code (it uses almost no vector code); each flavour is another kernel + NVIDIA module + Secure Boot signing + test |

### Added VM tests

8. `lvm2-monitor`: on the default (btrfs, no LVM) install, `systemctl status lvm2-monitor` → "condition unmet"
   (skipped), `systemd-analyze verify lvm2-monitor.service` clean, and `systemctl cat lvm2-monitor` shows the
   stock unit ordered `Before=local-fs-pre.target` (if it is not on that path, the drop-in is harmless but gains
   nothing). If an encrypted or LVM install is tested: the unit runs (`active (exited)`).
9. Boot time, five boots each, alternating old ISO / new ISO (or the same install with and without the drop-in):
   `systemd-analyze`, `systemd-analyze blame | head -20`, `systemd-analyze critical-chain sddm.service`; record
   the medians per unit. Wi-Fi/Ethernet connected at the login screen, suspend/resume, the installer and a
   Secure Boot start still work.
10. Hardware tier at 2 GB, 4 GB and 8 GB+ RAM, and with an HDD-type vs SSD-type virtual disk:
    `/usr/lib/delayos/delay-hwtier --print` → potato (≤ 4.5 GB), low (≤ 8.5 GB or HDD root), mid/high above;
    `journalctl -b -u delay-hwtier` has the reason line; `zramctl` shows the size rule (and lz4 with 2 vCPUs);
    `cat /sys/block/*/queue/scheduler` per disk type; a value changed in Settings (animation speed) survives a
    reboot on a potato VM; `TIER=high` in `/etc/delay/hwtier.conf` wins after a reboot.
11. Android: on the fresh install `pacman -Q waydroid` → not found, `systemctl is-enabled waydroid-container`
    → not found, no binder mount (`findmnt -t binder` empty). Open the Android app: it shows the install state in
    Korean and in English; install from it, start an app, close it → the container stops; reboot →
    `systemctl is-active waydroid-container` is inactive until an Android app is opened.

## Own names for the inherited tuning files

About 35 files in `delayos-settings-base` had come from CachyOS-Settings (GPL-3.0) with their names, and most
with their comments. Every one was compared with the upstream copy (former docs/cachyos, removed),
then renamed, rewritten in our own words, and its values kept only with a reason of our own. Origins and
licences are listed in `/usr/share/licenses/delayos-settings-base/NOTICE`; the GPL header of the oomd
generator names the original copyright holder again (it had been replaced by "DelayOS").

Upgrades: all old names are files of the same package, so pacman removes them when the new package no longer
has them. No cleanup hook is needed (an `/etc` file the user edited is left as `.pacsave`, which nothing reads).

| Old name | New name | Values | Why |
|---|---|---|---|
| `sysctl.d/70-delayos-settings.conf` | `sysctl.d/70-delayos-base.conf` | Kept: swappiness 100, vfs_cache_pressure 50, dirty 3/10 %, page-cluster 0, nmi_watchdog 0, printk 3 3 3 3, sysrq 244, netdev_max_backlog 4096. **Dropped:** `fs.file-max = 2097152` (systemd already sets the maximum at boot, this line lowered it), `kernel.unprivileged_userns_clone` (the key does not exist in our kernels). **Changed:** `kernel.kptr_restrict` 2 → 1 | Each kept value has its reason in the file (zram swap, launcher file walks, download stalls). kptr 1 still hides addresses from users but lets root's perf/bpftrace/sched-ext tools resolve symbols |
| `tmpfiles.d/coredump.conf` | `tmpfiles.d/delayos-coredump.conf` | 3 days kept | A crashing game leaves a dump per start |
| `modprobe.d/amdgpu.conf`, `blacklist.conf`, `nvidia.conf` | `delayos-amdgpu.conf`, `delayos-watchdog.conf`, `delayos-nvidia.conf` | Kept | amdgpu for SI/CIK cards is the only way to Vulkan; no watchdog is fed on a desktop |
| `modules-load.d/ntsync.conf` | `delayos-ntsync.conf` | Kept | Proton uses /dev/ntsync |
| `30-zram.rules` | `30-delayos-zram.rules` | swappiness 150, zswap off: kept | zram swap-in is a decompression, a dropped file page is a disk read |
| `60-ioschedulers.rules` | `60-delayos-iosched.rules` | bfq / mq-deadline / kyber, rq_affinity 2: kept | Per disk type, reasons in the file |
| `61-writeback-limits.rules` | `61-delayos-writeback.rules` | Kept (256 MB / 16 MB caps) | Already reworked in earlier rounds; inherited comment paragraph rewritten |
| `69-hdparm.rules` | `69-delayos-hdd.rules` | Kept | No spin-up waits |
| `71-nvidia.rules` | `71-delayos-nvidia-pm.rules` | Kept | Hybrid laptops: the dGPU can power down |
| `99-cpu-dma-latency.rules` | `70-delayos-cpu-dma-latency.rules` | Kept | DelayOS users are in `audio` (installer `users.conf`); DAWs hold this device |
| `40-hpet-permissions.rules` | **dropped** | | `/dev/hpet` for the audio group: only very old sequencers use it |
| `20-audio-pm.rules` + `usr/lib/udev/audio-pm-ctl` (bash) | `62-delay-audio-pm.rules` + `usr/lib/delayos/delay-audio-pm` (sh, own code, same pattern as delay-wifi-pm) | Power save 0 on mains; on battery the saved value comes back. **Changed:** no invented "10" when nothing was saved, and a value the user set on battery is left alone | Tested under dash with a fake /sys: mains → 0 and saved, repeat is a no-op, battery → saved value, desktop → 0 |
| `system.conf.d/00-timeout.conf`, `10-limits.conf` | `system.conf.d/20-delayos.conf` | `DefaultTimeoutStopSec=10s` kept. **Dropped:** `DefaultLimitNOFILE=2048:2097152` | No DelayOS service needs more than systemd's 1024:524288, and a soft limit of 2048 has no reason; sessions get their limit from `limits.d/99-delay-gaming.conf` |
| `user.conf.d/00-timeout.conf`, `10-limits.conf` | `user.conf.d/20-delayos.conf` | Both kept (10 s, `1024:1048576`) | Games started by the user manager get the same hard limit as login shells (esync) |
| `journald.conf.d/00-journal-size.conf` | `05-delayos-size.conf` | 50M kept | |
| `system.slice.d/10-oomd-per-slice-defaults.conf`, generator output of the same name | `10-delayos-oomd.conf` (both) | Kept | oomd acts before a freeze |
| `user@.service.d/delegate.conf` | `10-delayos-delegate.conf` | Kept | Gaming mode's `AllowedCPUs=`/`CPUWeight=` need cpuset/cpu in the user tree |
| `session.slice.d/10-ignore-session-slice.conf` | `10-delayos-oomd-omit.conf` | Kept | oomd must not kill KWin/Plasma |
| `rtkit-daemon.service.d/override.conf` | `10-delayos-log.conf` | Kept | Debug lines out of the 50 MB journal |
| `NetworkManager/conf.d/dns.conf` | `10-delayos-dns.conf` | Kept | The DNS choice in Settings is a resolved drop-in |
| `limits.d/20-audio.conf` | `20-delayos-audio.conf` | Kept | rtprio for PipeWire's FIFO threads |
| `usr/bin/game-performance` | `usr/bin/delay-game-power` (own code) | powerprofilesctl only (tlp is not shipped); the game now starts even without power-profiles-daemon (the old script exited 1); inhibits idle and sleep, no longer shutdown; `DELAY_GAME_SCREENSAVER=1` replaces `GAME_PERFORMANCE_SCREENSAVER_ON` | Only `delay-game` calls it (GameMode off) |
| `timesyncd.conf.d/10-timesyncd.conf` | **dropped** | | Another project's choice of NTP servers (Cloudflare, Google); Arch's pool servers are systemd's built-in fallback |
| `xswap-generator`, `systemd-zram-setup@.service.d/xswap.conf` | **dropped** | | For a kernel feature (xswap) our kernels do not have |
| `usr/bin/pci-latency`, `pci-latency.service` | **dropped** | | Never enabled; the PCI latency timer does nothing on PCIe |
| `usr/bin/topmem`, `kerver`, `zink-run`, `dlss-swapper`, `dlss-swapper-dll` | **dropped** | | Nothing calls them; `topmem` needs lua-luv, which is not installed; DLSS is handled by `delay-game` |
| `xorg.conf.d/20-touchpad.conf` | **dropped** | | Xorg only; the session is Wayland |

Also: "CachyOS default" / "same as CachyOS" comments in `99-delay-performance.conf` and `baloofilerc` now give
the reason itself. `conflicts=('cachyos-settings')` stays (both packages would set the same keys).

Static checks: `bash -n` / `dash -n` on every changed script, `bash -n profile/profiledef.sh`, and a repository
grep for every old name (only `docs/cachyos`, `docs/bughunt` and `docs/reports`, the historical records, still
have them).

### VM tests for the rename

12. Before/after on g2: with the old image `sysctl -a 2>/dev/null | sort > /tmp/before`, with the new one
    `> /tmp/after`, then `diff`. Expected differences only: `fs.file-max` (larger, systemd's value) and
    `kernel.kptr_restrict` (2 → 1); addresses/counters that change by themselves aside.
    `systemd-analyze cat-config sysctl.d | grep -c 70-delayos-settings` → 0.
13. udev values: `cat /sys/block/*/queue/scheduler` (bfq/mq-deadline/kyber per disk type) and
    `queue/rq_affinity` = 2; `sysctl vm.swappiness` = 150 and `/sys/module/zswap/parameters/enabled` = N after
    zram is up; `cat /sys/module/snd_hda_intel/parameters/power_save` = 0 on a VM/desktop (and `udevadm test`
    of the sound card shows `delay-audio-pm`); `ls -l /dev/cpu_dma_latency` → `root audio 0660`;
    `udevadm verify` (or `journalctl -b -u systemd-udevd -p warning`) has no complaint about a `*delayos*` rule.
14. systemd: `systemctl show -p DefaultTimeoutStopUSec -p DefaultLimitNOFILE -p DefaultLimitNOFILESoft` → 10s,
    524288, 1024; `systemctl --user show` the same → 10s, 1048576, 1024; `ulimit -Hn` in Konsole → 1048576;
    `journalctl --disk-usage` stays under 50M; `systemctl --user cat app.slice` shows `10-delayos-oomd.conf`;
    `cat /sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/cgroup.controllers` contains cpuset;
    `timedatectl timesync-status` shows a server and `timedatectl` says "synchronized: yes".
15. Upgrade from the previous package (`pacman -U` over an installed older image): none of the old names is
    left (`ls /usr/lib/udev/rules.d/{20-audio-pm,30-zram,60-ioschedulers,69-hdparm,71-nvidia}.rules
    /usr/lib/sysctl.d/70-delayos-settings.conf /usr/bin/game-performance` → all "No such file"), no failed
    unit, `/usr/share/licenses/delayos-settings-base/NOTICE` exists.
16. `DELAY_GAMEMODE=0 DELAY_GAME_DRYRUN=1 delay-game true` prints a command starting with `delay-game-power`;
    `DELAY_GAMEMODE=0 delay-game sleep 20 &` then `powerprofilesctl get` → performance, and the earlier profile
    again after it ends; `systemd-inhibit --list` shows delay-game-power meanwhile. A Steam game with
    `delay-game %command%` still starts (GameMode on, the default).

## Apps (capture tool, Settings, Store, Files, Notepad, Calculator, Task Manager, Drivers, Android, DelayStrap, shell)

How this was audited: the shared start-up code (`apps/common/delayapp.py`, `prefork.py`, `lean.py`, `instance.py`,
`delay-cache-build`), every launcher in `/usr/bin/delay-*`, and the capture tool (`apps/snip`) were read in
full. The other apps (about 35,000 lines of Python and QML) and the plasmoids were searched for the patterns
that cost time or CPU: repeating timers, `time.sleep`, synchronous `subprocess` calls, module-level imports,
QML built without `Loader`. Nothing was measured here (no session on the build host); the numbers come from g2
(tests 17–19).

### What every app already has (kept)

| Item | State | Why it stays |
|---|---|---|
| Interpreter start | `#!/usr/bin/python3 -IS`; `site` is loaded only when the app really starts in this process | No user site-packages scan, no environment influence |
| PySide6 import | One pre-started interpreter per session (`prefork.py`) forks the app with Qt loaded; off on the potato tier and when under 10 % of RAM is free | The import was about a third of every start |
| Bytecode | `.pyc` (checked-hash) and `.qmlc`/`.jsc` built on the installed system by `delay-cache-build` (pacman hook and image build) | /usr is read-only for users: nothing would be cached otherwise |
| Second start | `instance.forward()` in the launcher, before Qt is imported: Capture, Notepad, Settings, Store, Task Manager, Drivers, Android, DelayStrap, Welcome, Game controls. Files and Calculator open a new window each time by design | A second start costs a few ms |
| Heavy imports | `delayapp.lazy()` (json, subprocess, …), warmed in a thread 0.5 s after the first frame; the Store's backend module is imported after the first frame | Not on the way to the first frame |
| Theme changes | `QFileSystemWatcher` on kdeglobals, one debounce timer | No polling |
| Hidden window | `lean.py`: listeners stop (Task Manager stops sampling), Python and C heap trimmed after 3 s, graphics memory given back when RAM is short | No CPU and less RAM while not visible |
| Icons, thumbnails | Looked up in a thread that starts after the first frame; QML loads plain file URLs | No work before the first frame, no GIL deadlock |
| Work off the UI thread | Every synchronous `subprocess.run` found (pacman, systemctl, lspci, iw, flatpak, gpg, 7z) runs in a worker thread or in the helper process behind `sys.call(..., callback)` | Checked call site by call site |
| Timers | Repeating timers found: caret blink (only with focus), rubber-band auto-scroll (only while dragging), volume slider writer (only while pressed), the minute tick of the clock/lock screen, DelayEngine's 1 s "did the launch die" check (only while its dialog is up), Welcome's four 250 ms ticks that build the next pages. `krunner-shim` leaves after 60 s idle | None of them runs in an idle, unfocused app. No polling to replace |
| Pages | Settings (44 QML files), Store, DelayStrap, Task Manager, Welcome build their pages through `Loader`s on first use | Only the first page is built before the window shows |
| Shell plasmoids (dock, start, top bar, control center, calendar, clipboard, command bar, status) | No polling timer and no `DataSource` polling; the calendar ticks once a minute while it is open | Event-driven already |

### Capture tool path

`Print` / `Win+Shift+S` → kglobalaccel → `delay-snip` → hand-over to the pre-started interpreter → `spectacle -b -n -f`
writes the frozen screen to `$XDG_RUNTIME_DIR` (memory) → the overlay loads it (only the PNG header is read in
Python) → on release `crop()` writes the crop uncompressed → the editor shows → a thread puts the image on the
clipboard and writes the copy under Pictures › Screenshots. Closing the editor (or Esc in the overlay) ends
the process and deletes the temporary files; nothing of the tool stays resident (the pre-started interpreter is
shared by all apps and is not part of it).

| Item | Before | After | Why | How verified |
|---|---|---|---|---|
| PNG level of the automatic copy (`publish()`, `autoSave()`) | Qt default (zlib level 6) | zlib level 3 (`AUTO_PNG_QUALITY = 65`) | The file is written after every snip; level 3 is roughly twice as fast for a file a few percent larger, same pixels. "Save as" keeps the default | Qt's mapping `(100 - quality) * 9 / 91` checked by hand; time and size to be measured (test 18) |
| Store: `gzip`, `xml.etree.ElementTree` | Imported with the Store backend module | Imported inside `_parse()`, the only user (index rebuild after AppStream data changed) | Two imports less on the first backend call of every Store start | Both names are used only in `_parse()` (grep) |

Considered and left:

- **Taking the screen through KWin's ScreenShot2 interface directly** (no Spectacle start, no PNG encode and
  decode): KWin authorises callers by their executable and desktop file; our app is `/usr/bin/python3`, and
  allowing that interpreter would allow every Python script to take screenshots. Spectacle stays the grabber.
  Its share of the hotkey-to-overlay time is measured in test 18.
- **Pre-encoded PNG on the clipboard** (encode once in the thread for file and clipboard): on Wayland Qt
  re-encodes from the QImage whenever the clipboard holds one, so this needs a PNG-only clipboard entry, which
  drops the other image formats Qt offers today. Behaviour change, not done.
- **Decoding the frozen screen in a thread for `crop()`**: whether PySide6 releases the GIL in `QImage(path)`
  could not be checked here; without that the overlay would stall instead of the crop.
- **`Win+PrtScn`** (`delay-screenshot-full`): one bash, `xdg-user-dir`, `date`, then Spectacle. Nothing to gain
  next to the Spectacle start.
- **The installer** (Calamares with DelayOS modules) runs once per PC and was not profiled.

### VM tests for the apps (g2, as the logged-in user)

`B=/usr/share/delayos/apps/_bench/uibench.py`

17. Start time per app, warm and cold, 5 runs each (median/min/max):
    `python3 $B launch -n 5 -- delay-calc` and `python3 $B launch -n 5 --cold -- delay-calc`; the same for
    `delay-snip --app`, `delay-settings`, `delay-store`, `delay-files`, `delay-notepad`, `delay-taskmanager`,
    `delay-drivers`, `delay-android-apps`, `delay-strap`. Record the table in this file. Second start of a
    single-instance app: `python3 $B cmd -n 5 -- delay-settings` while Settings is open (a few ms expected).
18. Capture tool: `python3 $B cmd -n 5 -- spectacle -b -n -f -o /run/user/1000/t.png` (Spectacle's share) and
    `ls -l` of that file; `python3 $B launch -n 5 -- delay-snip` (hotkey to overlay, includes Spectacle).
    Snip a region and the full screen (`delay-snip --full`): the file appears under Pictures › Screenshots,
    opens in Gwenview, and pastes into Notepad/Firefox; note the size of a full-screen file (before this
    change about 5–10 % smaller). After closing the editor: `pgrep -af delay-snip` prints nothing and
    `ls /run/user/1000/delay-snip-*` finds nothing.
19. Idle cost, each app open and untouched for 30 s, then minimised for 30 s:
    `python3 $B idle -t 30 delay-settings delay-store delay-files delay-notepad delay-calc delay-taskmanager plasmashell kwin_wayland`
    → CPU %, wake-ups/s, RSS/PSS per process. Expected: about 0 % and near-zero wake-ups for everything except
    Task Manager while visible; Task Manager about 0 % while minimised. Store: open it after
    `touch /usr/share/swcatalog/xml/*` (as root) → the index rebuilds and the app list fills (the moved imports).

## Full test of ISO 2026.12.06.1 (2026-12-07)

VMware Workstation on a Ryzen 9 9950X3D host; guests with 4 vCPUs. Global ISO: full test. Korean ISO: install,
first start, input method, Korean texts, Korean packages. The fixes found here are in the final rebuild.

| Check | Result |
|---|---|
| Online install, UEFI + Secure Boot, Full (6 GB) | 7.5 min; Secure Boot on; 0 failed system and user units; 4.8 GB on disk, 1168 packages |
| Offline install, UEFI + Secure Boot, Full (no network) | 7.5 min; Secure Boot on; Wine, Proton and Steam from the medium; 0 failed units; 4.6 GB |
| Boot, 6 starts (6 GB, HDD-type disk) | median 3.12 s to the login screen target; sddm +94 to 111 ms |
| Upgrade from the previous test ISO (r18c) | 15 checks pass, 0 failed units, boot 3.20 s before and 3.23 s after |
| Tests 1–5, 8, 11–14, 16–19 of this file | pass (16: VMware offers no "performance" power profile, so the switch could not be seen) |
| Test 6, game unit mark | set and removed as designed; no verdict on oomd's choice (see test 6) |
| Idle, whole system | 0.1 % CPU, about 1.3 GB RAM used |
| Tier, 2 GB + HDD-type disk | potato; zram 2.9 GB zstd; animations off; 945 MB used; boot 3.9 s; apps 235 ms |
| Tier, 6 GB + HDD-type disk | low; zram 5.8 GB; animation factor 0.15; bfq |
| Tier, 8 GB + SSD-type disk | low (RAM 7926 MB, 4 CPUs); zram 7.7 GB; mq-deadline; boot 4.5 s |
| Welcome | browser choice installed Firefox and made it the default |
| Android | not installed before; set-up downloads 1.04 GB; F-Droid opens in its own window; closing the last Android window stops the container (RAM used 2.9 → 1.4 GB) |
| Suspend | enters, wakes on a key, lock screen, network back. VMware only: the guest clock runs on during s2idle, so more than 3 minutes asleep trips systemd's service watchdogs; RTC wake does not work. Needs real hardware |
| initramfs | zstd default kept: 18.3 MB, unpacked in 59 ms at boot. `-19`: 15.4 MB; lz4 `-9`: 21.4 MB; lz4: 26.3 MB |

App start, first frame, ms (6 GB guest, 5 warm starts median / 3 cold starts):

| App | Warm | Cold |
|---|---|---|
| Calculator | 168 | 259–263 |
| Capture tool (window) | 189 | 328–331 |
| Settings | 222 | 424–432 |
| Store | 235 | 399–412 |
| Files | 216 | 364–366 |
| Notepad | 206 | 353–360 |
| Task Manager | 183 | 288–296 |
| Drivers | 204 | 368–386 |
| Android apps | 196 | 348–353 |
| DelayStrap | 204 | 365–374 |
| Settings, second start (already open) | 6.6 | |

Defects found and fixed: window size and maximised state lost after a restart; Korean names in an English
session (accent colours, wallpapers, key-mapping label, Android app names, anti-cheat boot entry); Android
texts that promised Google Play and 450–900 MB; pages and toolbars that clipped at the minimum window width
(Settings, Store, Task Manager, Notepad); no search result for "animation"; "Version: rolling" in 정보;
the bpftune row that pointed to another distribution's repositories (removed).

Known limit: a window's position comes back within a session, not after a logout (KWin keeps "remember"
values in memory only, and a Wayland app cannot place itself).

### Korean ISO subset and the last fixes (2026-12-07)

- Korean ISO: UEFI + Secure Boot install 7.5 min, 0 failed units; ko_KR locale, Asia/Seoul, fcitx5-hangul; Hangul typed in Notepad and the Start menu search (Right Alt / 한영 toggles); every Settings page and app in Korean, no QML errors; Start menu default "grid" present.
- Boot entry of anti-cheat mode follows the system language ("DelayOS (Anti-Cheat Mode)" on Global); booted once on 7.3.7-2-delayos-eac with Secure Boot on, taint 0, 0 failed units.
- Settings › About shows the release ("2026.12.07.0216 (ISO 2026.12.06.1)") instead of "rolling".
- Settings › Tools no longer lists bpftune; the page names no foreign repository.
- Settings (minimum 1000 px) and Store (minimum 1080 px) fit 1366×768 and 1280×720 at 100 %.
- Final ISOs (ffb0b60): Global and Korean installed fresh with Secure Boot (7.4 min, 0 failed units), About shows "2026.12.07.0604 (ISO 2026.12.06.1)", Tools page in English without bpftune, Korean anti-cheat entry "DelayOS (안티치트 모드)".
