# Input and display latency settings

This is the list of what DelayOS turns on to reduce the delay from input to screen, and what was reviewed but not turned on.
Criteria: there must be a measurable gain (anything at the 0.001 ms level or inside the noise is excluded), and it must not hurt
security or the boost behavior of Ryzen X3D. Things only one game needs go to that game only (`delay-game`, gaming mode
`delay-gamemode`); only things that always help are applied system-wide.

Sources: theyareonit/linux-gaming-optimization, LinuxNext "Low Latency Gaming on Linux", and the low latency gaming guide on
r/linux_gaming. Each item was not copied as is but re-verified against the DelayOS kernel (7.3.x, PREEMPT full, 1000 Hz, BORE,
sched-ext) and KWin 6.

## Measurements (VMware VM, 4 vCPU, 2 other VMs running on the same host)

| | Before | After (kernel options applied) |
|---|---|---|
| cyclictest SCHED_FIFO 90, 1 ms, 30 s: average | 299–337 µs | 255–276 µs |
| cyclictest maximum | 885 ms (host paused the VM) | 1.1–11 ms |
| hackbench 512 B × 4000 × 8 groups (3 runs) | 9.3–11.5 s | 8.4–12.8 s |
| `getppid` 300,000 times (Python) | 96.1 ms | 94.9 ms |

Latency numbers inside a VM are dominated by host scheduling (maximums jump to hundreds of ms). The table above only confirms
that "the options broke nothing"; the size of the gain was judged from the hardware reasoning below. Items such as C-states,
polling interval, and NIC interrupts cannot be measured in a VM at all.

## What was applied

