# DelayStrap: Roblox launcher

DelayStrap (`delaystrap`, app ID `org.delayos.delaystrap`, Start menu › Games "DelayStrap · Roblox Launcher" (Korean: "DelayStrap · 로블록스 실행기")) is
a Roblox launcher built by DelayOS itself. Roblox itself is run by **Sober**. From Bloxstrap/Voidstrap we took only ideas for the screen
layout; the code was written from scratch.

## Installing and removing

DelayStrap is not part of the DelayOS image (from 2026.12.07). It is the package `delayos-delaystrap` in the `[delayos]` repository:

- Install: Delay Store › search "DelayStrap" (or "Roblox") › Install. Then Open, or the Start menu.
- Remove: the same page › Remove. The package, its roblox:// link handler and its Start menu entry go; your settings in `~/.config` stay.
- Without DelayStrap, the Roblox entry of the Store's Games page installs and starts Sober directly.
- A PC installed from 2026.12.06.1 loses DelayStrap with the update (`delayos-apps` no longer contains it): install it again from the Store, the settings are kept.

## Sober (third party, proprietary software)

| Item | Details | Source |
|---|---|---|
| What it is | A runtime that runs the Roblox Android app as is on Linux (made by VinegarHQ) | https://sober.vinegarhq.org/ |
| License | Closed source, proprietary. Flathub shows "Proprietary"; the installed metainfo `project_license` = `LicenseRef-proprietary=https://sober.vinegarhq.org/notice.txt` (checked in a VM) | Flathub, VM |
| Permitted use | "limited … license to use Sober solely for executing … Roblox on your personal machine" | https://sober.vinegarhq.org/notice.txt (2026-03-25) |
| Redistribution | Distribution, repackaging, modification, and reverse engineering are prohibited | Same notice.txt |
| Distribution channel | Flathub `org.vinegarhq.Sober`, x86_64 only, runtime `org.gnome.Platform` 51, version 1.8.0 | flathub.org, github.com/flathub/org.vinegarhq.Sober |

Therefore DelayOS does **not include** Sober in the ISO or the repository. When the user first plays, DelayStrap downloads it from Flathub as a
system installation (the same libflatpak installer as the Store, with progress display, about 1.7 GB at first). Sober itself asks for acceptance of its terms
on first run. Roblox for Windows does not run under Wine because of the Hyperion anti-cheat, so it is not covered.

## Files

| File | Role |
|---|---|
| `/usr/share/delayos/apps/delaystrap/launch` (← `launch.c`) | The play path (C). Used by the desktop entry, roblox:// links, the window's Play button, and the Store. `delay-cache-build` compiles it as a static binary on the installed system, and if there is no compiler it becomes a link to `/usr/bin/delaystrap` |
| `/usr/bin/delaystrap` | A bash version with the same behavior (command line, fallback path) |
| `/usr/bin/delay-strap` | The window (PySide6 + QML, starts fast via the prefork server) |
| `/usr/share/delayos/apps/delaystrap/dsback.py` | Sober config file, launch options, shortcuts, game list |
| `/usr/share/delayos/apps/delaystrap/qml/` | Screens: setup wizard and Home, integrations, deployment, appearance, FastFlag settings/editor, extensions, administrator, settings, shortcuts, news, about |
| `/usr/share/applications/org.delayos.delaystrap.desktop` | Start menu (Games), `x-scheme-handler/roblox`, `roblox-player` |
| `/etc/xdg/mimeapps.list` | Default app for both schemes = DelayStrap. Sober's desktop file registers the same schemes too (checked in a VM), but the default-app assignment wins |
| `~/.config/delaystrap/` | `launch.conf` (launch options), `ui.json` (window), `games.json`, `with.list` (commands to run alongside), `preset.done` |

## Play path

`launch --play [URI]` or `launch roblox://…` (no window opens):

1. Check that Sober is installed: two `stat` calls (system and user installs). If it is missing, the window opens, installs it, and then starts that very link.
2. The first time only (no `preset.done`, after Sober has created its own config.json): the preset is applied only to items that nobody has set yet.
   If the hardware tier (`/run/delay/hwtier`) is low/potato, the low-end preset; otherwise the low-latency preset.
3. Read `launch.conf` once, set up the environment, `prctl(PR_SET_TIMERSLACK, 1)`, `execv(flatpak run org.vinegarhq.Sober URI)`.

From delay-game, only the parts that apply to Flatpak were brought over.

