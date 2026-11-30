# Bug hunt, area C: gaming and app runtimes (2026-12-01)

Scope: Steam and Proton, Wine (ntsync, Wine-Wayland, CJK fonts, DXVK/VKD3D, wine-mono/gecko, `.exe` double-click),
`delay-game` / `delay-gamemode` / `delay-gamemode-root` / gamemoded hooks, per-game environment, DelayStrap + Sober,
Android (Waydroid), Distrobox "다른 리눅스 앱", winboot (Windows game switch), controllers, PipeWire quantum.
Not in scope (the user said no): the DelayStrap overlay, a GameBanana browser.

Test bed: VM `cgame` (VMware Workstation, headless `nogui`, UEFI, 4 vCPU, 8 GB, 3D on, vmwgfx, no Vulkan, NAT), live
session of `delayos-2026.12.01-x86_64.iso` (hw tier `low`), an 80 GB SATA disk bind-mounted over `/home/live`,
`/var/lib/flatpak`, `/var/lib/waydroid`, `/var/lib/containers`. Driven through the root HTTP agent (`tools/vm/agent.py`)
and `asuser` (commands in the Plasma session; `systemd-run --user` where polkit must see an active session subject).
wine-staging/mono/gecko/winetricks installed from the ISO's own package folder (as the full edition does).
"Offline" = an nftables table rejecting all output except the agent's port. Repository files copied over the ISO's
to test a fix; old = ISO file, new = repository file, run alternately where timings are compared.
Static tools inside the VM: shellcheck (`-S warning`), pyflakes, gcc `-Wall -Wextra`.

Status: PASS, FIXED (bug found, fixed, retested; see "Bugs"), N/T (not tested, reason given).

## Matrix

### Static
| ID | Test | Status | Notes |
|---|---|---|---|
| S1 | shellcheck of every area-C shell script | FIXED | only SC2206 in `delaystrap` (unquoted constant, quoted) |
| S2 | pyflakes of dsback, delay-strap, delay-steam-compat, androidctl/androidback, linuxapps, storegames, winboot, winengine | FIXED | unused imports/variable in `androidctl.py`, `engine.py` (removed) |
| S3 | gcc -Wall -Wextra of `delaystrap/launch.c` (-static, as delay-cache-build) | PASS | no warnings, also after the change (`-Wwrite-strings` would flag the string literals; not used by the build) |
| S4 | DelayStrap QML -> backend call names | PASS | all 31 `dsback.*` calls exist |
| S5 | manual review of every file above | done | findings are the bugs below |

### Gaming mode and GameMode hooks (gamemoded 1.8.2, real hooks, `tools`: fake game = copy of `sleep` under `gamemoderun`)
| ID | Test | Status | Notes |
|---|---|---|---|
| G1 | toggle on/off restores power profile, sched-ext mode, irqbalance + timers, PipeWire quantum, KWin effects, animation speed | PASS | compared field by field before/after |
| G2 | game start/end through gamemoded | PASS | |
| G3 | game killed with SIGKILL mid-session | PASS | restored 1.5-4 s after the kill (gamemoded reaper) |
| G4 | two games at once | PASS | boost stays until the last one ends |
| G5 | toggle on -> game -> toggle off -> game end | PASS | |
| G6 | game -> toggle on -> game end -> toggle off | PASS | |
| G7 | gamemoded itself killed mid-game | FIXED | bug 1 |
| G8 | Meta+G twice quickly | FIXED | bug 2 |
| G9 | session ends while gaming mode is on, next status | FIXED | bug 3 |
| G10 | X3D `amd_x3d_mode`, cpufreq governor/EPP, amdgpu power level, sleeping dGPU, X3D already `cache` (udev) | PASS | mocked sysfs (tmpfs over `/sys/...` in a private mount namespace): frequency->cache->frequency, powersave/balance_performance restored, i915 card untouched, suspended dGPU untouched, `cache` from udev not recorded |
| G11 | scx_lavd: Auto -> Gaming -> Auto | PASS | |
| G12 | timings | see Optimisation | |
| G13 | gaming.conf with CRLF line ends | FIXED | bug 4 |