| Item | Where | Rationale / expected gain |
|---|---|---|
| `workqueue.power_efficient=false` | Kernel option (`delay-postinstall`; for existing installs `delayos-settings-base`) | Per-CPU workqueues stay per-CPU: no cache misses and wake-up latency from work migrating to other cores. linux-delayos is built without `CONFIG_WQ_POWER_EFFICIENT_DEFAULT` (round 18 config), so there the option only states the default; it matters on a kernel built with it (the parameter was `Y` in the VM on the earlier build) |
| `usbhid.mousepoll=1 kbpoll=1 jspoll=1` | Kernel option | usbhid is built into the kernel (`CONFIG_USB_HID=y`), so this must be a kernel option. Verified in the 7.3.6 source (`drivers/hid/usbhid/hid-core.c` `usbhid_start`, `usb_fill_int_urb`): the value replaces the endpoint's bInterval and is interpreted as ms on **full-speed** devices (1 = 1 ms = 1000 Hz) and as an exponent on **high-speed/SuperSpeed** devices (1 → 2^0 microframes = 125 µs = 8000 Hz). So no device gets slower: full-speed keyboards, pads, and ordinary mice that asked for 8 ms (125 Hz) get 1 ms (3.5 ms shorter on average, 7 ms in the worst case); high-speed devices that asked for 1 ms are polled by the host every 125 µs (a report is fetched as soon as it is ready, up to 0.44 ms shorter on average); 8 kHz mice (bInterval 1) stay as they are |
| Kernel auditing | Kernel default | New installs leave the audit parameter unset so NetworkManager can open the audit socket on suspend. |
| USB HID autosuspend off | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` | A suspended HID device needs a remote wakeup + port resume (several ms) before its first input. Only keyboards, mice, and pads get `power/control=on` (confirmed in the VM) |
| Immediate presentation for games only (`MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`) | `delay-game` | Removes a 1–2 frame vsync queue. Together with KWin's "Allow tearing in full screen" (`kwinrc AllowTearing=true`, already the default), finished frames go out immediately. Not applied system-wide because desktop apps would tear. Turn off with `present_mode=fifo`. Not set inside gamescope |
| NVIDIA: `__GL_MaxFramesAllowed=1`, Reflex (`PROTON_ENABLE_NVAPI=1`, `DXVK_ENABLE_NVAPI=1`) | `delay-game` (only when the NVIDIA driver is present) | GL queue of 1 frame; D3D11/12 games use Reflex through dxvk-nvapi |
| Frame limit `fps_cap=N` → `DXVK_FRAME_RATE`, `VKD3D_FRAME_RATE` | `delay-game` | When capping a few fps below the refresh rate on VRR, uses DXVK/VKD3D-Proton's own limiter instead of MangoHud's sleep method (more even frame pacing) |
| `PROTON_ENABLE_WAYLAND=1` | Off by default. `delay-game` sets it only with `proton_wayland=1` in `gaming.conf` (or `DELAY_PROTON_WAYLAND=1`); inside gamescope not set unless `--expose-wayland` is present | Bypasses XWayland. **Experimental.** From proton-delayos 11.0.3-2 the Wayland driver (`winewayland`, 64- and 32-bit) is in the package and the `proton` script reads the variable (it drops `DISPLAY` and sets `WINE_USE_EGL=1`). Checked 12-26 (RTX 4060, Plasma): Wine's notepad opens as a Wayland window, 64- and 32-bit. Cyberpunk 2077: the launcher and the game window did not appear on screen (the process ran with the driver loaded). That is why it is not on by default. The package before (11.0.3-1) had no driver and the variable did nothing |
| `SDL_VIDEODRIVER=wayland,x11` | `delay-game` (not set inside gamescope, as above: so the game does not open on the desktop outside gamescope) | SDL2 games use Wayland, falling back to X11. A bare `wayland` breaks some SDL2 games. SDL3 prefers Wayland natively |
| Timer slack 1 ns | `delay-game` (`/proc/<pid>/timerslack_ns`, inherited by fork/exec) | Default is 50 µs. Frame limiters and sleeps wake at the requested time (0 means "use the default", hence 1) |
| gamescope preset `--immediate-flips --force-grab-cursor` | `delay-game` (only when gamescope is on) | gamescope waits for vblank by default, adding up to 1 frame. Not used by default (an optional setting only for games tied to the refresh rate) |
| `WINEDEBUG=-all` | `etc/environment.d/90-delayos.conf` | A Wine-only variable, so other apps are unaffected. Removes fixme logging that was printed in the hot path of some games |
| PipeWire quantum cap 512 (10.7 ms at 48 kHz) | `delay-gamemode` (gaming mode; adjust with `audio_quantum=`, off if 0) | Only lowers `clock.max-quantum` to 512 (not forced). pipewire-pulse games request 20–40 ms buffers, so a graph that ran at 1024 (21.3 ms) now runs at 512, and PipeWire/JACK games that request 256 or 128 directly run at exactly that value. The old `clock.force-quantum 256` pinned browsers, voice chat, and Bluetooth to 5.3 ms as well and also ignored PipeWire's floors (VM 1024, values the user set in pipewire.conf.d): in the VM, pulse program underruns per 15 s were 256=197, 512=54–91, 1024=7–29 (the virtual HDA itself had 34 at any value). PCs (including VMs) whose floor is above 512 are left alone. Turning it off restores the original cap. With `audio_quantum=256` the cap is 256 |
| Mouse acceleration flat | `delay-gamemode` (turn off with `mouse_flat=0`) | Only mice that were "adaptive" are set to flat via KWin D-Bus, and turning it off reverts (confirmed in the VM). Raw-input games are unaffected anyway |
| NIC interrupt coalescing 0, EEE off | `delay-gamemode-root` + `ethtool` package | Received packets are gathered for rx-usecs (usually 20–100 µs, more if adaptive) before an interrupt; EEE costs 16–30 µs on wake. Previous values are saved and restored exactly. Unsupported drivers (Wi-Fi, vmxnet3) are skipped |
| irqbalance paused | `delay-gamemode-root` | Its rebalancing every 10 seconds moves GPU/USB/NIC interrupts to other cores during a game (cold cache, long frames). Keeps the current placement while gaming mode is on and restarts when it is turned off (confirmed in the VM) |
| USB audio autosuspend off (round 18) | `usr/lib/udev/rules.d/50-delay-usb-hid-pm.rules` (class 01) | A USB headset, dongle, DAC or microphone was suspended once its microphone closed: the next voice-chat key press or call first waited for a USB resume (tens of ms; some headsets click or drop out when they wake) |
| Live system = installed system (round 18) | `build.sh` `LIVE_OPTS`, `thermald` link | The live USB boots with the same latency options as the installed system (`usbhid.*poll=1`, `nvme_core.default_ps_max_latency_us=0`, `workqueue.power_efficient=false`) and runs thermald too. thermald now starts on Intel CPUs only (drop-in `thermald.service.d/10-delay-intel.conf`; on AMD it exited with an error and showed as a failed unit) |
| PCIe ASPM off on mains, live and installed (round 18) | `usr/lib/delayos/delay-pcie-pm`, `62-delay-pcie-pm.rules` | GPU, NVMe, USB and sound links no longer sleep between transfers (an L1 exit is 2–100+ µs), and broken ASPM (AER error floods, NVMe/NIC drop-outs) is out of the picture. Battery: firmware default |
| `skew_tick=1`, `kernel.timer_migration=0`, `rq_affinity=2` (round 18) | kernel options, `99-delay-performance.conf`, `60-delayos-iosched.rules` | Per-CPU ticks offset (less jiffies-lock contention), timers stay on their own CPU (not handed to a game core), I/O completes on the submitting CPU |
| Wired Xbox pads (xpad) never autosuspend (round 18) | `50-delay-usb-hid-pm.rules` | xpad devices are vendor class ff, not HID: the HID rule missed them |
| NVIDIA `NVreg_TemporaryFilePath=/var/tmp` (round 18, stability) | `etc/modprobe.d/delay.conf` | VRAM is saved to disk at suspend instead of to the RAM-backed /tmp (16 GB on an RTX 5080: suspend failed or woke black when RAM was short) |

## Already present (only verified)

| Item | Status |
|---|---|
| `nowatchdog`, iTCO_wdt/sp5100_tco/wdat_wdt blacklist, `kernel.nmi_watchdog=0` | Present |
| `split_lock_detect=off` | Present |
| PREEMPT full, 1000 Hz | Kernel config (`preempt=full` not needed) |
| ntsync module loaded at boot, `/dev/ntsync` 0666, `PROTON_USE_NTSYNC=1`/`PROTON_ENABLE_NTSYNC=1` | Present (confirmed in the VM) |
| Kernel BORE scheduler, no sched-ext by default (round 17: lower wake-up latency than scx_lavd, measured); gaming mode no longer switches the scheduler | Present (scx_lavd/bpfland are an experimental opt-in in Settings) |
| amd_pstate active + EPP/governor performance in gaming mode, restored when turned off | Present |
| X3D `amd_x3d_vcache` = cache (udev, gaming mode) + gamemode's V-Cache core pinning (`pin_cores=yes`) | Present |
| AMD GPU `power_dpm_force_performance_level=high` only while gaming | Present (gamemode.ini + restore) |
| clocksource tsc, lazy RCU off (`CONFIG_RCU_LAZY_DEFAULT_OFF=y`), KSM off | Verified |
| THP always + defrag `defer+madvise`, MGLRU `min_ttl_ms=1000`, `compaction_proactiveness=0`, `watermark_boost_factor=0`, `max_map_count=2147483642`, zram + swappiness 150 | Verified |
| `tcp_fastopen=3`, BBRv3 + fq, Wi-Fi power saving off (when plugged in) | Verified |
| KWin `AllowTearing=true`, effects such as blur disabled in gaming mode, compositing bypass for full-screen windows | Present |
| baloo/PackageKit/fwupd/snapper/man-db timers paused, ananicy-cpp, gamemode renice | Present |
| rtkit, 10 GB shader cache, Mesa default GPL (RADV) | Present |

## What was not applied

| Item | Reason |
|---|---|
| `mitigations=off` | Security. Prohibited as a default |
| `processor.max_cstate=0`, `idle=poll`, pinning `cpu_dma_latency=0` | If cores cannot enter deep C-states, the 9950X3D loses boost headroom (power and thermal budget) and SMT sibling threads get slower. The clock lost is worth more than the wake-up latency (tens of µs for C6) |
| `pcie_aspm=off` (boot option) | Costs power/heat on laptops on battery too. Instead (round 18) the policy follows the power source at run time: `performance` on mains and desktops, the firmware default on battery (`delay-pcie-pm`, see above) |
| `nohz_full`, `isolcpus` | Even the original guide's author sees no gain. Games use many threads |
| `threadirqs` + rtirq priorities | Enabling it without priority tuning actually delays interrupt handling, and the tuning differs per device, so it is unsuitable as a general distro default. Not measurable in a VM |
| `nosoftlockup`, `tsc=reliable` | `nowatchdog` already turns the soft-lockup detector off; `tsc=reliable` skips the TSC check and is unsafe on firmware with a broken TSC (stability first). (`skew_tick=1` and `kernel.timer_migration=0` were here and are applied since round 18: small gains, no stability risk) |
| libinput debounce off (`ModelBouncingKeys`) | libinput only enables debouncing when a bouncing switch is detected and does not delay presses. Zero gain on a healthy mouse, and worn switches would produce double clicks |
| `KWIN_DRM_NO_AMS=1` | AMS is atomic modesetting. Kernel 6.8+ and KWin 6 tear using atomic async flip, so it is unnecessary, and turning it off could break VRR, HDR, and multi-monitor |
| KWin `LatencyPolicy` | The KWin 6.8 binary does not contain this key (`strings libkwin.so.6`): the setting is already never read. KWin measures render time and chooses the composite time itself, and the safety margin can only be changed with `KWIN_DRM_OVERRIDE_SAFETY_MARGIN`. That margin is used only for desktop compositing; full-screen games use tearing (async flip) + direct scanout and bypass the composite schedule, so it is not reduced (it would only increase missed frames) |
| `MESA_VK_WSI_PRESENT_MODE` system-wide | Desktop apps would tear. For games only (`delay-game`) |
| `PROTON_ENABLE_WAYLAND` as the default for all of Steam | The Steam overlay, some launchers, and Korean input (IME) inside games are limited under winewayland. Only for games started with `delay-game` |
| Forcing `mesa_glthread=true` | Mesa enables it per app through drirc. Forcing it everywhere breaks some GL games |
| Mesa anti-lag layer (VK_AMD_anti_lag) | Arch's Mesa package has no such layer (the only implicit layer is device_select). DXVK will use it automatically once it appears |
| low_latency_layer, LatencyFleX | Risk of being blocked by anti-cheat (reported in CS2, The Finals, Overwatch, etc.). Not packaged. Not distributed before the license is checked |
| dxvk-gplasync, "DXVK low latency" forks | Anti-cheat risk, unofficial builds. The default stays Proton's DXVK (GPL) |
| `net.core.busy_poll/busy_read` (always on) | A gain of a few µs, while a game server round trip is in ms, and it keeps the CPU busy. Applied only while gaming mode is on (50 µs, see below) |
| `tcp_low_latency` | Does nothing since 4.14 |
| NVMe scheduler `none` | In an earlier round kyber (a latency-target scheduler) was measured and chosen. The VM disk is SATA, so it cannot be re-measured |
| THP `madvise` | In 6 rounds of measurement, always was 3–25% faster on allocation-heavy work. Direct compaction stalls are already avoided with defrag `defer+madvise` |
| Removing irqbalance | Needed on PCs with multi-queue NICs/NVMe so interrupts are not piled onto one core. It is only stopped while gaming |
| gamescope by default | Adds 1 frame unless in direct mode |

## Per-path 0.1 ms goal: floor and achieved values

The whole path from click to screen cannot be made 0.1 ms. A single scanout alone is 4.17 ms at 240 Hz (6.9 ms at 144 Hz,
2.8 ms at 360 Hz), and the game's own frame time falls in between. So the path is split, each part is brought close to its
physical floor, and each is measured. On a real PC, `sudo delay-latency-test` (about 60 seconds, no internet needed, changes no
settings; `--mouse` also measures the polling rate) produces the same table.

| Path | Physical floor | DelayOS setting | Measured in VM | Verdict |
|---|---|---|---|---|
| USB polling (device → host) | full-speed 1 ms, high-speed 125 µs | `usbhid.*poll=1`, HID autosuspend off | Cannot be measured (VMware virtual USB) | `--mouse` on real hardware |
| Kernel input → user program (evdev → same path as KWin's libinput thread, SCHED_RR 1) | A few µs (wakeup + copy) | KWin's libinput thread is already SCHED_RR 1 (`cap_sys_nice`, confirmed) | Median 27–29 µs, p99 92 µs | **Within 100 µs** (even in the VM) |
| Real-time thread wakeup (KWin main/output/input threads) | 1–10 µs (PREEMPT full, 1000 Hz) | PREEMPT full, `nowatchdog`, per-CPU workqueues | p99 739–755 µs | The VM is dominated by host scheduling (up to 0.9 s). Real-hardware target p99 < 100 µs |
| Normal thread wakeup (game threads) | Tens of µs | kernel BORE scheduler, timer slack 1 ns (`delay-game`) | p99 766–784 µs | Same as above |
| Compositor | Full-screen games: 0 (direct scanout + tearing) | `AllowTearing=true`, immediate presentation (`delay-game`) | The VM has no direct scanout | Setting verified |
| Scanout | 1 / refresh rate | VRR "Automatic" (set by `delay-display-defaults`, round 17) | — | Floor |
| Audio output | Risk of dropouts at a quantum of 64–128 frames (1.3–2.7 ms) | Cap 512 while gaming (10.7 ms; programs that request lower get that value) | Confirmed 2048 → 512 → 2048; the VM (floor 1024) is left unchanged | A safe value. Whether 256 drops out on a real sound card is not verified |

`threadirqs` + SCHED_FIFO on the xhci/usbhid IRQ threads (the rtirq approach) was not added. The current path goes straight
from the hard IRQ to evdev (no thread switch), and as measured above the kernel → read segment is already around 30 µs.
threadirqs puts one more IRQ-thread wakeup in front of that, so it only helps when competing with other RT work (KWin,
PipeWire). It cannot be compared in a VM because there are no real USB interrupts, so it was not added as a default; on real
hardware it can be compared with `delay-latency-test --mouse`.

### DelayOS tools (game launch and gaming mode paths, VM, minimum of 3 runs)

| Tool | Before | After | Floor |
|---|---|---|---|
| `delay-cpu-opt status --json` (when the Settings app opens the page) | 183 ms → 9.5 ms (first round) | Cache hit 2.2–2.6 ms, first call after a change 13 ms | Launching one process 1.3–1.4 ms (VM) |
| `delay-gamemode-root game-start` (game start hook, asynchronous) | 25.1–26.7 ms | 19.3–21.0 ms | D-Bus round trips (power profile, scx_loader) and ethtool calls |
| `delay-gamemode-root game-end` | 13.4–14.5 ms | 12.8–13.0 ms | Same as above |
| `delay-game` (wrapper, until just before the game's exec) | 2.4 ms | 2.4 ms (bash startup 0.4 ms + script 0.7 ms) | Launching an empty program 1.3 ms |
| `delay-gamemode on` / `off` (top bar button, time the user sees) | 150–330 ms / 130–220 ms | Same (KWin effect disabling, animations, and the root helper run in parallel; the slowest is KWin D-Bus) | KWin effect unload |

- `cpu-opt status`: puts the result in `/run` (root) or `$XDG_RUNTIME_DIR` (user) and recomputes if pacman.conf, the installed
  package list, the pending flag, or the Secure Boot status file is newer than it. The cache is read from the start of the file,
  so bash does not even read the remaining 600 lines.
- `gamemode-root`: network (ethtool) and sched-ext switching run concurrently in the background, using bash builtins instead of
  `mkdir`/`touch`/`grep`/`awk`. What remains is the power profile D-Bus calls (2–3.5 ms each) and flock. Game start does not
  wait for this hook (gamemode runs it asynchronously).
- Why it cannot go down to 0.1 ms: launching a single process in the VM alone takes 1.3 ms (about 0.3–0.5 ms on real
  hardware). These tools run once per game or once per button press and are not in the per-frame path during a game.

## When measurements fall short

- If the real-time p99 exceeds 100 µs: check Global C-State/power management in the BIOS (C6 wakeup takes tens of µs).
  DelayOS does not block C-states, in order to keep X3D boost.
- If it exceeds only under load: turn on gaming mode and measure again (performance governor/EPP, irqbalance stopped).
- If the input path exceeds it: close programs running at the same time (such as browser video) and measure again.
- If the mouse interval is longer than 1000 µs: the mouse itself is 125/500 Hz (a vendor software setting), or
  `usbhid.mousepoll` is missing from the kernel options.

## Reverting

- Kernel options: remove them from `GRUB_CMDLINE_LINUX_DEFAULT` in `/etc/default/grub` and run `sudo grub-mkconfig -o /boot/grub/grub.cfg`.
  (If an old device does not work with `usbhid.mousepoll=1`, just remove that option.)
- Per game: put lines such as `present_mode=fifo`, `proton_wayland=1`, `fps_cap=141`,
  `audio_quantum=0`, `mouse_flat=0` in `~/.config/delayos/gaming.conf`, or use the Steam launch option `DELAY_PRESENT_MODE=fifo delay-game %command%`.

## Shell path: rounded corners, motion, performance mode round (8 GB VM, 4 vCPU, 3D, A/B)

On the same VM (`optapp`, 4 vCPU / 8 GB / 3D, tier high), the shell files from the previous commit (before) and from this round
(after) were swapped in alternately (6 pairs, 10 runs per path per pair, the last pair in reversed order) and measured from
WAYLAND_DEBUG logs. Values are the range of per-pair medians (ms). Other VMs ran on the host at the same time, so there is
about ±1 ms of swing between pairs.

| Path | Before | After |
|---|---|---|
| Any click: press → first frame | 0.6–1.0 | 0.6–1.0 (same) |
| Start (dock) release → screen | 3.4–4.4 | 3.7–5.0 |
| Command bar (dock) release → screen | 1.9–3.0 | 2.2–2.8 |
| Command bar key → frame | 1.1–2.1 | 1.0–1.5 (after reverting the hover layer on result rows) |
| Control Center release → screen | 3.9–5.9 | 5.3–7.6 (mode chip; the chip's 4 icons were removed last and not measured after that) |
| Calendar release → screen | 2.9–3.6 | 3.2–3.9 |
| Win+X / dock app menu | 1.8–2.2 / 1.8–2.2 | 2.3–2.6 / 2.1–2.8 |
| Frame interval during animation (300 ms after a popup opens, share above 25 ms = 1.5 frames at 60 Hz) | median 12.7 ms, p95 16.9 ms, 1.1–1.5 % | median 12.8 ms, p95 16.9–17.5 ms, 0.9–2.9 % |

Verdict (the table above is as of the first commit): the first buffer of popups became 0.3–0.7 ms later (Control Center 1–2 ms).
The causes were split up and reverted in the "Follow-up" below. Tried and reverted: starting popups at 30 % opacity
(content was drawn into the first buffer, making every popup 0.5–1.5 ms later), the hover fade layer on result rows (key → frame
1.3 → 3.5 ms), and the opacity fade-in of Control Center tiles (only the movement remains). The cause of the remaining difference
could not be isolated (the larger rounded-corner frames and shadows, two new KWin effects, the chips in Control Center). The
frame interval distribution is in the same range and there was no visible stutter during animation.

### Follow-up: splitting the causes and reverting (same VM, alternating A/B)

Five variants were measured alternately (2 rounds, the second in reverse order, 10 runs per path), and one more full-path pair at
the end. Already fixed in between: removed the 4 icons from the Control Center chip (name only), kept popup starting opacity at 0,
removed the hover layer on result rows, tile appearance is movement only.

| Variant (release → screen, 2-round average ms) | Start | Command bar | Control Center | Calendar | Win+X | Key → frame |
|---|---|---|---|---|---|---|
| Before (previous commit) | 3.36 | 1.98 | 3.41 | 3.17 | 1.99 | 1.39 |
| After | 3.40 | 2.13 | 3.49 | 3.24 | 2.02 | 1.69 |
| After + old theme SVG (small corners and shadows) | 3.32 | 2.07 | 3.77 | 3.33 | 1.93 | 1.54 |
| After + old radius values (Theme) | 3.53 | 2.20 | 4.01 | 3.26 | 2.19 | 1.64 |
| After − launch zoom KWin effect | 3.28 | 2.03 | 3.50 | 3.05 | 1.95 | 1.53 |

- Rounded corners (SVG frame and shadow, Theme radius) are not a cost: reverting to the old values does not make it faster (within noise).
- The launch zoom effect (`delayos_launchzoom`) had its script called every time a window appeared (popups included), adding 0.05–0.2 ms.
  The cheapest check (`normalWindow`) is now placed first, so for popups only one property is read and it ends there. This effect
  and the snap preview (outline.qml) have no draw hook, so the per-frame cost while idle is 0 (script effects only take part in
  drawing while an animation exists; outline has a window only during snapping).
- Last pair (before → after): Start 3.56 → 3.80, logo 3.39 → 3.40, command bar 1.92 → 2.05, Control Center 5.28 → 5.44, Calendar 2.97 → 3.53,
  Win+X 1.94 → 1.98, dock app menu 1.97 → 2.09, notification 10.58 → 10.43, key → frame 1.19 → 1.04; intervals above 25 ms during animation
  22 → 10, p95 18.8 → 16.8 ms. Combining the three measurements, the difference is 0.05–0.2 ms, within the swing between pairs (the same "before" was 2.9–5.3 ms).

### Control Center slider drag (sound, 8 runs × 480 ms, 60 pointer moves)

| | Before | After |
|---|---|---|
| Frame interval while dragging, median / p95 | 1.3 / 13.7 ms (several commits per frame) | 9.7 / 13.6 ms |
| Intervals over 25 ms | 2 / 649 (max 1083 ms) | 2 / 292 (max 36 ms) |
| PulseAudio writes (one drag) | 60 (every pointer move) | 17 (once per 30 ms, the last value always) |

The fill, bubble, and % follow only the local value while dragging (ignoring backend round trips and change notifications), and after
release they go back to writing the backend value once the backend reports that value or 500 ms have passed. The wheel (5 % per notch,
proportional on touchpads) and the ←/→ keys take the same path. The sliders in the Settings app (sound, brightness, night mode
intensity) send `moved` only once per 30 ms, and brightness is now applied while dragging too (one write at a time, the next with the latest value).

### Per-control check (same VM, 4 runs each; compositor frames are the frame callbacks of a test window that keeps moving, app and shell frames are each program's commits)

| Control | Before | After | Note |
|---|---|---|---|
| Reordering by dragging dock icons | **Did not work** (Plasma 6 TasksModel has no `launcherCount`, so it was 0 → always pinned to slot 0), while dragging p95 63 / max 136 ms | Order changes (saved in settings, confirmed), icon follows the pointer 1:1 and the rest slide over 140 ms, p95 29.5 / max 31 ms | Bug fix |
| Window move (500 px by the title bar) | Composite p95 20.8, max 31 ms, 1/146 over 25 ms | No change | KWin |
| Window resize (Meta+right drag) | p95 24, max 33 ms, 7/146 | No change | The app redraws at every size |
| Snapping by dragging to a screen edge | Left half exact (0,28 640×772), snap preview shown, p95 30 ms | No change | The frame where the window is redrawn at the moment of snapping |
| Meta+←/→/↑ | Result exact, key → redraw 2.8 / 6.3 / 8.7 ms | No change | |
| Meta+↓ | **Minimizes** a maximized window (KDE default binding) | No change | Windows restores first. A decision is needed on whether to change it |
| Alt+Tab | Switch exact, p95 15.8, max 55 ms (first display) | No change | |
| Task View (Meta+W) | Composite median 29 ms (about 34 fps), 103/122 over 25 ms | No change | The KWin overview hits a limit on the VMware GPU. Not verified on real hardware |
| Volume keys ↑/↓ / mute (OSD) | Key → OSD 1.7 / 1.5 / 3.5 ms, exact 5 % steps | 3.1 / 1.4 / 4.6 ms (same code, noise) | |
| Brightness keys | OSD 1.0 ms | 5.5 ms (noise) | The VM has no backlight, so the value cannot be verified |
| Dragging the Settings volume slider | 59 writes/drag, frame p95 18.7 ms | 29.5 writes, p95 17.8 ms, last value exact | Confirms the change from the previous round |
| Settings night mode intensity | — | — | The VM has no gamma control, so night mode does not turn on: not verified |
| Opening a Settings dropdown (release → frame) | 2.9 ms | 3.9 ms (same code, noise) | |
| Wheel scroll 15 notches ↓ + 15 notches ↑ | Settings 6.2 ms, p95 14 / Task Manager 6.1, 20 | 7.5, 25 / 6.3, 22 (same code) | Wheel → frame is the wait until the next screen refresh (on average half a frame) |
| Store home scroll | — | Wheel → frame 8.1 ms, p95 28.5; slow frames only in the first two (21, 10, 3, 0, 0) | First upload of icons and text on the first scroll. Not fixed |
| File Explorer scroll (95 icons) | — | 6.6 ms, p95 22.6, 5/230 | |
| Drag and drop of a file → desktop | On drop, Plasma's move/copy/link menu, copy result exact | Same | |
| File Explorer status bar | In a narrow window the selection info and free space text **overlap** | Left text is truncated (…), free space hidden below 900 px | Bug fix (screen not re-verified) |
| Touchpad inertial scrolling, Task View gesture | Not tested (uinput touchpad not implemented) | | |

### Store first scroll (follow-up)

- Splitting the cause: by render timing (`QSG_RENDER_TIMING`), during scrolling Store's GUI thread (polish and sync) and render
  submission take 0–1 ms, and all slow frames are swap waits (25–29 ms): this is the time for the VMware virtual GPU to finish
  a frame or the compositor side, not the app's CPU work. The same test varied greatly from run to run (0 → 20 slow frames with
  the same files), and another VM was sharing the host GPU.
- What changed: app icons (`DelaySys/SAppIcon`) are read in the Qt Quick image thread at exactly the on-screen size (syskit
  registers an `image://icon` provider, `asynchronous`, `sourceSize` = display size × screen scale, no mipmap). Previously
  Kirigami.Icon drew an SVG on the GUI thread for each theme icon. Names the provider does not know (such as Flatpak exports) still use Kirigami.Icon.
  Card groups are not drawn outside the visible range (one screen of margin above and below) (opacity 0, layout kept).
