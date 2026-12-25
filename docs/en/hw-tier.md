# Hardware tier (hw tier) and low-end PCs

On every boot, DelayOS sorts the PC into one of four tiers and stores the result in one place. The shell, apps, and system settings
read this file instead of each probing the hardware again (reading takes about 0.1 ms, a plain `read` with no process).

## Tier files (the format other components read)

`delay-hwtier.service` (`/usr/lib/delayos/delay-hwtier`) writes them once per boot, after `delay-render-detect`
and before the login screen. All are world-readable (0644) and replaced atomically (temp file → rename).
If a file does not exist yet (before the service has run), treat the tier as `high`.

| File | Format | How to read |
|---|---|---|
| `/run/delay/hwtier` | One word: `potato` / `low` / `mid` / `high` | Shell: `read -r t < /run/delay/hwtier`, Python: `open(...).read().strip()` |
| `/run/delay/hwtier.env` | `KEY=value` lines (can be sourced with `.` in a shell) | `. /run/delay/hwtier.env` |
| `/run/delay/HwTier.qml` | `QtObject` | `Loader { source: "file:///run/delay/HwTier.qml" }` → `item.tier` |

Keys in `hwtier.env` (`VERSION=1`):

| Key | Value |
|---|---|
| `TIER` | potato, low, mid, high |
| `RAM_MB` | MemTotal (MB) |
| `CPUS` / `CORES` | Number of online logical CPUs / number of physical cores |
| `GPU_KIND` | dgpu, igpu, virtual, none (if there are several: one that has a kernel driver before one that has none, then dgpu > igpu > virtual) |
| `GPU_VENDOR` | amd, intel, nvidia, vmware, virtio, other, none |
| `GPU_DRIVER` | Kernel driver (amdgpu, i915, xe, nvidia, nouveau, radeon, vmwgfx, ...) |
| `VULKAN` | 1 / 0 (based on the driver; 0 for software rendering) |
| `RENDER` | hardware / software (`/run/delay/render`, whether llvmpipe is used) |
| `ROOT_DISK` | nvme, ssd, hdd, unknown (the disk holding the root file system, looking through LUKS) |
| `REASON` | Why this tier was chosen (human-readable text) |

QML properties: `tier`, `ramMb`, `cpus`, `cores`, `gpuKind`, `gpuVendor`, `vulkan` (bool), `software` (bool), `rootDisk`.

To force a tier: `TIER=low` in `/etc/delay/hwtier.conf`, or the kernel option `delay.tier=low`.

Lite edition: a Lite installation starts with the potato look whatever the hardware (no blur, no animations, opaque surfaces, no pre-started app interpreter or pre-built popups, background timers wait for idle) and caps zram at 8 GB instead of 16 GB. `TIER=...` in `/etc/delay/hwtier.conf` overrides it; switching to Full in the Store gives the hardware tier back after a restart ([install-edition.md](install-edition.md)).

### Criteria (the first match from the top)

| Tier | Condition |
|---|---|
| potato | RAM ≤ 4.5 GB, or logical CPUs ≤ 2, or software rendering (no GPU acceleration) |
| low | RAM ≤ 8.5 GB, or CPUs ≤ 4, or an old iGPU without Vulkan, or the root is on an HDD |
| mid | RAM ≤ 16.5 GB, or no dGPU |
| high | Everything else |

The RAM thresholds allow for the fact that a PC with "4 GB / 8 GB / 16 GB modules" shows slightly less in MemTotal.

## System settings per tier (applied by delay-hwtier)