### Per-game environment (`delay-game`, fake game prints its environment and timer slack)
| ID | Test | Status | Notes |
|---|---|---|---|
| E1 | defaults: immediate present mode, SDL wayland,x11, PROTON_ENABLE_WAYLAND, timer slack 1 ns | PASS | |
| E2 | present_mode=fifo, proton_wayland=0, fps_cap=141, garbage fps_cap | PASS | |
| E2b | CRLF gaming.conf | FIXED | bug 4 |
| E3 | gamescope=1 argument building (-W/-H from the display, --mangoapp, user args) | PASS | |
| E3c | inside gamescope (Steam gaming session) | FIXED | bug 5 |
| E4 | user-set variables win | PASS | |

### Steam / Proton / Wine
| ID | Test | Status | Notes |
|---|---|---|---|
| W1 | Steam first run | PASS | bootstrap + client update + login window (English UI on a Korean system, see notes) |
| W2 | `delay-steam-compat` | FIXED | bug 6, 7; rc 3 while Steam runs, writes after it quit, steam_dev.cfg written |
| W3 | proton-delayos preferred when installed | PASS (fake tool dir) | the package is not in any repository yet; selection only |
| W4 | free game install + launch through Steam | N/T | needs a Steam login; credentials are not entered by the agent |
| W5 | ntsync | PASS | `/dev/ntsync` 0666, module loaded, wineserver holds ntsync fds (wine-staging 11.23) |
| W6 | Wine CJK fonts hook | PASS | pacman hook ran on install, `--check` 0, new prefix has the Gulim/Batang/Dotum -> Noto CJK KR replacements |
| W7 | wine-mono / wine-gecko offline | PASS | system packages used, no download prompt offline |
| W8 | `.exe` double-click online/offline | FIXED | bug 8 |
| W9 | DXVK / VKD3D | N/T | the VM has no Vulkan (vmwgfx); bundled in Proton, winetricks path reviewed (bug 8 marker) |
| W10 | Windows launchers in the Store | partial | Store logic reviewed (winboot games need Windows, launchers are Flatpaks); `.exe` launcher installers not run (no published checksum to verify) |

### DelayStrap / Sober
| ID | Test | Status | Notes |
|---|---|---|---|
| R1 | launch.c vs bash parity (fake flatpak/gamescope/taskset/delay-strap in a mount namespace), 11 cases | FIXED | bugs 10, 11 |
| R2 | Sober missing -> window `--install` with the link | PASS | both versions |
| R3 | Sober install from Flathub, update, launch | N/T | 1.7 GB proprietary Flatpak and Roblox needs an account; install path shared with the Store installer |
| R4 | roblox:// handler | PASS (static) | desktop entry MimeType, `/etc/xdg/mimeapps.list`; links and `roblox-player:` reach `flatpak run` unchanged |
| R5 | config.json: header, unknown keys, -orig/-bak, broken file untouched | FIXED | bug 9 (restore) |
| R6 | presets incl. potato on the first run of a low-tier PC, switching back | FIXED | bug 12 |
| R7 | window pages | N/T here | UI pages are area B; every backend call they use exists (S4) and was exercised in R5/R6 |

### Android (Waydroid 1.6.3, LineageOS 20 VANILLA, SwiftShader)
| ID | Test | Status | Notes |
|---|---|---|---|
| A1 | first setup | PASS | 35 s download + extract, container stays disabled |
| A2 | on-demand start, stop after the last window | PASS | stop 13-14 s after the last window, nothing left |
| A3 | F-Droid client, F-Droid app, .apk double-click | N/T this round | unchanged code, verified 2026-11-30 (docs/android-linux-apps-test.md) |
| A4 | per-app windows, entries | PASS | two windows with Korean titles, `StartupWMClass=waydroid.<pkg>`, actions |
| A5 | supervisor races (mocked Waydroid: launch during stop, slow window, install) | FIXED | bugs 13, 14 |
| A6 | leftover `delay-sys-helper android-init` | FIXED | bug 15 |
| A7 | warm launch time | optimised | see Optimisation |