- Result (3 alternating pairs, 3 scrolls): slow frames before [23, 20, 2] [21, 20, 23] [21, 19, 21] → after [19, 12, 5] [18, 19, 11] [19, 19, 4].
  Reduced, but **the goal (0 from the first scroll) is not met**. The remaining share is on the GPU side, so it must be measured again on real hardware.
- (2026-12-01) The `image://icon` provider was removed: the Python image provider deadlocked with the GUI thread over the GIL (Store
  "not responding"). Now a Python thread finds icon files (`iconResolver`, started after the first frame) and Qt Quick reads them via `file://`.
  For details see the "Bug hunt B" section below and `docs/bughunt/area-b.md`.

## Bug hunt round B: every on-screen element before/after (2026-12-01, VM `areab`)

A full clone of `optapp` (installed DelayOS, Secure Boot, 4 vCPU, 6 GB, 3D, 1280×800). "Before" = the files of repository HEAD 789ad07,
"after" = the files of this round. Shell and apps were swapped in alternately in the same session (shell 2 pairs, order reversed; apps 4–5 pairs) and measured. Other
agents' VMs ran on the host at the same time, so the swing between pairs is large (the same "before" went 3.2 → 3.9 ms), and no difference smaller than that is claimed.

### Shell (WAYLAND_DEBUG, release → first popup buffer, per-pair median ms, n = 10 each)