| Item | potato | low | mid / high | Reason |
|---|---|---|---|---|
| sched-ext (scx_lavd) | Not loaded, kernel BORE | Not loaded, kernel BORE | Not loaded, kernel BORE | Round 17: BORE is the default on every tier (measured wake-up latency 484 µs avg / 2.8 ms p99 against scx_lavd 1574 µs / 17.2 ms, docs/reports/round17.md). sched-ext only starts when chosen in Settings › System › Tools › CPU scheduler (experimental) |
| zram compression | lz4 (when CPUs ≤ 2) | zstd | zstd | What a 2-core PC waits on during swapping is compression speed (lz4 is about 3x faster). Size follows the existing rule (RAM×1, ×1.5 under 3 GB, ×2 under 1.5 GB) |
| journald | On disk (the normal 50 MB), written every 10 minutes (errors at once), only when the root is on an HDD (or unknown). Default on SSD | Default | Default (50 MB on disk) | Fewer writes to a slow disk. 2026-12-14: no longer memory only (volatile): after a restart the records of a crash or freeze and the coredumpctl list were gone. 2026-12-01: fixed low raising the limit to 200 MB instead, and records disappearing at the next boot on an SSD potato PC (bughunt D-10) |
| Timers (keyring sync, fstrim, daily snapshot) | No catch-up right after boot, random delay up to 6 hours. fstrim (round 19) keeps its catch-up, delayed by the same random time: without it the weekly TRIM only ran on a PC that was on at Monday 00:00 to 06:00 | Same | Default | So the disk and CPU are not woken up during use |
| HDD root read-ahead | 2 MB | 2 MB | — | Sequential loading is bound by seeks |
| App pre-start server (prefork) | None (the app-side `prefork.py` reads this file) | Yes | Yes | About 60 MB resident |
| MGLRU `min_ttl_ms` | 0 if RAM is under 1.5 GB, 1000 above that | Same | 1000 | Protecting a 1-second working set during boot (when every page is younger than 1 second) invokes the OOM killer on small RAM: the cause of the 512 MB black screen (bughunt D-1). It is based on RAM, separate from the tier |

zram and journald are settings read only at boot, so they apply from the boot after the tier changes (`/etc/systemd/*.conf.d/90-delay-tier.conf`,
rewritten on every boot; use a different file name for values you set yourself). No kernel options were changed (no measured benefit).
Per-tier adjustment of KWin effects, animations, and widgets is done on the shell side (`etc/xdg/plasma-workspace/env/delay-hwtier.sh`), which reads the same files.

## Power source (mains power / battery)

Next to the tier, a few settings follow the power source. Each is a small script under `/usr/lib/delayos` started by a udev rule
(`62-delay-*.rules`) when the device appears and when a mains supply goes online or offline; nothing polls.
A PC counts as "on battery" only when a mains supply reads offline **and** it has a battery of its own (round 19: batteries of mice,
keyboards and headsets, scope `Device`, do not count). A desktop or mini PC whose firmware lists an AC adapter that reads "offline"
used to get the battery settings.

| Setting | Mains power, desktops | Battery | Script |
|---|---|---|---|
| PCIe ASPM policy | `performance` | firmware default | `delay-pcie-pm` |
| NVMe idle power states (APST) | off | kernel default (up to 100 ms wake-up) | `delay-pcie-pm` |
| SATA link power management | `max_performance` | the port's own value | `delay-pcie-pm` |
| Wired NIC: EEE, ASPM L1, USB adapter autosuspend | off | as before | `delay-net-latency` |
| Wi-Fi power saving | off | on (Intel cards: see `etc/modprobe.d/delay.conf`) | `delay-wifi-pm` |
| Onboard sound power saving | off | as before | `delay-audio-pm` |
| USB Bluetooth adapter autosuspend (round 19) | never | never while a device is connected; allowed with nothing connected | `delay-power-bt` |
| PCI devices' runtime power management (round 19, **opt-in**) | untouched | `auto` for devices that say `on`, except graphics, network, NVMe, USB controllers, Intel ME | `delay-power-pci` |

- Bluetooth: `options btusb enable_autosuspend=0` alone did not keep the adapter awake. systemd's hardware database lists most Intel,
  Realtek, MediaTek and Qualcomm adapters, and `60-autosuspend.rules` switched autosuspend on for them when the USB device appeared,
  on desktops too. `62-delay-power-bt.rules` runs after that and has the last word.
- PCI runtime power management is off unless `/etc/delayos/battery-pci-pm` exists (`sudo mkdir -p /etc/delayos && sudo touch
  /etc/delayos/battery-pci-pm`; remove the file to turn it off). It needs a real laptop to judge (which devices misbehave when they
  sleep differs per model), so it is not a default. What it changed is listed in `/run/delay-power-pci` and put back on mains power.
- `delay-pcie-pm` now gets told what appeared (`nvme`, `sata hostN`) and only looks at that; a board with eight SATA ports ran the
  whole script eight times at boot.

## All tiers: reducing idle memory