- **GameMode**: Sober registers the actual game process directly through the GameMode portal (config `enable_gamemode`, on in every preset).
  Then gamemoded runs the DelayOS hook (`delay-gamemode hook-start`: performance power, LAVD, X3D V-Cache core priority, core pinning, priority).
  `gamemoderun flatpak run …` is not used, because it registers only the flatpak process and LD_PRELOAD does not enter the sandbox.
- **VSync off**: `MESA_VK_WSI_PRESENT_MODE=immediate`, `vblank_mode=0`, `__GL_SYNC_TO_VBLANK=0`. In a VM I confirmed that Flatpak passes these variables
  into the sandbox (the Sober process environ, the Mesa warning "vblank_mode overridden by environment").
  With `vsync=1` or `DELAY_PRESENT_MODE=fifo`, it is left on. NVIDIA: `__GL_MaxFramesAllowed` (default 1), threaded optimization selected.
- **Timer slack 1 ns**: `timerslack_ns=1` confirmed in the Sober process.
- Optional: gamescope fullscreen (immediate flip, output size = the native resolution of the first connected monitor; when unspecified gamescope opened at 1280×720 and Roblox rendered at 720p), CPU core limit (`taskset`; GameMode's core pinning takes priority for the game process),
  memory limit (`systemd-run --user --scope -p MemoryMax=`), killing a running Sober, commands to run alongside.
- Not included: Proton/DXVK/VKD3D/SDL variables (unrelated to Sober), MangoHud (the host layer is not visible in the sandbox).

## Sober config file

`~/.var/app/org.vinegarhq.Sober/config/sober/config.json`. A file created by Sober is JSON with `//` comment lines at the top (checked in a
VM). DelayStrap

- leaves the comment header as it is, and leaves unknown keys as they are.
- creates `config.json.delayos-bak` (the immediately preceding state) before writing, and keeps the very first original once as `config.json.delayos-orig`.
- writes to a temporary file, then fsync and rename. It never writes to an unreadable file (broken JSON) and tells the user on screen.
- never writes twice at the same time (thread lock).

The settings screen covers all documented keys: `use_opengl` (renderer), `graphics_optimization_mode`, `enable_gamemode`, `enable_hidpi`,
`server_location_indicator_enabled`, `close_on_leave`, `allow_gamepad_permission`, `use_console_experience`,
`enable_mobile_home_screen`, `touch_mode`, `discord_rpc_enabled`, `discord_rpc_show_join_button`, `use_libsecret`, `fflags`.
(Docs: https://vinegarhq.org/Sober/Configuration/ . The documented default of `close_on_leave` is true, but the file created by Sober 1.8.0 has false.)

### Presets

| Preset | Sober | FastFlag | Launch options |
|---|---|---|---|
| Low latency (default) | Vulkan, graphics optimization = performance, GameMode | MSAA 1x, pull distance 0 | VSync off |
| Balanced | Vulkan, balanced, GameMode | (preset flags removed) | VSync off |
| High quality | Vulkan, quality, GameMode | MSAA 4x | VSync on |
| Low-end | Performance, GameMode; OpenGL if `hwtier.env` has `VULKAN=0` or `RENDER=software` | MSAA 1x, pull 0, quality level 1, texture 0, CSG LOD 0, voxel lighting off | Memory limit = half of RAM (minimum 2 GB) |

### FastFlag

Since September 2025, Roblox reads only flags on an allowlist (https://devforum.roblox.com/t/allowlist-for-local-client-configuration-via-fast-flags/3966569;
the Sober docs list the same). The FastFlag settings screen shows only those on this list that are meaningful in Sober (excluding Alt+Enter, DPI, D3D11),
and the editor also adds only flags on this list; when it saves, names not on the list are removed from config.json (import does the same). FPS unlock
(`DFIntTaskSchedulerTargetFps`), motion blur, frame generation and telemetry blocking are not on the list and cannot be added. The FPS cap is set with "Max frame rate" inside a Roblox game.

## Removed features (December 2026)

On 2026-12-11 Roblox restated its rules for third-party apps and launchers
(https://devforum.roblox.com/t/a-reminder-about-third-party-apps-launchers-and-extensions/5027773).
The rules do not allow changing the app's files or assets (cursors, fonts and so on), and allow only allowlisted local performance settings.
DelayStrap 1.1 therefore removed:

- **Mods** (cursor and death sound through Sober's `asset_overlay`): on the first start after the update, only the files DelayStrap had put there
  are deleted once (the two cursor files and `content/sounds/ouch.ogg` recorded in `mods.json`, and only if unchanged since). Other files the user put there stay.
- **Free-text names in the FastFlag editor**: only allowlisted flags can be chosen.

## What it does not do, and why

| Feature (Voidstrap etc.) | Reason |
|---|---|
| Roblox Studio, Rojo integration | Sober does not support Studio (FAQ: Studio is Vinegar). Only a link in Extensions |
| Deployment channels, download servers, install paths | Sober manages the APK and its location itself |
| Running several at once | Prohibited by Roblox (Sober FAQ) |
| Classic client, VNG | Copyright, Windows binaries |
| Asset Warp proxy and root certificate, name/status spoofing, asset removal | Security risk, risk of account sanctions |
| Fleasion, SwiftTunnel, RiShade/ReShade | Risk of terms violation, paid/Windows only |
| Server picker (Matchmaker), account switching, avatar catalog, recent games | Needs the Roblox web API and the login cookie (.ROBLOSECURITY). We do not handle cookies |
| Snap Tap (SOCD) | Needs a uinput input-remapping daemon and anti-cheat may object |
| Mute when unfocused, headset volume, music player, game history, activity tracking | Needs a resident watcher process (principle of 0% CPU during games). The Sober log format is not documented |
| Roblox global settings (GlobalBasicSettings_13.xml) | Edited in DelayStrap's "Roblox Settings · FPS" page (Korean: "Roblox 설정 · FPS") (frame cap 30–240/unlimited, sound, mouse sensitivity, etc., full-item search editing, restoring the original). It saves only while Roblox is closed and backs up the original as `.delayos-orig` |
| Cursor and sound mods, GameBanana mod packs | Roblox's third-party app rules (2026-12-11). See "Removed features" above |
| Overlays (crosshair, clock, color filter, frame generation) | Not available yet. Frame generation works against the latency goal, so it is not included |
| Window background effects (Mica/Acrylic) | Windows only. It follows the DelayOS accent color and light/dark |

## Weak PCs

If `/run/delay/hwtier` (potato/low/mid/high, high if missing) is low/potato: background effects (snow, gradient, image) and smooth scrolling are turned off,
and the first-run preset is set to Low-end. During a game the DelayStrap window is closed (close after play is on by default).

## Measurements (VMware VM, Ryzen host, 4 vCPU, method below)

| Item | Before | After |
|---|---|---|
| Play → `execv(flatpak)`, our side (bash version, extra wall-clock time versus `true`) | 881 µs | — |
| Same path, C version (dynamically linked) process CPU time | — | 420–440 µs (empty C program 382 µs) |
| Same path, C version (statically linked) process CPU time | — | 299–313 µs (empty static program 280–292 µs) → **our code about 7–30 µs** |
| Window first frame (no prefork, no .qmlc) | 320–334 ms | — |
| Window first frame (prefork, .qmlc) | — | 225–262 ms |
| Window first frame (+ building the first page after the first frame, lazy creation of the search list) | — | **201–212 ms** |
| An empty QML window on the same VM (for reference) | 194–200 ms (no prefork) | |
| Window RSS (including shared libraries / anonymous) | 257 MB / 82 MB | 215 MB / 79 MB |
| DelayStrap CPU during a game | 0 % (window closed, no resident process) | |

Method: for the play path, `DELAYSTRAP_DRYRUN=cpu launch --play` prints `CLOCK_PROCESS_CPUTIME_ID` right before exec (average of 1000 runs).
Most of it is the same kernel's exec cost (an empty program); the only part that can go below 0.1 ms is our own code. For the first frame,
`DELAYSTRAP_TIME=1` prints the time of the first `frameSwapped` (relative to the time right before launch). On VMware's virtual GPU even an empty window takes 75 ms.
The weak-PC measurement (2 vCPU, 3 GB, no 3D acceleration) is in the table below.

### Weak PC (the same VM set to 2 vCPU, 3 GB RAM, no 3D acceleration: software rendering, hwtier=potato)

| Item | Before (no .qmlc, first run) | After (.qmlc) |
|---|---|---|
| Window first frame | 604 ms (first run), then 282–292 ms | 265–297 ms |
| RSS (including shared / anonymous) | 139 MB / 40 MB | 141 MB / 40 MB |
| CPU while the window is open | | 0.0 % (no timers or polling) |

On PCs with less than 3 GB the prefork server does not start (apps/common/prefork.py), so the first frame time is mostly Python + Qt startup.
Background effects are not created on low/potato regardless of settings (checked with a screenshot). Page transition time could not be measured precisely (not measured).