| Path | Before (pair 1 / pair 2) | After (pair 1 / pair 2) |
|---|---|---|
| Any click: press → first frame | 0.66 / 0.81 | 0.73 / 0.86 |
| Start (dock) | 3.16 / 3.90 | 3.48 / 4.48 |
| Start (top bar logo) | 3.36 / 4.37 | 4.11 / 4.44 |
| Command bar | 1.91 / 2.68 | 2.10 / 2.50 |
| Control Center | 5.00 / 6.93 | 6.25 / 6.08 |
| Calendar | 3.23 / 3.51 | 3.42 / 3.63 |
| Win+X / dock app menu | 1.94 / 2.23, 2.00 / 2.35 | 2.13 / 2.53, 2.09 / 2.43 |
| Desktop right-click menu (press → screen) | 12.0 / 12.9 | 12.1 / 13.0 |
| Notification banner (`notify-send` → screen) | 10.2 / 12.2 | 11.2 / 12.7 |
| Command bar key → frame with the character drawn | 1.25 / 2.24 | 1.66 / 2.24 |

The shell changes in this round did not alter the latency paths (color tokens, focus, position limits, search result cleanup). The
difference is 0.1–0.5 ms, within the swing between pairs, but since "after" generally came out slightly higher it is left as an
item to re-check on real hardware. plasmashell after opening and closing 6 kinds of popups × 100 times: RSS 544.8 → 542.8 MB,
PSS 321 → 326 MB (no change after the first 50): no leak.

### Search (Start / command bar)

| | Before | After |
|---|---|---|
| Last key → final result rows (SearchModel timestamps) | 20–30 ms, and **changed once more at +250 ms** | 20–30 ms, then does not change |
| Update at +250 ms | The KRunner web search default ("Search for x on DuckDuckGo" (DuckDuckGo에서 x 검색하기)) arrived late: duplicated our "Search the web" (웹에서 검색) row, arrow selection jumped to the top, the whole list was redrawn | None (that row is used only for an explicit keyword such as `gg:`) |
| Order of "calc" results | KCalc, LibreOffice Calc, lstopo, Calculator (계산기) … | Calculator, KCalc, LibreOffice Calc (DelayOS app first) |
| Noise results | "Toggle Touchpad" (global shortcut), Qt Designer/Linguist, lstopo, qvidcap, foot client, etc. | krunner_keys off, 14 development/test tools set NoDisplay |
| Hangul being composed | Not searched (typing "계산" searches for "ㄱ") | Searches including the character being composed |

"Last key → until the screen stops" (the last commit in the protocol log) is about 300 ms both before and after when the number of
results changes: that is the animation time of the window height changing, not the search time. KRunner runner thread matching (20–30 ms)
is the remaining share, and the GUI thread's work is around 1 ms per key.

### App startup (uibench, to first buffer, using a pre-launched interpreter, alternating per-pair median ms)

| App | Before | After |
|---|---|---|
| Calculator | 258 / 289 | 267 / 258 |
| Task Manager | 290 / 288 | 292 / 286 |
| File Explorer (median of 5 pairs) | 317 | 327 (the intermediate version that started the thread before the first frame was +20) |
| Store | 344 / 420 | 406 / 357 |
| Settings | 317 / 332 | 330 / 338 |

The rest measured only "after" (n = 10, warm / cold): Notepad (메모장) 303 / 641, Snipping Tool (캡처 도구) 265 / 564, Getting Started (시작하기) 298 / 687, Drivers (드라이버) 319 / 797,
Android apps 296 / 640, Terminal 146 / 500, Task Manager cold 648, Calculator cold 570, File Explorer cold 664, Store cold 691.
Second launch of an already open app (handover): Task Manager 11.4, Notepad 11.7, Snipping Tool 13.8 ms. On this VM every app came out
20–40 ms slower than on the round 13 VM (with the same files), so comparisons in the table are meaningful only within the same row. The +10 ms in File Explorer
could not be split by cause (the per-stage CPU time of startup measured without a window is within ±5 ms before/after, and the same with the Python calls in QML removed).

The deadlock fix (removing the Python image provider) is the key app-side change of this round, and the 0–10 ms above is its price.

### Task Manager, File Explorer, idle

| | Value |
|---|---|
| Task Manager refresh (59 processes): /proc read (worker thread) / GUI thread | 1.86 / 0.30 ms (by name), 1.93 / 0.28 ms (by CPU) |
| File Explorer folder open, 10,000 files: read (worker thread) / GUI thread | 106 / 7.2 ms (25 % of the read is the `stat` system call) |
| 1,000 files / 30 photos | 9.6 / 0.55 ms, 1.1 / 0.16 ms |
| Thumbnails | A Python thread (up to 4, most recent request first) creates freedesktop cache PNGs and QML reads them as files |
| Idle 60 seconds (right after login) | plasmashell CPU 0.000 %, wakeups 0.6/s; whole system 0.26 % |
| Task View (Meta+W / dock button → active) | 34 / 49 ms (KWin, unchanged) |

