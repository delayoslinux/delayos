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
| A3 | F-Droid client, F-Droid app, .apk double-click | N/T this round | unchanged code, verified 2026-11-30 (docs/ko/android-linux-apps-test.md) |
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
| 6 | low | delay-steam-compat | oldest of two proton-delayos builds picked | newest by version | e449d19 |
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

# 2nd pass (cross-check, 2026-12-01)

A second agent read every area-C file again for what black-box tests miss, closed the first pass's open
points, and injected the failures the first pass did not. Same VM (`cgame`, live session of the 2026-12-01 ISO,
4 vCPU / 8 GB, three other test VMs busy on the host), same method (repository file over the ISO's file; old and
new alternating where times are compared). winboot was reviewed by reading only (no Windows boot).

## Open points of the first pass

| Point | Result |
|---|---|
| Old installs with the Waydroid container enabled at boot | `delay-android-helper migrate`, run once by the new pacman hook `76-delay-android-ondemand.hook` (delayos-apps install/upgrade): disables the unit unless a user has "Android 켜 두기" on, stamp in `/var/lib/delayos/migrations`, a running Android is not stopped. VM: enabled -> disabled; second run leaves a re-enabled unit alone; keepRunning kept. Commit 8bef515 |
| PipeWire quantum 256 | Replaced: no forced quantum any more. Gaming mode lowers only the ceiling, `clock.max-quantum` 2048 -> 512 (10.7 ms). A pulse game that asked for 40 ms goes 1024 -> 512, a native PipeWire/JACK client asking for 256/128 still gets it (per-client adaptivity is PipeWire's own: the graph runs at the smallest request, capped by the ceiling), and a PC whose floor is above the ceiling (every VM: PipeWire sets 1024 there itself) is left alone. `audio_quantum=256` gives the old latency as a ceiling, `0` switches it off. Measured below. Commit 098694e |
| Steam first run in English | Steam for Linux reads only `~/.steam/registry.vdf` (`HKCU/Software/Valve/Steam/language`). `delay-steam-compat` seeds it once, only while the file does not exist (21 locales, `ko` -> `koreana`). VM, new home folder: login window in Korean, key kept after Steam rewrote the file. Commit 50423cc |

Quantum measurement (VM, `pacat --latency-msec=40`, buffer underruns of the stream per 15 s from `pw-top`, three
interleaved rounds; the virtual HDA sink itself counted 32-38 at every setting, so nothing is glitch-free in this VM):

| Setting | Graph quantum | Pulse stream underruns / 15 s |
|---|---|---|
| default (VM floor 1024) | 1024 | 10 / 29 / 12 |
| floor 32, no force (a real PC's default) | 1024 | 16 / 9 / 13 |
| force 1024 | 1024 | 7 / 29 / 28 |
| ceiling 512 (new gaming default on a real PC) | 512 | 75 / 75 / 54 |
| force 512 | 512 | 87 / 91 / 64 |
| force 256 (old gaming default) | 256 | 191 / 204 / 196 |

Why 512 as a ceiling and not 256 forced: the forced value hits every client (browser, voice chat, Bluetooth) and
overrides the floor that PipeWire or the person set; the ceiling costs 5.3 ms against 256 for pulse games and
nothing for native low-latency clients; underruns scale about 1 : 5 : 13 for 1024 : 512 : 256 here. Whether 256 is
clean on a real sound card is still unmeasured (see "Not verified").

## New bugs

| # | Severity | Component | Bug (how found) | Fix | Commit |
|---|---|---|---|---|---|
| 17 | medium | delay-gamemode-root | Six gaming-mode switches, or six game starts/ends, within 10 s: systemd's start limit; fstrim, keyring and shadow timers and irqbalance stay `failed (start-limit-hit)` until reboot, and later pauses no longer see them (VM: 8 quick toggles -> 4 units failed) | on start failure `reset-failed`, start again (VM: all active) | 098694e |
| 18 | medium | delay-gamemode | `status` did its crash clean-up without the switch lock: asked by the pill during `off` it queued a second root `off` (and a second animation restore) that can land after the `on` of a quick next press: pill on, boost off (reading; not reproduced in 25 tries) | clean-up only with the switch lock, kept by its jobs | 098694e |
| 19 | low | delay-gamemode | forced quantum 256 for every audio client, VM/user floor ignored (first pass's open point) | ceiling 512, see above | 098694e |
| 20 | low | delay-game | `gamescope_args` went through file-name expansion (`*`) | `set -f` around the split | 098694e |
| 21 | high | delay-open | Windows prefix made while the disk was full never works again ("could not load kernel32.dll", update stamp left); `system.reg` cut to nothing: every program "is a 32-bit installation" (VM, 40 MB prefix disk and truncated registry) | repaired before the start; no new prefix below 1.2 GB free, with a notification (exit 28) | 037a338 |
| 22 | low | delay-open | `.AppImage`: bare name looked up in `$PATH`; nothing at all on a read-only volume | `./name`, run when already executable, message otherwise | 037a338 |
| 23 | medium | androidctl | A session that dies at start (container, full /var or home, broken image) was waited for 170 s with the job lock held and nothing shown (mocked: 170 s) | the started process is watched (2 s) | 8bef515 |
| 24 | medium | androidctl | `intent` (앱 설정) and the full screen took no job lock: bug 13's race for these two | job lock | 8bef515 |
| 25 | medium | delay-android-helper | Failed setup (no room, no network) left a cut-off system.img/vendor.img = "set up": every launch failed, setup not offered again; `waydroid init` also answers 0 without downloading when waydroid.cfg names the newest image but the files are gone (VM) | created files removed, rc 28 + message for a full disk, record dropped and retried | 8bef515 |
| 26 | high | delay-linuxapp, linuxapps | Container gone (deleted, `podman system reset`): distrobox-enter answers its own "create it now?" with yes without a terminal: opening the app or removing it in the Store downloaded Fedora toolbox under our name, the removal failed, the app stayed listed for good (VM: prompt confirmed) | `run` checks Podman's record and feeds "n"; `remove` without a container only cleans up | 00fdfd9 |
| 27 | medium | linuxapps | Two installs at once (two .deb files): dpkg lock failure and a lost update of linuxapps.json | one job at a time (flock), the second waits | 00fdfd9 |
| 28 | low | linuxapps | Full disk and broken Podman storage shown as "check the internet connection" | real reason; storage: `podman system reset` hint (nothing is reset automatically) | 00fdfd9 |
| 29 | medium-high | winboot agent.ps1 | `-replace '\\', '\'` is a no-op: a game in a second Steam library gets `D:\\Lib\...`, is never seen running: no return to DelayOS, "did not start" after 30 min (reading) | `'\\\\', '\'` | 3c6ce49 |
| 30 | medium | delay-winboot-helper | No lock: the login `disarm`/`status` (seconds) can delete the request and BootNext of an `arm` clicked meanwhile; status's read-only ESP mount makes arm's mount fail (reading) | flock for status/arm/disarm/install-helper | 3c6ce49 |
| 31 | low | delay-winboot-helper | Mount left in /run on SIGTERM; mount point with a space and Hangul decoded to mojibake (volume skipped); icons copied through symlinks as root (reading) | SIGTERM unwinds, byte-wise `\xNN` decoding, `lstat` + regular files only | 3c6ce49 |
| 32 | low | delay-steam-compat | config.vdf replaced although Steam started while the tool ran (TOCTOU) | checked again before the rename | 50423cc |
| 33 | low | DelayStrap | Sober install without network: English libflatpak text under "설치하지 못했습니다" | Korean reason for unreachable Flathub / full disk | 660761b |

## Failure injection

| Case | Status | Notes |
|---|---|---|
| Disk full while a Wine/Proton prefix is made | FIXED | bug 21; before: broken for good, no message |
| Corrupt prefix (registry empty, cut in the middle, system32 gone, dosdevices gone) | FIXED / PASS | empty registry: bug 21 (Wine and GE-Proton via umu both start again); the other three start by themselves (a registry cut in the middle loses keys silently: not detected) |
| Game path on NTFS (ntfs3) and exFAT, mounted by udisks | PASS | `.exe` (umu) and a native game through `delay-game` (with and without GameMode) from "윈도우 게임/내 게임/하위 폴더"; no symlinks on exFAT and no `:` in names on either, so a Proton prefix cannot live there (delay-open keeps its prefix in the home folder; Steam libraries on NTFS: not tested, needs a login) |
| Game in a Korean-named folder with spaces and parentheses | PASS | `.exe`, `.bat`, native, `.deb` under "다운로드/새 폴더 (1)/헬로 한글 (1).deb" |
| Controller unplugged in the middle of a game (uinput Xbox 360 pad, reader under `delay-game`) | PASS | reader ends with ENODEV, GameMode end hook restores everything, KWin/plasmashell untouched, no core dump |
| Gaming mode across suspend/resume | N/T | the VMware guest did not wake from s2idle (`rtcwake -m freeze`): the VM had to be suspended on the host. By reading: nothing is re-applied after resume (state file, PipeWire metadata, power profile persist; a driver that resets the amdgpu power level or NIC coalescing on resume would stay reset until the next switch) |
| DelayStrap while Flathub is unreachable | FIXED / open | refused connections: fails in 0.1 s, bug 33. Dropped packets (dead link): the shared installer still sits at "대기 중" for more than 200 s (`syskit/installer.py`, area B's file: reported, not changed). Playing with Sober installed needs no network from DelayStrap |
| Android with a full /var | FIXED | setup: bug 25 (300 MB images folder: rc 28, nothing left). Start: bug 23 |
| Distrobox with corrupt Podman storage | FIXED | containers.json / layers.json cut in half: clear message, nothing created, works again after the files are back; bugs 26, 28 |
| Steam: disk full during a game install, corrupt Proton prefix of a Steam game | N/T | needs a Steam login |

## Optimisation (VM, old and new alternating)

| Path | Before | After | How |
|---|---|---|---|
| `delay-gamemode on` (median of 8) | 89 ms (81-103) | 79 ms (70-85) | below |
| `delay-gamemode off` | 77 ms (72-88) | 61 ms (57-72) | below |
| root helper through sudo, on / off (also the GameMode hooks) | 54 / 40 ms | 44 / 35 ms | no PAM session for the helper (sudo 24 -> 19 ms), unit states in one `busctl` call instead of `systemctl is-active` (9 -> 3 ms), `systemctl stop/start` not waited for (job keeps the lock) |
| user side of the switch | mouse 50 ms in a row, kwriteconfig6 26 ms | 10 ms, 5 ms | devices side by side, kdeglobals written in the shell + KConfig signal, gaming.conf read once, pkill in the background |
| `delay-open FILE.exe` to the exec of the runner | 5.3 ms | 4.0 ms | `basename` and `env` as shell built-ins (the two new prefix checks are stats) |
| Android launch when the session cannot start | 170 s | 2 s | bug 23 |
| `delay-game` | 2.0 ms | 2.0 ms | unchanged: bash start (bare fork+exec of `true`: 0.6-0.75 ms). A C launcher like DelayStrap's `launch.c` is the only way under 1 ms |

What dominates a switch now: `sudo` itself (19 ms here) plus the helper's D-Bus round trips (power profile, scx_loader).
A socket-activated root unit instead of sudo was not tried (security surface, area D).

## Not verified (2nd pass)
- Everything winboot (bugs 29-31): read, compiled, pyflakes; not run against Windows. Left open from the review:
  `wbui.py` reboots 20 s after asking Plasma to log out even when the logout was cancelled or an app asks to save
  (unsaved work lost); the ESP is written while Windows is hibernated/fast-startup although `agent.ps1` opens the ESP
  at every logon; `install.ps1` does not reset the owner of `C:\ProgramData\DelayOS\winboot`.
- Quantum 256 or 512 on a real sound card (no xrun-free baseline in a VM), Bluetooth sinks.
- Suspend/resume with gaming mode on (see above); the status race of bug 18 (not reproduced).
- Steam with a login: game install with a full disk, a corrupt Proton prefix of a Steam game, libraries on
  NTFS/exFAT; Sober install and Roblox.
- The migration hook inside a real `pacman -U delayos-apps` (the helper was run by hand; the hook file parses).
- F-Droid.apk is installed without a signature check when the key server or gpg cannot be reached
  (`_gpg_ok` returns "cannot check"; HTTPS only then): left as it is, a policy question.

# 3rd pass: the seven gaming items and the open Android/winboot points (2026-12-01)

Gaming items 1-7: measurements and decisions in [system-optimization.md](../system-optimization.md) chapter 13,
behaviour in [gaming-performance.md](../gaming-performance.md). Test bed: own VM `gopt` (8 vCPU as 2 sockets / 2 NUMA
nodes, 8 GB, live session of the 2026-12-01 ISO, 40 GB scratch disk), repository files over the ISO's.

## Bugs fixed

| # | Severity | Component | Bug | Fix | Test |
|---|---|---|---|---|---|
| 34 | high | androidctl | F-Droid.apk installed without a signature check when gpg or the key server could not be reached ("cannot check" counted as pass) | F-Droid release key shipped (`fdroid-release-key.asc`, keys.openpgp.org, fingerprint = the pinned one); fresh keyring per check; the `VALIDSIG` primary key must be F-Droid's; every failure refuses the install | VM: good signature -> install; flipped byte, a different key, no network for the `.asc`, no gpg -> refused, nothing left behind |
| 35 | high | winboot `wbui.py` | `systemctl reboot` 20 s after asking Plasma to log out, also when the logout was cancelled or an app was still asking to save (unsaved work lost); the full-screen splash stayed on top of the save question | no reboot from the UI at all (Plasma reboots after the session ended); splash hidden when the logout is requested; ksmserver `isShuttingDown` watched: cancelled (or never started in 15 s) -> `disarm` + "Windows로 전환하지 않았습니다"; no Plasma -> message, no reboot | VM: an XSMP client that cancels at the save question -> session kept, disarm called, message; without it -> Plasma logged out and rebooted, the UI never called reboot |
| 36 | high | delay-winboot-helper | the ESP was written while Windows was hibernated / Fast-Startup-hibernated (only a warning); a resumed Windows writes the FAT from its stale view | hibernation (ntfs-3g.probe 14, or `hiberfil.sys` "hibr" without the probe) blocks `arm` on UEFI (`hibernated_esp`), `install-helper` and the login `disarm` do not write the ESP then; an unclean NTFS (15) is no longer "hibernated"; FAT dirty flag of the ESP (when Linux does not hold it rw) -> warning | VM: NTFS image with/without `HIBR` hiberfil (probe and no-probe path), FAT32 image with the dirty bit set by hand, Linux-mounted ESP -> no verdict; place_request / install_helper refuse |
| 37 | high | winboot `install.ps1` | `C:\ProgramData\DelayOS\winboot` kept its owner: a standard user who created it (ProgramData allows that) stayed owner, could rewrite the ACL and replace `agent.ps1`, which runs elevated at every logon; a junction there redirected the copy | parent and folder: no reparse point, owner Administrators (`takeown /A`, then a protected ACL: Administrators/SYSTEM full, Users read), a foreign-owned or linked `winboot` folder removed (`rmdir /s` does not follow junctions) and made again, children reset to inherit, then checked (no link, no foreign owner); files deleted before the copy (no write through a hard link) | Windows host, elevated, scratch folders: user-owned folder with a junction to a canary folder -> recreated, owner S-1-5-32-544, ACL as above, canary untouched; parent as a junction -> link replaced |
| 38 | medium | delay-gamemode | `anim_off` overwrote the saved animation speed: gaming on -> log out -> log in -> on again saved 0 as "the person's value", so animations stayed off for good | an existing saved value is kept and used | VM: speed 0.5, on, runtime state removed (log out), on again -> saved 0.5, off -> 0.5 |
| 39 | low | delay-gamemode | 15 quick switches = 15 notifications | one notification replaced by the next (`notify-send -p` / `-r`, id next to the state file) | VM: 15 toggles -> 15 Notify calls, all with the same replaces_id (one bubble) |

Not changed: `fdroid-app PKG` (single apps from the F-Droid repository) still installs on HTTPS only; Android refuses an
update signed with another key, but a first install is not checked against the signed index (needs the index-v2 signature).

## Found while measuring
- GameMode's `pin_cores` pinned a game to CPUs 2,6,7 in the VM (equal L3 on both sockets); with the CCD split that left
  one CPU for five threads. On a real X3D both choose the CCD with the larger L3 from the same sysfs values; the VM
  benchmark ran with `pin_cores=no` in the user's gamemode.ini.
- GameMode never renices a game whose nice is not 0: Steam games inherit -4 from `reaper` (ananicy), 13 528 games have
  ananicy's "Game" class (-5). GameMode's value only reaches other games.
- The VM agent started from Konsole dies with the session; a logout test needs it outside (`systemd-run`).

## Not verified (3rd pass)
- Everything on real hardware listed in system-optimization.md 13.8 (X3D CCD split 1% lows, NVMe btrfs loading, RADV
  anti-lag, NVIDIA settings), Fossilize with a logged-in Steam.
- winboot against a real hibernated Windows and BitLocker (detection is blind there), `install.ps1` in a real Windows
  install (the folder logic ran on the host in a scratch folder, not in ProgramData), the new UI flow with a person
  pressing 취소 in a real app's save dialog (simulated with an XSMP client that cancels).