| Change | Location | Measurement (PSS) |
|---|---|---|
| Do not start the GTK portal in the Plasma session | `usr/lib/systemd/user/xdg-desktop-portal-gtk.service.d/10-delay-ondemand.conf`, `etc/xdg/xdg-desktop-portal/kde-portals.conf` | Portal total 30.1 → 18.9 MB (−11 MB). The KDE portal handles file choosers, settings (color scheme), and notifications. Only the Lockdown interface is turned off (unused). The package stays (gtk4, kde-gtk-config, and Lutris depend on it) |
| Turn off 7 kded6 modules (kded_bolt, kameleon, screenreader, smbwatcher, wpad_detector, kded_accounts, baloosearchmodule) | `etc/xdg/kded5rc` | kded6 28.4 → 23.9 MB, and no root helper process that kameleon started at every login |
| scx_lavd (not loaded by default since round 17) | Table above | 13 MB + boot CPU |

### Measurements (VMware, 45 seconds after login, Getting Started wizard completed, before/after on the same VM)

**potato** — 2 vCPU, 3 GB (MemTotal 2962 MB), 3D off (llvmpipe), SATA (the kernel sees it as an HDD):

| | Before | After |
|---|---|---|
| `free` used | 920 MB | 904 MB |
| Whole-session PSS | 758.5 MB | 728.7 MB |
| Excluding test-only processes (vmtoolsd ~38 MB, measurement agent 17 MB) | ≈ 704 MB | ≈ 674 MB |
| Boot (userspace) | 3.30 s | 2.94 s |
| Login → plasmashell ready | 1.11 s | 0.98 s |
| Time until the window appears: Settings / Store / Files (second launch) | 308 / 268 / 304 ms | 286 / 286 / 300 ms |

**potato, 2 GB** (same VM, MemTotal 1957 MB, after applying tier settings: zram lz4 2.9 GB, journald volatile):
`free` used 836 MB, session PSS 729 MB, swap 0 while idle, boot userspace 3.41 s, login → plasmashell 1.27 s,
windows: Settings 847 → 409 ms (first → second), Store 489 → 403 ms, Files 505 → 673 ms. The desktop and apps start without swapping.

**low** (4 vCPU/8 GB VM; the kernel sees the SATA virtual disk as an HDD and RAM ≤ 8.5 GB, so "low"; 3D on, vmwgfx):