## Animation round 2 (2026-12-01, VM `areab`): adding motion + re-optimizing

"Before" = the files of repository HEAD 24edcca, "after" = this round. The two versions were swapped in alternately in the same session (2 pairs, the second pair in
reverse order, plasmashell restarted with `WAYLAND_DEBUG` each time) and measured. Values are the median of each run (ms), "before run 1 / run 2 | after run 1 / run 2".
All motion uses only opacity, size, and translation, and the frame right after the input already shows the new state (new content, moved selection). So the
"input → first frame" below is the GUI thread's work for that input, regardless of how long the motion lasts. For the detailed list see `docs/bughunt/area-b.md` Round 2.

### Shell: input → first frame and frame intervals during motion

| Path | Before | After | What changed |
|---|---|---|---|
| Open Start (dock) release → first popup buffer | 4.08 / 3.90 | **1.95 / 2.18** | The Recommended (추천, recent files) list is re-read after the popup closes rather than when it opens (the activity DB query + grid rebuild had been in front of the first frame) |
| Open Start (top bar logo) | 4.78 / 3.66 | **2.29 / 2.26** | Same |
| Open Control Center | 8.44 / 8.17 | **5.37 / 4.45** | Two status helpers (nmcli, `delay-perfmode get`) run after the first frame (60 ms): process spawn (fork) on the GUI thread had been holding up the first frame |
| Open command bar / calendar / Win+X | 2.31 / 1.84, 3.55 / 2.75, 2.46 / 2.08 | 2.04 / 2.14, 3.33 / 3.55, 2.32 / 1.99 | Same (within noise) |
| Command bar character key → frame (sbench) | 2.06 / 1.51 | **0.84 / 0.86** | Result rows made fixed slots: only the content changes instead of removing and recreating every row on each key |
| Start character key → frame | 1.18 / 0.83 | 0.78 / 0.90 | Same |
| Command bar character key → frame (r2bench) | 1.76 / 1.12 | 0.78 / 1.36 | Same |
| Start ↓/↑ (selection) | 1.03 / 0.97 | **0.51 / 0.52** | One pill slides instead of a selection that recolored each row |
| Command bar ↓/↑ | 0.99 / 0.70 | 0.60 / 0.73 | Same (ListView highlight) |
| Win+X ↓/↑ | 1.11 / 0.74 | 0.74 / 0.88 | Sliding keyboard highlight |
| Calendar month change (↓/↑) | 4.72 / 4.94 | **2.20 / 2.02** | The 42 cells are fixed and only the dates change (42 cells had been recreated every month) |
| Clipboard Delete | 4.05 / 3.40 | 3.28 / 3.52 | Delete animation added, time the same |
| Start: last ⌫ (results → Pinned (고정됨)) | 1.63 / 1.35 | 1.34 / 1.63 | Panel swap animation added, time the same |

Intervals over 25 ms (1.5 frames) during motion / number of frames (from the first commit after input until a pause of more than 60 ms):

| Path | Before | After |
|---|---|---|
| Start character key | 8/192, 7/192 | **0/356, 0/355** |
| Command bar character key | 12/126, 13/126 | **0/267, 1/275** |
| Command bar ↓/↑ | 7/219, 6/218 | 0/183, 1/181 |
| Start ↓/↑ | 0/0, 1/2 (no motion) | 1/183, 2/178 |
| Win+X ↓/↑ | 1/180, 0/180 | 1/234, 0/240 |
| Calendar month | 0/0 (no motion) | 1/162, 1/162 |
| Clipboard Delete | 0/128, 2/128 | 1/140, 0/140 |

The frame interval p95 of the new motion is 16.7–19 ms (one frame at 60 Hz), and stutters are 0–2 per run, at the same level as before (the 7–13
stutters on character keys before were the frames that recreated rows). The remaining popups (desktop, dock, and top bar menus, notification banner) are the same within 0.1–1.9 ms.

"Last key → until the results stop" (searchbench: the last commit within 450 ms) increased from 40 to 130 ms. It is not that results come
later; it is that a motion where the changed rows settle into place over 150 ms (`swapMs`) follows afterwards: the result rows are drawn in the
same frame in which SearchModel changes the rows (same code path), and the GUI thread's work up to that frame was reduced as in the table above. "firefox" and "nomatch" (queries that
wait for the web search runner) are the same at 286 → 285 ms.

### App first frame and Task Manager (uibench, pre-launched interpreter, alternating 6 runs × 8 times)

| App | Before (median of 3 runs) | Average | After (3 runs) | Average |
|---|---|---|---|---|
| Calculator | 286 / 293 / 283 | 288 | 276 / 282 / 272 | 277 |
| Task Manager | 307 / 332 / 318 | 319 | 319 / 329 / 299 | 316 |
| File Explorer | 395 / 396 / 367 | 386 | 361 / 385 / 339 | 362 |
| Store | 413 / 440 / 395 | 416 | 418 / 400 / 405 | 408 |
| Settings | 345 / 341 / 338 | 341 | 353 / 354 / 324 | 344 |
| Task Manager refresh, GUI thread (by process / by CPU) | 0.11–0.17 / 0.10–0.17 | | 0.11–0.15 / 0.14–0.17 | |
| Task Manager /proc read (worker thread) | 0.67–1.04 | | 0.81–0.99 | |

The app-side changes (keyboard focus, focus ring, motion of dropdown, expand, and install buttons) did not increase the first frame (the difference is within
the ±25 ms swing between runs). There is one focus ring per program (created by Theme and moved to the control that receives focus), and all that was added per control is a few properties and a
key handler, so nothing is added to the time to build a page. That Task Manager and File Explorer showed "no frame" in the first measurement
was an editing mistake in this round (two lines joined into one, causing a QML syntax error); after fixing it, all apps were relaunched to verify and measured again.

### What remains (why it did not reach 0.1 ms)

- Most of the 2–5 ms for the first popup buffer is window display (Wayland surface mapping, KWin blur region, first scene graph sync), and the QML-side work
  removed above was the last big chunk. The 0.5–0.9 ms from input → first frame is taken by the VM's wakeup and composite cycle.
- The 10–11 ms of the desktop right-click menu is the time the C++ plugin (`org.delayos.desktopmenu`) takes to build the menu, outside the scope of this round (QML).
- The 260–450 ms for the app first frame is Python + Qt Quick startup, and this round's QML changes are at noise level within it.
## Round 3 polish (2026-12-01, VM `t12sb`): measured again

For details see `docs/bughunt/round3-polish.md` §5. "Before" = the app files of 69ef61e, "after" = 3efee1a (Settings, Store, DelayStrap fixes and
app motion). Swapped in the same session in A B B A order, warmed up once after each swap, `uibench.py launch -n 5` (pre-launched interpreter),
and any instance of an app that was running was ended each time. Values are the per-run median (ms), "run 1 / run 2".

| App first frame | Before | After |
|---|---|---|
| Settings | 195 / 177 | 180 / 169 |
| Store | 316 / 255 | 249 / 251 |
| Task Manager | 183 / 178 | 157 / 158 |
| DelayStrap | 193 / 175 | 168 / 172 |
| Drivers | 192 / 170 | 173 / 171 |
| Getting Started | 165 / 164 | 155 / 155 |
| Android apps | 171 / 180 | 170 / 177 |
| File Explorer (n = 6, 3 runs) | 232 / 219 / 232 | 229 / 221 / 214 |
| Task Manager refresh, GUI thread | 0.21–0.25 | 0.23–0.25 |
| Task Manager /proc read, worker thread | 1.39–1.64 | 1.56–1.67 |

No app got slower (the first "before" run being slowest is the VM warming up right after the swap). App startup on this VM (`t12sb`) is about 100 ms
faster than on `areab`, so compare with the earlier tables above only within the same row. For the shell (Start menu key input) see round3-polish.md §5.

## 2026-12-02: display refresh rate and resolution, game network, audio latency

### Display (Settings › System › Display (설정 › 시스템 › 디스플레이), `sb/display.py`)
- **Bug where changing the resolution dropped to 60 Hz**: the resolution list used the mode kscreen-doctor gave first for each size (usually 60 Hz), and switched the mode at that refresh rate. Now the current refresh rate is passed in, and the closest refresh rate at the new size (the highest if none) is chosen by mode id. Refresh rate changes also use the mode id (`set_rate`) instead of `WxH@R`: 59.94 and 60 are no longer mixed under the same name.
- **All resolutions**: the common resolutions of 16:9, 16:10, 4:3, 5:4, 21:9, and 32:9 are put in the list up to the monitor's maximum size. Sizes the monitor does not offer directly are shown as "(Custom)" ((사용자 지정)), and choosing one adds it as a KWin custom mode (`kscreen-doctor addCustomMode`, CVT reduced blanking, at the current refresh rate). Example: 1440 × 1080 240 Hz on a 240 Hz monitor.
- **Safety net**: after a change, a 15-second countdown "Keep these display settings?" (이 디스플레이 설정을 유지할까요?). With no answer, it returns to the previous mode. Even if the screen goes black and nothing can be pressed, or the Settings window closes, a backend timer (20 seconds) reverts it.