### Distrobox "다른 리눅스 앱" (galculator + gnome-mines per distribution)
| ID | Test | Status | Notes |
|---|---|---|---|
| L1 | Debian install/run/remove | PASS | install 52 s |
| L2 | Ubuntu install/run/remove | PASS | install 99 s, container stopped after the app closed |
| L3 | Fedora install/run/remove | PASS | install 91 s |
| L4 | .deb/.rpm file from outside the home folder | PASS | 21-47 s; now through `/run/host` |
| L5 | uninstall cleanup | FIXED | bug 16 (the person's own container was deleted) |

### winboot
| ID | Test | Status | Notes |
|---|---|---|---|
| B1 | Linux side without Windows: status, arm (valid, bogus id, --setup), disarm, usage, --store-json, --list, --session-start | PASS | correct `no_windows` blocker JSON, no crash |
| B1b | .exe of an anti-cheat game -> "실제 Windows" offer | PASS | VALORANT.exe, FortniteLauncher.exe, TslGame.exe, r5apex.exe, LeagueClient.exe matched; putty.exe not |
| B2 | return-to-DelayOS dialog (Windows side) | N/T | needs a Windows boot of wintest; unchanged code |
| B3 | personal ISO setup page (hidden Windows) | static | Windows size clamps to the disk (`onMaxGbChanged`), blockers reviewed; install not run (area A owns the installer, hours per run) |

### Input and audio
| ID | Test | Status | Notes |
|---|---|---|---|
| I1 | uinput Xbox 360 pad (BUS_USB 045e:028e) | PASS | event + js node, `ID_INPUT_JOYSTICK=1`, uaccess ACL for the user, events readable; `/dev/uinput` user-writable (Steam Input) |
| I2 | PipeWire quantum under a playing pulse stream | PASS (switch) | 1024 -> 256 -> 1024; client xruns rose under the forced 256 in the VM, see "Not verified" |

## Bugs

| # | Severity | Component | Bug | Fix | Commit |
|---|---|---|---|---|---|
| 1 | high | delay-gamemode-root | gamemoded killed/crashed/restarted mid-game: the game flag stayed until reboot, CPU boost, paused timers and irqbalance stayed on even after the toggle was switched off | flag holds gamemoded's pid; dead pid = no game (root `off`, and `status` at login triggers it) | 5ed9f7a |
| 2 | medium | delay-gamemode | two quick Meta+G presses: pill on, everything else off (race between on and off) | on/off/toggle serialized with a lock | 5ed9f7a |
| 3 | medium | delay-gamemode | session ended while gaming mode on: root side stayed boosted after the next login | `status` switches the root side off when the user state is gone | 5ed9f7a |
| 4 | low | delay-gamemode, delay-game | gaming.conf with CRLF: every value ignored ("fifo\r") | strip `\r` | 5ed9f7a, 2f21499 |
| 5 | medium | delay-game | inside gamescope PROTON_ENABLE_WAYLAND / SDL wayland made games fail or open outside gamescope; present mode set in the Steam gamescope session against the doc | not set inside gamescope unless `--expose-wayland` | 2f21499 |
| 6 | low | delay-steam-compat | oldest of two proton-cachyos builds picked | newest by version | e449d19 |
| 7 | low | delay-steam-compat | `--force` edited a game's entry before `"0"`; parse-back refused, nothing changed | replace the `"0"` value by position | e449d19 |
| 8 | high | delay-open | with umu-launcher installed every `.exe` went to umu/GE-Proton; offline without a cached Proton + runtime nothing opened (Wine, mono, gecko installed); winetricks marker written even when the download failed | system Proton first; umu only when it can start; else Wine (own prefix when the shared one is Proton-made) | 58714b4 |
| 9 | medium | dsback | 백업 복원 always failed for Sober's own file (`//` header vs `json.load`) | parse like the config itself | 8518183 |
| 10 | medium | launch.c / delaystrap | gamescope=1 opened 1280x720, Roblox drawn at 720p | `-W/-H` of the first connected display | 8518183 |
| 11 | low | delaystrap (bash) | hand-edited launch.conf values passed through (Roblox did not start) | same value filter as launch.c | 8518183 |
| 12 | low | dsback | leaving 포테이토 kept its memory cap under every preset | dropped unless typed by the user | 8518183 |
| 13 | high | androidctl | an app opened while the supervisor was stopping Android started into the dying session: no window, no supervisor left | supervisor keeps the job lock through the stop; launch waits and starts Android again | ae2eecf |
| 14 | low | androidctl | closing one app while another is still loading: Android stopped before the second window (GRACE 12 s) | a launch waits for one more window than it saw (or than the lowest count since), bounded by FIRST_WINDOW | ae2eecf |
| 15 | medium | delay-sys-helper | `android-init` still downloaded the Google image and enabled the container at boot | runs `delay-android-helper init` | 5691731 |
| 16 | high | linuxapps | removing the last app ran `podman rmi -f`: the person's own containers from the same image were deleted | `podman rmi` without -f | f625dbd |

## Optimisation (VM, before -> after)

| Path | Before | After | How |
|---|---|---|---|
| Android warm launch (Android already running) to the window | 2.44-2.48 s | 0.18-0.20 s | ensure_up skipped the boot/property checks (two `waydroid prop get`, ~1 s each) and a fixed 2 s sleep on every launch; now a ready marker per session pid |
| Android cold start to the first window | 13.4 / 13.8 / 19.7 s | 12.5 / 13.4 / 13.6 s (within VM noise) | boot detected from the session's own "is ready" log line (0.25 s polls) instead of `prop get` every 1.5 s after a fixed 2 s |
| gaming mode on / off (top-bar button, 8 alternating rounds, median) | 148 / 154 ms | 136 / 145 ms (no regression from the lock; noise ±50 ms) | lock adds one `flock`; nothing removed |
| root hook game-start / game-end (asynchronous, the game does not wait) | 150 / 104 ms | 108 / 120 ms | one `pgrep` added; noise |
| DelayStrap play path, `.exe` path, delay-game | unchanged | unchanged | new code only runs with gamescope=1 / offline |

## Not verified
- Steam: logging in, installing and starting a free game, Proton actually chosen by Steam for a game (W4). The
  agent does not enter Steam credentials. Steam's UI comes up in English on a Korean system (first run); seeding
  `language=koreana` was not done (Steam owns registry.vdf).
- proton-delayos itself (not built/published yet; only the selection with a fake tool directory).
- DXVK/VKD3D rendering, gamescope behaviour and the inside-gamescope environment on a real compositor: the VM has
  no Vulkan (gamescope: "failed to find physical device"). Bug 5's fix follows gamescope's documented behaviour
  (clients get Xwayland unless `--expose-wayland`), not a run.
- Sober install/update/launch and Roblox itself (proprietary, account), DelayStrap window pages by clicking.
- F-Droid, .apk double-click and removal through Android's dialog this round (unchanged code, verified on
  2026-11-30); Android on a hardware GPU.
- PipeWire 256-frame quantum: the switch and restore are right, but in the VM (virtual HDA, a second VM busy on
  the host) a pulse client playing with 40 ms latency counted about 50 xruns/s at 256 vs about 5/s at 1024.
  Needs a real PC (`delay-latency-test`, pw-top ERR) before deciding whether 256 is too low for pulse games.
- winboot Windows side (return dialog), the personal ISO hidden-Windows install, Windows launcher installers.
- Real X3D / amd-pstate / amdgpu hardware (mocked sysfs only), NIC coalescing/EEE (vmxnet3 refuses).
- Existing installations where the old `android-init` was used keep `waydroid-container` enabled until
  `delay-android-helper init|uninit` runs once.