| | Before | After |
|---|---|---|
| Whole-session PSS | 814.6 MB | 802.6 MB |
| `free` used (including vmwgfx's 3D buffers) | 1340 MB | 1337 MB |
| Windows: Settings / Store / Files (second) | 494 / 423 / 435 ms | 462 / 565 / 483 ms (within VM noise) |

### What remains and the floor (potato, after)

| Process | PSS | Whose share |
|---|---|---|
| kwin_wayland | 218.5 MB | Shell (mostly llvmpipe's GL buffers; 149 MB on a 3D VM) |
| plasmashell | 162.8 MB | Shell |
| kded6 | 25.8 MB | System (the remaining modules are the ones in use: network, Bluetooth, notifications, disk status, etc.) |
| fcitx5 | 21.8 MB | Korean input (required) |
| xdg-desktop-portal (+kde) | 18.9 MB | Flatpak, file chooser |
| Xwayland | 18.7 MB | fcitx5 connects to it at login for XIM (Korean input in Wine and X11 games), so it is always running |
| wireplumber, pipewire | 22 MB | Sound |
| powerdevil, ksecretd, kaccess, polkit agent, NetworkManager, systemd, ananicy-cpp, kactivitymanagerd | 9–14 MB each | Needed |

We see the floor of a KDE Plasma 6 Wayland session at about **600–650 MB PSS** in this configuration. What more could be cut on the system side
would only mean losing features (Korean XIM, accessibility, secret storage). The rest of the big share (kwin + plasmashell = 381 MB, 52 %) is on the shell side.

### Tried but not included

- **KWin QPainter compositing (`KWIN_COMPOSE=Q`)**: KWin 6.8's DRM backend does not support it, so the session does not start
  ("Could not fulfill the requested compositing mode", kwin_wayland core dump). Only llvmpipe GL is possible.
- **delay-welcome 81 MB**: It runs only until you log in for the first time and finish the wizard (`--autostart` exits
  immediately without loading Qt after completion). It is already first-boot only, so it was left unchanged.
- **Lock screen**: `kscreenlocker_greet` is 387 MB RSS on llvmpipe (when locked after a 5-minute wait). The lock screen is on the shell side.
- **preload (HDD read-ahead daemon)**: Not in the official repositories (AUR), and its effect overlaps with read-ahead.

## Performance modes (Normal / Gaming / Power saver / Minimal)

The hardware tier is decided by the PC; the performance mode is chosen by the user. Click once on the "Performance mode" chip in Control Center, or in Settings › System › Power ›
Performance mode (Korean UI: 제어 센터, 설정 › 시스템 › 전원 › 성능 모드, "성능 모드"), and a confirmation card listing what changes appears; "Switch" ("전환") applies it right away (no logout).
The mode is saved in `~/.config/delayos/perfmode` and persists across logins (`/etc/xdg/autostart/org.delayos.Session.desktop`
→ `delay-perfmode login`), and when you change to another mode, everything that was changed is restored.

| Mode | What it does (`/usr/local/bin/delay-perfmode`) |
|---|---|
| Normal (일반) | Changes nothing: the default of this PC's tier (the layers above as they are) |
| Game mode (게임 모드) | `delay-gamemode on` (the 게임 모드 switch in the Control Center, the same state as Win+G) |
| Power saver (절전) | Power profile power-saver, screens faster than 60 Hz are set to 60 Hz at the same resolution (kscreen-doctor), the low tier's KWin settings + blur off, animations 0.15 (40 % shorter; potato stays 0), opaque panel, opaque instead of glass (Theme.lite) |
| Minimal (최소) | The potato tier as is (per-frame effects off: blur, contrast, rounded-corner shaders, translucency, genie, slide popups, etc.; animations 0), opaque panel, Theme.lite, app pre-start server (prefork) stopped and not restarted, no popup pre-creation from the next login |

How it is applied: the tier layer (`XDG_CONFIG_DIRS`) is read only at login, so the same keys are written to the user files (`kwinrc`, `kdeglobals`)
and the previous values ("none" if there were none) are kept in `~/.local/state/delayos/perfmode.save`. KWin effects are unloaded/loaded immediately over D-Bus
(`loadedEffects` is saved before the switch and restored to exactly that state), with a single `reconfigure`. The animation speed is followed immediately by
KWin, Plasma, and apps through KConfig change notifications. The shell's opaque glass is `Theme.perfMode` (shell: `delay-shell query perfmode`, apps: kdeglobals
`[DelayOS] PerfMode`). When reverting, it reverts only if the current value is one this script wrote (settings the user changed in the meantime are kept).
Time taken for a switch: `delay-perfmode set` 0.13 s (Minimal → Normal, 8 GB VM; the chip on the confirmation card changes on the frame after the click).

The mode file has one format (`MODE=<normal|gaming|saver|minimal>`, `#` comments allowed). The user's choice is
`~/.config/delayos/perfmode`, and the system default is `/etc/delay/mode.conf` (older "Minimal" installations had
`MODE=saver` there; the Lite edition writes none: its light look comes from delay-hwtier, docs/en/install-edition.md). The user's choice wins; if there is none, the system default
is followed: on the first login of such a PC, `delay-perfmode login` fully applies that mode once, and from then on it becomes the user's choice.

### Idle memory in Minimal mode (measured, 60 seconds after login, PSS of all user processes, 2 runs alternating)

| VM | Normal | Minimal (fresh login) | Switch to Minimal directly (30 seconds later, no logout) |
|---|---|---|---|
| 4 vCPU / 8 GB / 3D (tier high) | 688 / 687 MB | **614 / 623 MB** (plasmashell 265 → 196 MB: no popup pre-creation) | 681 / 690 MB (no change) |
| potato: 2 vCPU / 3 GB / no 3D (llvmpipe) | 636 / 650 MB | 646 / 648 MB | 652 / 662 MB |

- On an 8 GB PC, Minimal uses about 70 MB (10 %) less, and that share comes from the next login (popups already created cannot be reclaimed while running;
  see the shell-popups notes). What changes with a direct switch is the per-frame effects (GPU/CPU time) and the look.
- On the potato tier, Minimal is already the same as that PC's default, so there is no further reduction. The floor of this configuration is about 640–650 MB (see "What remains and the floor" above),
  and the big remaining shares are kwin_wayland (llvmpipe 224–232 MB) and plasmashell (161–163 MB).
- The number on the confirmation card is the 8 GB measurement (about 620 MB, `minimalMb` in `DelayUI/PerfModes.js`).
- The "Lite session" (sway, `delay-lite.desktop`) cannot be used instead of Minimal mode: it needs a logout and has no DelayOS shell (Control Center, dock,
  Korean menu). In exchange it is the path with the least memory: **157 / 163 MB** PSS idle on the potato VM (sway 18, Xwayland 31,
  nm-applet 31, fcitx5 22 MB, etc.).
- Fixed: on a PC without GPU acceleration (`/run/delay/render` = software: a VM without 3D, a card without a driver), the Lite session
  ended the same second it started and returned to the login screen (wlroots: "EGL_NOT_INITIALIZED … Failed to create renderer"). It had been tested only
  on a VM with 3D on. `delay-lowmem-session` now uses `WLR_RENDERER=pixman` (the CPU renderer) on such PCs, and if sway still exits
  with an error within 5 seconds, it starts once more with pixman. Also, the background path in `sway-lite.conf` was a nonexistent `.jpg`, so a config error bar (swaynag,
  11 MB) appeared every time: changed to DelaySilk's `.png`.

## Full look drawn by the CPU: what it costs (measured 2026-12-07)

A PC without a usable GPU driver but with 16 or more CPU threads and 8 GB of RAM keeps the full look (`delay-render-detect`, `full_look`). Measured in a VMware VM with 16 vCPUs (host Ryzen 9 9950X3D), 8 GB, no 3D (llvmpipe), 1280×800, ISO 2026.12.07. CPU is the share of one core used by `kwin_wayland` (and `plasmashell`) while a script moves a window (8 s), maximizes and restores it 12 times, or the Start menu opens and closes 8 times. Frames are counted from the kernel's vblank events. Each line is the median of 2 to 5 logins; the order of the variants was reversed for the second pass.

| Variant | Move: KWin CPU | Move: frames in 8 s | Maximize: KWin CPU | Start menu: KWin / plasmashell CPU |
|---|---|---|---|---|
| Mesa default (16 llvmpipe threads) | 345 % | 265–405 | 73 % | 126 % / 8.6 % |
| `LP_NUM_THREADS=4` | 208 % | 266–267 | 48 % | 74 % / 5.1 % |
| `LP_NUM_THREADS=8` | 226 % | 266–267 | 50 % | 95 % / 7.7 % |
| `LP_NUM_THREADS=12` | 277 % | 389–418 | 63 % | 115 % / 7.7 % |
| plasmashell with `QT_QUICK_BACKEND=software` | 335 % | 263–378 | 75 % | 80 % / 1.1 % |
| **12 threads + plasmashell software (shipped)** | **297 %** | 265–317 | **66 %** | **70 % / 1.2 %** |
| For comparison: software profile, 4 vCPUs | 22–27 % | 373–398 | 9 % | 4 % / 0.7 % |
| For comparison: the same VM with 3D (GPU) | 5.7 % | 487 | 3.5 % | 1.4 % / 1.2 % |

What was decided:

- **plasmashell on Qt Quick's CPU scene graph, also in this case.** The panel, the Start menu and the control center look the same in screenshots, KWin needs 80 instead of 126 % while the Start menu opens, and plasmashell itself 1 instead of 8 %.
- **12 llvmpipe threads instead of 16.** 12 to 14 % less CPU in every test with the same or more frames. With 4 or 8 threads the CPU share is lower still, but a moving window never gets past one frame in 30 ms (33 per second), so they were not taken.
- Idle is 0 % in every variant.
- Limits: on llvmpipe the full look reaches 33 to 50 frames per second in this VM, at about 3 cores. The software profile draws the same window move with a quarter of a core and more frames, and a GPU with 6 % of a core. One VM size and one resolution were measured, no real PC without a GPU driver.

Both settings apply only when `delay-render-detect` chose the full look because of the CPU: `/run/delay/plasmashell.env` and `/run/delay/lp-threads` (read by `/etc/xdg/plasma-workspace/env/delay-render.sh`). With a GPU neither file exists; `LP_NUM_THREADS` set by the user wins.