### Game network
- Wired NICs: EEE and PCIe ASPM L1 off while plugged in (always on desktops) (`delay-net-latency`, `62-delay-net-latency.rules`). Previously EEE was turned off only during gaming mode and ASPM was left as it was (a common cause of ping spikes on r8125/I225/I226). On battery, this script restores only what it turned off.
- During gaming mode: socket busy polling (`net.core.busy_poll`/`busy_read` = 50 µs), Wi-Fi power saving off (even on battery). Original values when it ends.
- Wi-Fi drivers: iwlmvm `power_scheme=1`, PCIe ASPM off for MediaTek mt7921e/mt7925e and Realtek rtw88/rtw89 (`modprobe.d/delay.conf`).
- `net.ipv4.tcp_notsent_lowat = 131072`: TCP games and voice no longer queue behind a large upload.

### Audio
- PipeWire default period 1024 → 256 samples (21 → 5.3 ms at 48 kHz), maximum 8192 → 2048 (`usr/share/pipewire/pipewire.conf.d/50-delayos-lowlatency.conf`), fixed at 48 kHz.
- pipewire-pulse (Proton/Wine games, Discord, Steam): default request size 20 ms → 5.3 ms.
- WirePlumber: output devices are no longer suspended after 5 seconds of silence (the first sound was late or clipped). Microphones are still closed.
- On a PC with crackling: `pw-metadata -n settings 0 clock.force-quantum 512` (immediate), or set `default.clock.quantum` to 512 in `~/.config/pipewire/pipewire.conf.d/`.

### Gaming tuning round 2 (same day)
- Added during gaming mode: PCIe ASPM policy `performance` (no 2–70 µs wake from L1 on GPU/NVMe/NIC links), khugepaged merging paused (no game waiting on the mmap lock), Intel iGPU minimum clock raised to the efficient clock (RP1/RPe) (not the maximum: so as not to take away laptop CPU boost; values the user set higher are left as they are). Everything returns to the original values when it ends.
- sysctl: `vm.stat_interval = 10`, `vm.page_lock_unfairness = 1`, socket buffer maximum 16 MiB (`rmem_max`/`wmem_max`, the TCP autotuning ceiling), `udp_rmem_min`/`udp_wmem_min` 16 KiB. Fixes the UDP buffer a game requested being cut to 208 KiB, which dropped packets (rubber-banding).
- systemd-resolved: LLMNR off (a nonexistent name had waited about 1 second), `StaleRetentionSec=1d` (answers immediately from cache even when the DNS server does not respond).
- Not done: automatically applying `delay-game` to all Steam games. The Proton involved is not built in this repository, and it requires editing the user's Steam settings (localconfig.vdf), so it was not added without tests. For now, put `delay-game %command%` in Game Properties › Launch Options.

### Round 3: automatic optimization of Steam games, NVIDIA frame pacing
- `delay-steam-launch` (Settings › System › Tools › "Automatic optimization of Steam games" (Steam 게임 자동 최적화), on by default for new users since 2026-12-10; the switch removes it): when on, puts `delay-game %command%` into every installed Steam game whose launch options are empty. Newly installed games on the next login. Not written while Steam is running (because Steam overwrites it on exit). Options the user entered themselves, and Proton, Steam Linux Runtime, and redistributable packages, are left alone. Turning it off clears only the entries this tool put in that are still unchanged. localconfig.vdf is rewritten byte for byte (including Korean text and escapes, verified on Windows with a fake Steam folder), and backed up once the first time as `.delayos-bak`.
- NVIDIA: `NVreg_RegistryDwords=RMIntrLockingMode=1` (555+ drivers; stabilizes frame intervals on high refresh rate and VRR).

### VM tests (2026-12-02, VMware live ISO 2026.12.02 + changed files, linux-delayos 7.3.6)
- 22 system checks passed: sysctl (no systemd-sysctl warnings), resolved, PipeWire and WirePlumber restart and config merge, output device suspend 0, modprobe.d parsing. 9 gaming mode on/off checks passed (every changed value returned to the original). 10 display backend checks passed (real KWin: refresh rate kept, 20-second automatic revert, custom 2560×1440 applied and kept). Settings app: display resolution list, automatic revert after the "Keep?" (유지할까요?) countdown, Tools › Steam auto-optimization switch (actually writes to localconfig.vdf), search. The delay-steam-launch real Linux test passed.
- Fixed by testing: `tcp_rmem` maximum of 16 MiB was lowering the kernel 7.3 default of 32 MiB → keep 32 MiB. LLMNR is already turned off by the existing `20-delay.conf` → the new file was deleted and only `StaleRetentionSec` was merged. PipeWire `max-quantum` 2048 → 1024: clients that request large buffers directly (a 2-second request → node.latency 8192) were not reduced by the pulse settings or pulse.rules, and max-quantum was the cap (43 → 21 ms; 0 dropouts in 10 seconds of steady state, even in the VM). Busy polling: on its own in the VM it was worse every time (3 runs), so it is not turned on in the VM; the effect on a real PC is not yet measured. Resolution dropdown width 180 → 230 ("(Custom)" ((사용자 지정)) was cut off).
- What could not be measured in the VM: multiple refresh rates (the virtual screen is 60 Hz only), EEE and ASPM (vmxnet3 has none), game network latency (the swing in VMware NAT ping is larger than the difference: gaming on/off 3 runs 727/602, 760/760, 624/621 µs), scheduler p99 (due to VM vCPU scheduling about 900 µs both on and off).
### 2026-12-02 (night): why sound was late and the network teleported on VMware (VM `t1`, 4 vCPU, HDA sound card)
- **Sound ~190 ms delay**: WirePlumber's default `alsa-vm.conf` gave the VMware sound card `api.alsa.headroom = 8192` (170 ms) + period 1024. `zz-delayos-vm-audio.conf` reduces it to period 512 / headroom 1024 (about 31 ms) on VMs only. With all 4 vCPUs loaded + a 12 s tone, the xrun count was the same as the default (128/256 had more), hence 512/1024.
- **Output devices must not be kept awake in a VM**: `session.suspend-timeout-seconds = 0` (meant for bare-metal PCs) made the VM's virtual HDA underrun about 15 times per second while sitting open and idle, and the PipeWire real-time thread ate 40 % CPU. In this state gateway ping jumped from an average of 0.07 ms to 2.6 ms, with a maximum of 30–500 ms (turning PipeWire off brought it straight back to 0.07 ms). Both sound and network were disturbed by this one thing alone. In VMs it was reverted to suspend after 5 seconds (after suspending, ERR increase 0, CPU 0 %, ping 0.07 ms; average 0.14 ms even during playback).
- What had no effect (measured): raising the ping process and ksoftirqd to SCHED_FIFO, host timer resolution 1 ms, keeping the CPUs from idling in the guest (a spinner made it worse), switching LAVD ↔ EEVDF. The rare spikes that remain at 4–6 cores of load (about 300 ms in 1 of 4 runs) are on the host (VMware NAT) side.

## Round 17: display, input, audio, GPU (2026-12-04)

Code and configuration only; nothing here was measured yet. Items marked **real hardware** cannot be seen in a VM
(the virtual screen has one 60 Hz mode and no VRR, HDR or tearing).

### Display defaults (`delay-display-defaults`)
- **Highest refresh rate, VRR "Automatic":** KWin already gives a monitor it has never seen its native size at the
  highest refresh rate (≥ 50 Hz; `chooseMode` in KWin's `outputconfigurationstore.cpp`), but **VRR "Never"**
  (`generateConfig`: `vrrPolicy … value_or(VrrPolicy::Never)`), and it keeps a slower mode an older configuration
  set. The earlier note here ("KWin 6 default is Automatic") was wrong. `usr/lib/delayos/delay-display-defaults`
  (user unit `delay-display-defaults.service`) sets, once per monitor, the native size at the highest rate and VRR
  "Automatic" (VRR only for full-screen games) on monitors that report VRR.
- **Triggers, no daemon:** at login (`/etc/xdg/autostart/org.delayos.Session.desktop`) and when a display is
  connected or removed (KWin script `delayos_displaydefaults`: `workspace.screensChanged` → systemd `StartUnit`). One
  `kscreen-doctor -j` per run.
- **A setting changed by hand stays:** per monitor (EDID sha256, else connector name) the script remembers what it set
  in `~/.local/state/delayos/display-defaults.json`. If the mode or the VRR policy later differs from that, that
  setting is marked as the person's and never touched again. A monitor seen for the first time at a non-native size
  counts as set by hand. One exception: on an existing installation the first run cannot tell a deliberate "60 Hz at
  native size" or "VRR Never" from KWin's default and raises it once; Settings › Display puts it back for good.
  Not in a VM (`ConditionVirtualization=no`; `delay-vm-autofit` follows the host window there).
  Check: `/usr/lib/delayos/delay-display-defaults --dry-run` (also in a VM).
- **Settings › Display:** the VRR choice (사용 안 함 / 항상 / 전체 화면 앱에서만 = Never / Always / Automatic) was already
  there; it is now disabled with "이 디스플레이는 VRR을 지원하지 않습니다" on a display without VRR (kscreen-doctor writes
  `vrrPolicy` only for capable outputs). New: **HDR** and **wide colour gamut** switches, shown only for displays that
  report the capability (`kscreen-doctor output.N.hdr|wcg.enable|disable`). Both stay off by default.
- **Tearing:** `kwinrc [Compositing] AllowTearing=true` (KWin's default, kept explicit) + `delay-game`'s immediate
  present mode. KWin has no window rule for tearing; the game asks for it through the tearing-control protocol
  (Mesa WSI with `immediate`, Xwayland async flips). **Real hardware.**
- **Compositor keys:** `kwin.kcfg` (KWin master) has exactly one `[Compositing]` key, `AllowTearing`. `LatencyPolicy`
  and `MaxFramesInFlight` do not exist; `GLCore=true` (read by no KWin 6 source) was removed from `/etc/xdg/kwinrc`.
- **Direct scanout:** game mode unloads blur, contrast, sliding popups, translucency, wobbly windows and magic lamp and
  sets the animation speed to 0. The rounded-corner effect stays: upstream `blocksDirectScanout()` returns false.
  Night Light may need a shader pass on GPUs without a usable colour pipeline; not changed. **Real hardware.**
- **Hardware cursor:** nothing in DelayOS sets `KWIN_FORCE_SW_CURSOR` (the only switch KWin has for it,
  `workspacescene.cpp`).
- **Monitor overdrive:** not settable by the OS except through DDC/CI (vendor-specific VCP codes, many monitors do not
  expose it). `ddcutil` is not added; set overdrive in the monitor's own menu.
- **delay-bench system:** the summary now has a `Display:` line (mode, refresh rate, the highest rate of that size, VRR
  and HDR state per output, from `kscreen-doctor -j`).

### Input
- USB HID autosuspend: already off (`50-delay-usb-hid-pm.rules`), Bluetooth `btusb enable_autosuspend=0` (round 15).
- Polling: `usbhid.mousepoll=1 kbpoll=1 jspoll=1` is already on the kernel command line (see the table above), so no
  separate polling-rate option was added. Whether the xHCI controller honours the shorter interval: **real hardware**.
- Settings › Mouse: new **게이밍 (원시 입력)** switch = libinput flat acceleration profile for every mouse that supports it
  (KWin stores it in kcminputrc). Game mode still switches adaptive mice to flat while it runs; a choice made in
  Settings during game mode is not undone when game mode ends.
- Controllers: `hid-playstation` (DualShock 4 / DualSense) is in the kernel with its defaults; `linux-delayos-xpadneo` (Xbox
  over Bluetooth) is built with the kernel and in the image, with its upstream defaults. Nothing changed.

### Audio
- Game mode lowers PipeWire's `clock.max-quantum` to 512 (`gaming.conf audio_quantum=`, 0 = off, 256 possible) and
  restores it at the end. `clock.force-quantum` is intentionally not used (see the table above). A 256 or 128 ceiling
  needs a crackle test on real sound hardware. **Real hardware.**

### GPU
- AMD: game mode also selects the `3D_FULL_SCREEN` workload in `pp_power_profile_mode` (index looked up by name per
  GPU generation; a CUSTOM profile from LACT/CoreCtrl is left alone; the old index is restored). **Real hardware.**
- Shader caches, NVIDIA threaded optimisation, DXVK/VKD3D defaults, `RADV_PERFTEST`, gamescope: see
  [gaming-performance.md](gaming-performance.md), chapter 4.

## Alt+Tab: the switcher appears at once (measured 2026-12-07)

`/etc/xdg/kwinrc` `[TabBox] DelayTime=0`. KWin waits 90 ms before it shows the switcher; Windows shows it at once. Measured on ISO 2026.12.07 in a VMware VM (16 vCPUs, 8 GB, 1280×800, 60 Hz) with 7 windows open: a uinput keyboard presses Alt+Tab, and the time to the next frame comes from the kernel's vblank events. 9 switcher shows and 45 Tab steps per run, two runs per setting, alternating.

| | KWin default (90 ms) | `DelayTime=0` (shipped) |
|---|---|---|
| Key → switcher on screen, with 3D (GPU), median | 148–154 ms | 61–72 ms |
| Key → switcher on screen, no 3D (llvmpipe, full look), median | 174–175 ms | 83–86 ms |
| First show after login, with 3D | 140–255 ms | 53–162 ms |
| Tab → next window highlighted, median / p95 | 20–22 / 29 ms | 20–22 / 29 ms |
| KWin CPU during the test, with 3D / no 3D | 3 % / 91–97 % | 3 % / 94 % |

- The look is unchanged: the thumbnail grid with window previews.
- A quick Alt+Tab (released before the switcher would have appeared) now shows the switcher for a moment, as Windows does.
- The 60 to 85 ms that remained were KWin building the grid with the previews: see the next section. Refresh rates above 60 Hz could not be tested: the VM's display offers none.

### The switcher is built once (measured 2026-12-08)

Where the time went, from trace points on KWin's own functions (uprobes) and the kernel's vblank events, 3D on, 7 windows:

| Step of one Alt+Tab with Thumbnail Grid | At (ms after the key) |
|---|---|
| Key read, shortcut found, window list built | 0.5 |
| Dialog and all cells created from QML | 22 |
| Window created, first layout, scene graph built, drawn | 47–51 |
| On screen (compositing and the wait for the display) | 61–75 |

KWin's Thumbnail Grid creates its dialog and every cell (preview, icon, caption, close button) for each Alt+Tab and deletes them when the keys are released. DelayOS ships its own layout with the same look, `/usr/share/kwin/tabbox/delay_grid` (`[TabBox] LayoutName=delay_grid`): the dialog and the cells live across shows, a cell belongs to a window instead of a row (the usual Alt+Tab only reorders the same windows, so cells move), and a cell keeps its close button once it has shown it.

| Median, two runs each | Thumbnail Grid | delay_grid (shipped) |
|---|---|---|
| Key → frame handed to the compositor, 3D on | 47–51 ms | 2.8 ms |
| Key → switcher on screen, 3D on | 55–57 ms | 9–12 ms |
| Key → switcher on screen, no 3D, 4 vCPUs (light profile) | 76–81 ms | 21–33 ms |
| Key → switcher on screen, no 3D, 16 vCPUs (full look by CPU) | 88–96 ms | 31–32 ms |
| Key → frame handed to the compositor, no 3D, 16 vCPUs | 52 ms | 5.3 ms |
| Tab → next window highlighted, 3D on | 3–5 ms | 2.1–2.4 ms |
| Tab → next window highlighted, no 3D | 21–23 ms | 21–22 ms |
| KWin CPU during the test, 3D on / no 3D 4 vCPUs / no 3D 16 vCPUs | 3 / 11 / 89 % | 1.5 / 6 / 77 % |

- The look is the same in screenshots of both layouts, including where the close buttons appear.
- Checked: click on a cell, the close button under the pointer, a window closed while the switcher is open (the grid shrinks), windows closed and opened between shows.
- With the switcher hidden, KWin's CPU while a window moves (6.0 % and 6.4 %) and its memory (392 MB and 392 MB) are the same with both layouts.
- Thumbnail Grid makes KWin log "Failed to allocate a graphics buffer for a swapchain" at every show; delay_grid does not.
- What is left: without a GPU every frame of the desktop takes llvmpipe 20 to 30 ms, which is the rest of the time to the screen there. The first show after a login still loads the layout (about 90 ms with 3D). KWin still destroys the dialog's window at every hide; keeping it would need a patched KWin for at most 1.5 ms, so KWin is not patched.

## Round 19: every DelayOS program measured again, micro-stutter (2026-12-08)

Target: the time DelayOS code spends between an input and the frame it hands to the compositor is 5 ms or less, and frames arrive evenly. Test VM `k1` (VMware, 4 vCPUs, 5.9 GB, 3D on, 1280×800, kernel 7.3.7-4-delayos, light profile; the VM shows a frame every 12.8 ms). Every number is a median of repeated runs, before and after measured alternately on the same VM while nothing else ran on the host. A change went in only when its gain was larger than the spread between runs.

### What changed

| Action | Before | After | Change |
|---|---|---|---|
| Capture tool: mouse released → editor window | 47.3 ms | 34.4 ms | the editor's image is decoded while the area is still being dragged |
| Calculator: start → first frame | 124.0 / 118.4 ms | 113.3 / 112.5 ms | the history drawer is built after the first frame |
| Files: start → first frame | 165.9 / 164.1 ms | 152.2 ms | rename field, menus, dialogs and the details pane are built at first use |
| Files: a key in the filter box, folder with 3,000 files | 21.5 ms | 11 ms | one pass over the names; a hidden window does not reload |
| Task Manager: first rows of the process list | 11.6 ms | 5.7 ms | no rebuild while the window is hidden |
| Task Manager: list of startup apps | 0.75 ms | 0.12 ms | |
| Login tasks (`delay-session-start`), CPU time | 110.2 / 103.7 ms | 102.6 / 98.2 ms | fewer processes started |
| `delay-gamemode status` | 6.4 / 7.3 ms | 3.9 / 3.1 ms | |
| Language setup at login (`delay-lang.sh`, pt_BR) | 2.9 / 3.4 ms | 2.2 / 1.7 ms | |
| `delay-perfmode get` | 4.8 / 4.6 ms | 4.4 / 4.3 ms | |
| Store, 앱 page: longest frame gap when the next 60 tiles arrive during a scroll | 59–64 ms (4 of 4 runs) | no gap (4 of 4 runs) | the tiles of a new block are made two per frame, one screen earlier |

Task Manager's efficiency mode now sets the I/O priority with one system call instead of loading a library for it. Unused code was removed (an install button component, bridge helpers, three script functions), and every DelayOS source file has a header in Korean that says what it does and who calls it.

### Input → frame handed to the compositor (shipped state)

| Action | Time |
|---|---|
| Notepad: a typed key | 0.3–9 ms, median 1.4 |
| Files: arrow keys in a folder | 1.5–3.9 ms |
| Task Manager: keys in the list | 1.0–2.7 ms |
| Drivers: keys | 1.1–4.1 ms |
| Start menu, panel and desktop: keys | median 1.2 ms |
| Start menu, all apps: a typed letter | 1.0–4.7 ms |
| Settings search: a letter after the first | 1.5–7 ms |
| Store search: a letter after the first | 2.4–5.3 ms |
| `delay-shell toggle` (what a shortcut runs) | 8.5 ms |
| Second start of an app that is already open (the window comes to the front) | 8–9 ms |

Over 5 ms, and why:

| Action | Time | Where the time goes |
|---|---|---|
| Store: keys on a page of tiles | 5–8 ms | the focus ring moves across tiles with shadows; drawing is 6–8 ms of it |
| Settings search, first letter | 12–14 ms | the result list is created at the first letter |
| Store search, first letter | 13–16 ms | the search page is created; results follow 230 ms after the last letter on purpose |
| Files: filter key, 3,000 files | 11 ms | the model is reset and about 60 visible tiles are filled again |
| Files: up into a folder with 3,000 files | 38–45 ms | reading the folder and sorting it |
| Capture tool: release → editor | 34 ms | writing the PNG, cropping, creating the editor window |
| Store: opening the 앱 page | about 220 ms | the first 60 tiles are built at once (three stalls of 56–86 ms) |
| Start menu: first open after login | 38 ms | built at first use; later opens 1.2 ms |
| Desktop menu: first right click | 47 ms | built at first use; later 10–11 ms |
| `delay-shell toggle`, second app start | 8–9 ms | starting a process and one D-Bus call; about 7 ms is the process start |

### Start → first frame (pre-started interpreter, quiet host)

| App | First frame |
|---|---|
| Terminal | 107 ms |
| Calculator | 113 ms |
| Capture tool | 133 ms |
| Task Manager | 135 ms |
| Notepad | 144 ms |
| Files | 152 ms |
| Drivers | 152 ms |
| Settings | 160–180 ms |
| Store | 290–300 ms (some starts 200 ms) |

Login: 5.37 s from the kernel to the desktop target on this VM, 3.67 s of it in user space. The two longest units, `delay-grub-btrfs.service` (5.2 s) and `delay-store-prefetch.service` (4.2 s), run beside the login and do not hold it.

### Tried and not included

| Change | Measured | Why it is not in |
|---|---|---|
| A loading screen drawn before each app's window is ready | first frame 315 / 342 / 438 → 200 / 298 / 308 ms, but the app became usable later: 260 / 249 / 333 → 277 / 280 / 382 ms; cold start 435 → 515 ms; a variant that waits for the Store catalogue 419–475 ms against 268–287 ms | it shows something sooner and makes the app usable later; decided against. It can be added later from these numbers. Boot screens are unchanged. |
| Reading the KDE colour file once, loading `json` and regular expressions at first use | no difference outside the spread | nothing gained |
| Copying to the clipboard in the background | not slower, not faster | the text was lost when the app closed right after copying |
| A built-in `mkdir` in the boot generator | — | failed on `/tmp` ("cannot chmod directory") |
| Lazy `tempfile` in `delay-eac` | 205 ms both ways | nothing gained |
| Settings and Store start changes (13 small ones) | Settings 179.5 / 194 against 177.6 / 205 ms; Store 318 / 334 against 302 / 302 ms | inside the spread on this VM |
| Shell: `delay-shell toggle` and all-apps typing changes | 8.3–9.2 against 8.5–8.8 ms; 1.0–4.7 ms both | inside the spread; two more need a compiled plugin or a machine with 8 GB |
| Store tiles of a block created by an asynchronous loader | hitch unchanged | the block still arrived in one frame |

KWin's memory grows by about 4.5 MB whenever any program is killed right after it started (also with Konsole); a normal close does not do it. It is not DelayOS code.

### Frame pacing (micro-stutter)

Measured two ways at once: the program's own frames (times between its buffer commits in the Wayland protocol log) and what reaches the screen (the kernel's page-flip events of KWin). The display interval in the VM is 12.8 ms; a frame counts as late above 25 ms. Wheel and pointer input came from a script at a steady pace (a wheel step every 16 ms, a pointer step every 8 ms), three runs per scene.

| Scene | On screen: p50 / p99 / p99.9 / max (ms) | Late frames | Program's own frames: p99 / max (ms) |
|---|---|---|---|
| Files, 3,000 files: wheel scroll | 12.8 / 13.6 / 13.7 / 13.7 | 0 of 675 | 13.8–15.4 / 15.6–17.6 |
| Task Manager: wheel scroll | 12.7 / 13.6 / 13.7 / 13.7 | 0 of 676 | 13.9–14.4 / 16.5–17.8 |
| Window moved with the pointer | 12.8 / 13.6 / 14.3 / 15.6 | 0 of 878 | — |
| Alt+Tab, five times | 12.7 / 13.3 / 13.6 / 13.6 | 0 of 117 | — |
| Settings: wheel scroll | 12.6 / 13.4 / 13.5 / 13.5 | 0 of 224 | 31 / 31 (6 % of its frames take two intervals; the screen stays even) |
| Store, 앱 page: wheel scroll, before | 12.8 / 13.8 / 63 / 64 | 2 per run (two gaps of 56–64 ms) | 15–17 / 60–81 |
| Store, 앱 page: wheel scroll, after | 12.9 / 13.7 / 47 / 47 | 1–2 per run (one gap of 46–63 ms) | 14–15 / 48–59 |
| Start menu opened and closed, five times | 12.5 / 27–29 / 29 / 29 | 1–3 of 70 | — |
| Control Center opened and closed, five times | 12.1 / 46–62 / 62 / 62 | 2–3 of 78, all at the first open | — |
| Notification banner, three times | 13–15 / 27–28 / 28 / 28 | 1–2 of 52 | — |
| Files: window resized with the pointer | 29 / 30 / 31 / 31 | 60–70 % | 36 / 37–40 (median 15–17) |

What was fixed: the Store's 앱 page built each further block of 60 tiles in one go in the middle of a scroll, a gap of about 60 ms on the screen each time. The tiles of those blocks are now made two per frame and one screen earlier; that gap is gone in 4 of 4 runs (and in 9 of 10 runs before it was there).

What is left, and where it comes from:

- Store, 앱 page: one gap of 46–63 ms about 0.2 s into the first scroll of the page, in most runs, before and after. In a run with Qt's frame timing log the Store did no work at that point (preparing and drawing a frame took 0 to 1 ms, the longest wait for the compositor was 29 ms), so it is not in the tiles; the cause is not found.
- Control Center: two gaps of 45–62 ms at its first open after login, none at later opens. With 8 GB or more the panel is built invisibly after login (first open 61 to 139 ms otherwise, see above); the test VM has 5.9 GB, where this is left out on purpose to save memory. The Start menu's first open costs 38 ms once.
- Resizing a window: every size needs a new buffer and a new layout, and the VM's display then shows every second frame. A folder with 14 files and one with 3,000 give the same numbers, so it is not the file list.
- Half rate in the VM: in some runs the screen is updated only every second interval (29 ms) for the whole scene. It happened with the Store (3 of 3 runs on the home page), Settings (2 of 9), a maximised Files window (2 of 5), a window move (1 of 6), Alt+Tab (1 of 6), and also with `es2gears_wayland`, a stock OpenGL demo with no DelayOS code (1 of 2 runs), and while only the pointer moved. In those runs the programs still hand over a frame every 12.8 ms and spend 0 to 2 ms on one (Store: drawing up to 6–8 ms). It is the compositor's timing on VMware's virtual display, it comes and goes between runs, and it could not be tied to anything DelayOS does. KWin is not patched.

Checked and ruled out on this VM: swap (25 MB used, no swapping during the tests), background timers (the shortest DelayOS or system timer is hourly; `snapper-cleanup` hourly, the rest daily or weekly), work in the programs between frames (GUI thread stalls logged by a 4 ms timer: none above 29 ms outside the cases in the table). Not measurable in a VM and still to be done on a real PC: CPU frequency and idle states, interrupts, variable refresh rate, and a game's frame pacing (the VM has no game; the OpenGL demo above ran at an even 12.8 ms in one run and at half rate in the other).
