# Round 3 polish: open items, keyboard, low items, unlock trace, measurements

Scope: everything left open by `round3-ui.md` §3 and §4 (the Wi-Fi key on nmcli's command line, the Store
search and the Hangul preedit, the mouse-only parts of Start, every low item of §3, the kernel call trace at
an unlock), then a measurement pass over the paths of `docs/ko/latency.md`. The motion part of this round was
split off to a second agent (OSD, tray, notifications and the app pages it measures itself); the motion that
was already written in the app files when the split came is listed in §4 so that agent can check and measure
it. Tests on `t12sb` (installed 2026.12.01 ISO, UEFI + Secure Boot, ko_KR, 4 vCPU, 6 GB), files copied from
the repository. No ISO build, nothing pushed.

Commits: 3efee1a (apps: Wi-Fi, preedit, 설정 / Store / DelayStrap low items, app motion), 47bd96a (shell
keyboard, calendar), and the documentation commit.

## 1. Open items

### Wi-Fi key off the command line (`settings/sb/net.py connect`)

Before: `nmcli device wifi connect SSID password KEY`: the key is in `/proc/PID/cmdline`, readable by every
local user, for as long as nmcli waits (up to 45 s).

Now the key never goes on a command line:

| Case | What runs |
|---|---|
| no password (open or known network) | `nmcli device wifi connect SSID` as before |
| no profile with that name | `nmcli connection add type wifi con-name SSID ssid SSID wifi-sec.key-mgmt K` (no secret; K from the scan: WPA1/2 and WPA2/3 transition `wpa-psk`, WPA3 only `sae`, WEP `none`; 802.1X refused with a message), then `nmcli --wait 40 connection up uuid U passwd-file F`; the profile is deleted again when that fails |
| a profile named SSID exists | `connection up uuid U passwd-file F`: the stored key is tried first, NetworkManager asks for a new one when it fails and the file answers |

`F` is made with `mkstemp` in `$XDG_RUNTIME_DIR` (tmpfs, the folder itself 0700; the file 0600, O_EXCL),
holds `802-11-wireless-security.psk:KEY` (or `wep-key0`), and is removed in a `finally` as soon as nmcli
returns. nmcli's own secret agent answers NetworkManager's secret request from it; NetworkManager stores a
system-owned secret it got from an agent in the profile, as the old `password` argument did.

Test (VM, no Wi-Fi adapter): a mock `nmcli` first in `PATH` that logs its argv, the mode, owner and content of
the passwd-file, and searches every `/proc/*/cmdline` for the key, then `net.connect("TestNet", "pw-test-:1 x")`
as the desktop user:

| Case | Result |
|---|---|
| new WPA2 network | argv: list, scan, `connection add … wifi-sec.key-mgmt wpa-psk`, `connection up uuid … passwd-file /run/user/1000/.delay-wifi-…`; file `600`, owner test, one `psk:` line with the key (":" and the space kept); `{'ok': True}` |
| wrong key (nmcli exit 4) | same, then `connection delete uuid …`; `{'ok': False}` |
| WPA3 only / WEP | `key-mgmt sae` / `key-mgmt none` with a `wep-key0:` line |
| known profile | no add; `connection up uuid <existing>` with both lines |
| 802.1X | nothing added, `{'ok': False, 'msg': '802.1X'}` |
| afterwards | no `.delay-wifi-*` left in `/run/user/1000`; no nmcli argv contained the key (the only command lines with it were the test's own `python3 -c`) |

Not tested: a real association (the VM has no Wi-Fi). nmcli strips blanks at both ends of a passwd-file value,
so a key that begins or ends with a space would not work (WPA keys like that are very rare; the old path took it).

### Search with the syllable being composed

Store (main search, 다른 리눅스 앱, Mac 앱), DelayStrap 설정 검색, 설정 (sidebar search, 설치된 앱), 작업 관리자
and 파일 탐색기 searched on `text`, which gets a Hangul syllable only when it is committed: typing "계산" searched
"계". The DelaySys and 설정 `SField` now have `query` (= `input.displayText`, text plus preedit) and the pages
search on `onQueryChanged`; the two `TField` users (작업 관리자, 파일 탐색기) on `displayText`. Start, the command bar,
모든 앱 and the emoji search already did this. Read; the VM session has no input method running, so the preedit
itself was not typed.

### Start without the mouse (47bd96a)

| Key | Where | Does |
|---|---|---|
| ↓ | search field, home pane | focus ring on the first 고정됨 tile (while searching: next result, as before) |
| Tab / Shift+Tab | search field, home pane | 모든 앱 → 고정됨 → power button → search field (and back) |
| ← → ↑ ↓, Home, End | 고정됨 | ring moves tile to tile; ↑ on the first row back to the field, ↓ on the last row to the power button |
| Enter / Space | tile / 모든 앱 / power | start the app / open 모든 앱 / open the power menu (nothing highlighted in it, so a held or repeated Enter cannot pick an action: ↓ then Enter does) |
| a letter | tile, 모든 앱, power | back to the search field with the letter typed |

The ring is the program's one `Theme.focusRing` (shown in the frame of the key, settles from 5 %). The tile
background is now always there with a transparent colour when idle (no node drawn) so the ring has a parent
of the tile's size. VM (VNC keys): ↓ → → ↓ put the ring on 캡처 도구, ↓ on the power button, ↑↑↑ back to the
field, Tab on 모든 앱, ↓ "calc" from there lands in the search with "calc" and the results; no QML warning.

Also keyboard now: **모든 앱** (↓ selects the first app, arrows move a selection that slides cell to cell, Enter
starts it; before only the first match could be started) and the **emoji search** (same, 8 per row; Enter copies
the selected one). VM: both driven with VNC keys, selection drawn on the expected cell.

## 2. Low items of round3-ui.md §3

| Item | Fix | Test |
|---|---|---|
| 설정 sidebar avatar stays old until restart | `accounts.me()` returns the file's mtime; both images use `path?rev` with `cache: false` (the 계정 page used `Date.now()`, a reload at every visit) | read |
| 배율 / 방향 / 전원 timeouts keep a failed pick | after the call the real values are read again and the dropdown synced, toast on failure (also 해상도, 새로 고침 빈도, VRR); `set_timeout` answers ok only when every `kwriteconfig` did | 설정 디스플레이 / 전원 open without error (VM) |
| custom scale / timeout shown as the nearest entry | added as "110% (사용자 지정)", "45분 (사용자 지정)" | read |
| clock card after a time-zone change | `now` built with `ZoneInfo(<zone of timedatectl>)` (the long-running backend kept its start zone); failed change syncs back with a toast | read |
| nine sequential `du` on 저장소 | side by side through `syskit.parallel`, missing folders skipped without a process | page opens (VM) |
| Bluetooth pairing without an agent | `bluetoothctl --agent NoInputNoOutput` fed on stdin (`default-agent`, `pair MAC`); "Just Works" devices pair, a device that asks for a PIN / passkey gets "PIN이 필요한 장치입니다" with a button to KDE's Bluetooth settings; ended with terminate, never `quit` (would be typed as the code); no code on argv | `py_compile` (VM has no Bluetooth) |
| avatar webp / svg copied as they are | decoded with QImageReader in the worker (EXIF rotation, 64 MB / 100 MP limits, centre crop) and written as a 256 px PNG, then `os.replace` + AccountsService | read |
| Store: closing during an install | `onClosing` asks ("설치 중인 앱이 있습니다"); 창 닫기 hides the window, Store quits by itself when the queue is empty | read |
| Store: Flatpak CLI without `LC_ALL=C` | set for `flatpak` jobs in `installer._run` (its output is parsed in English) | read |
| Store: `linuxapps.stream` timeout only on output | a timer kills the job's process group at the deadline, output or not | read |
| Store: 0.25 s `installed_set` cache after a removal | the cache is keyed on a finished-jobs counter | read |
| Store: `GameStore.reload` dropped while one runs | one more reload is queued | read |
| DelayStrap: CPU / memory / FastFlag fields save on Enter only | also on focus loss and when the page is left | read |
| DelayStrap: `mem=0`, CPUs beyond the PC accepted | page and backend (`_opt_ok`) check against the PC; toast and the field goes back | read |
| DelayStrap: 모두 삭제 without confirmation | confirmation dialog | read |
| DelayStrap: "게임 비공개 서버" | "비공개 서버 <code>", "게임 <id> (서버 지정)", "게임 <id>"; the desktop shortcut uses it | read |
| `delay-edition` "$fp 를" | messages rewritten without a particle after a variable | `bash -n` (VM) |
| Start: grid, 모든 앱, power mouse-only | §1 | VM |
| 이모지: only the first result | §1 | VM |
| Calendar 오늘 from the same month of another year | the motion is keyed on year × 12 + month (only the year changed, so nothing moved) | read |

Every touched app was started in the VM session (설정 with its 네트워크, 디스플레이, 계정, 전원, Bluetooth, 저장소,
시간 pages, Store, DelayStrap 설정, 작업 관리자, 시작하기, 드라이버, Android 앱, 파일 탐색기): no QML or Python error
in the journal (one existing warning: the 개인 설정 preview of a DelaySilk wallpaper folder that is not on this
VM). All changed Python files compile (`py_compile` in the VM).

## 3. Kernel call trace at the unlock (t12sb, boot of 14:36, 15:06:04)

```
WARNING: drivers/gpu/drm/vmwgfx/vmwgfx_surface.c:958 at vmw_surface_handle_reference … kwin_wayland/799
 vmw_gb_surface_reference_internal ← drm_ioctl ← vmw_unlocked_ioctl   (!user_srf)
kwin_wayland_wrapper: Failed referencing shared surface. SID 153. Error -22
```

That boot had five of them: two at 14:51:57 and one at 14:52:08 (none near an unlock: KCalc had just been
started from Start), two at 15:06:04, one second after the lock screen came back from a VM pause (journald's
"Clock change detected" at 15:05:59). Reproduced in a fresh boot:

| Action | `!user_srf` warnings |
|---|---|
| 10 lock / unlock cycles (`loginctl lock-session` / `unlock-session`) | 0 (only `vmw_kms_fb_create … -22` lines, about 12 per cycle: KWin trying a buffer format the virtual GPU's scanout does not take, also present in the boots before this round) |
| `kcalc` started 3× | 3 |
| `konsole` started 3× | 7 |
| `delay-calc` (our QML app) started 3× | 0 |

The ioctl is kwin's Mesa (svga driver) importing a client's shared buffer; the vmwgfx kernel driver warns when
the handle is a plain buffer object rather than a surface, and Mesa logs the failed reference. It comes with KDE
programs that draw through EGL (KCalc, Konsole, the lock screen greeter), not with anything DelayOS runs, and it
is specific to the VMware virtual GPU (vmwgfx + Mesa svga). **Not ours; nothing changed.** The windows draw
normally afterwards (the compositor falls back). On real hardware (amdgpu, i915/xe, nouveau/nvidia) this path
does not exist.

## 4. Motion written in the app files (for the motion agent to verify and measure)

When the round was split the app helpers had already added motion (opacity / scale / translate only, Theme
tokens, off with `Theme.motion` 0, first frame already the target state). It is committed in 3efee1a; the
files with motion hunks:

- 설정: `qml/controls/SPage.qml`, `SDialog.qml`, `SExpander.qml`, new `SListIn.qml` (rows of a list that
  arrives after loading: 35 % → 1 and 6 px, `listMs`, `staggerMs`, at most 8 steps), new `SSwapIn.qml` (content
  replaced in place, `swapMs`); pages `Accounts`, `Bluetooth`, `Display`, `Installed`, `KeyMapping`,
  `Network`, `Power`, `Recovery`, `Startup`, `Storage`, `Time`, `Tools`, `Update`; `main.qml` (avatar)
- Store: `qml/main.qml`, `AppPage.qml`, `EditionBanner.qml`, `GameResults.qml`, `GameStore.qml`,
  `GamesPage.qml`, `LinuxPage.qml`, `MacPage.qml`
- DelayStrap: `qml/main.qml`, `HomePage.qml`, `ManagerPage.qml`, `SoberPage.qml`, `Wizard.qml`
- DelaySys: `SDialog.qml` (open: backdrop and card from 35 % / 96 %), new `SAppear.qml` (+ `qmldir`)
- 작업 관리자: `PerformancePage.qml` (CPU / 메모리 / 디스크 / GPU switch, `swapMs`), `ServicesPage.qml` (first list,
  `listMs`), `StartupPage.qml` (keyboard focus only)
- 시작하기, 드라이버, Android 앱: `welcome/qml/main.qml`, `drivers/qml/main.qml`, `android/qml/main.qml`

App first frames before / after these files are in §5.

## 5. Measurements

`t12sb`, the app files of 69ef61e ("A") and of 3efee1a ("B") swapped in turn in the same session, order A B
B A, a warm-up start after every swap (QML cache), then `uibench.py launch -n 5` (start → first buffer, with the
pre-started interpreter). Values: median ms of each pass. Every running instance of the app was ended before
each start (a first pass without that measured only 파일 탐색기: the others handed over to the instance still
open).

| App | A (1st / 2nd pass) | B (1st / 2nd pass) |
|---|---|---|
| 설정 | 195 / 177 | 180 / 169 |
| Store | 316 / 255 | 249 / 251 |
| 작업 관리자 | 183 / 178 | 157 / 158 |
| DelayStrap | 193 / 175 | 168 / 172 |
| 드라이버 | 192 / 170 | 173 / 171 |
| 시작하기 | 165 / 164 | 155 / 155 |
| Android 앱 | 171 / 180 | 170 / 177 |
| 파일 탐색기 (n = 6, three passes each) | 232 / 219 / 232 | 229 / 221 / 214 |
| 작업 관리자 refresh, GUI thread (name / CPU order) | 0.21–0.25 | 0.23–0.25 |
| 작업 관리자 /proc sweep, worker thread | 1.39–1.64 | 1.56–1.67 |

No app got slower: the new motion and checks cost nothing measurable before the first frame (the first A pass
is the slowest of all, a warm-up of the VM after the swap; the second pass is the fair comparison, B is equal or
up to 20 ms faster, within the spread of this VM). The motion itself starts after the first frame.

Shell (Start): **not measured.** The A/B run (plasmashell under `uibench.py record`, keys over VNC) recorded no
key events: the keys did not reach the replaced plasmashell, and the round ran out of time before this was
fixed. What the shell change adds per key is a Keys handler on the search field (unchanged work while typing)
and, on the home pane, a ring move on one tile; the Start open path is unchanged except that each 고정됨 tile's
background is now a transparent Rectangle instead of a hidden one (no scene-graph node for either).

Optimisation search: every windowed DelayOS app already starts through the pre-started interpreter (`prefork`:
calc, notepad, snip, files, settings, store, DelayStrap via `delay-strap`, task manager, welcome, drivers,
Android 앱, Mac 앱, gamecontrols, winboot, winengine); the launchers without it (`delay-android-app`,
`delay-shell`, `delay-steam-compat`) have no window. No new win was found in this pass that was worth a change
this late (no profiler run of the shell; see §6).

## 6. Not covered

- Wi-Fi with a real adapter (association, NetworkManager storing the key from the agent), Bluetooth pairing,
  webp / svg avatars, a second display: the VM has none of them.
- The Hangul preedit typed through the input method (the test session has no fcitx running); the change is
  the same `displayText` that Start uses.
- 설정 / Store / DelayStrap low items marked "read" above were not clicked through.
- Shell A/B for the Start keyboard change, a QML profiler run of the shell, and Start / command bar / Control Center / Files re-measured (only app first frames and the 작업 관리자 refresh were re-measured).
- `t12sb` keeps the files of this pass; the test autologin (`/etc/sddm.conf.d/zz-r3polish-autologin.conf`)
  was removed again.

## 7. Motion, round 3 (second agent: OSD, tray, notifications, and the app motion of §4 checked and measured)

VM `optapp` (installed DelayOS, 2 vCPU, 3 GB, no 3D: **Qt Quick's CPU scene graph**, the basic render loop,
1280×800), Plasma session of `test`. Every number is an interleaved A/B in one session (orig, new, new,
orig; plasmashell restarted under `WAYLAND_DEBUG` for every run, the app started under it for every app),
as in docs/ko/latency.md; values are the medians of each run, "run 1 / run 2". "→ frame" = from the action (the
D-Bus call or the `notify-send`, or the click's release as the client got it) to the next committed buffer.
"Gaps" = intervals > 25 ms between commits in the 400 ms after the action.

### What was added

| Where | Motion | File |
|---|---|---|
| OSD (음량 / 밝기 / 마이크) | a value change while the OSD is up: the bar glides to the new value (the fill is full width and slides inside a clipping track: translation, no width animation; 55 % of the way in the first frame, the rest in `slideMs`); a held key retargets from where the fill is; a fresh show puts it in place. The % text is exact at once | `lib/delayos/qml/.../osd/Osd.qml` |
| Notification banner, busy stack | a notification that takes the place of the shown one: drawn in that frame at 45 %, drops in 7 px from above (a newer one) or rises from below (the next older one after the shown one went), `swapMs`; the "+N" badge pops (0.7 → 1, back-ease, `fastMs`) when the count grows | `controlcenter/.../NotificationIsland.qml` |
| Status area (top bar / taskbar tray) | an indicator that comes (Windows apps, Bluetooth, 집중 모드 bell) is drawn at its place at 45 % / 0.85 and springs in; a glyph that comes into a button (Bluetooth next to the bell) the same (positioner `add`); every button left of a width change (an indicator, the clock gaining a digit, battery %) slides from where it was (translation, `slideMs`) instead of jumping by that width. Armed 2.5 s after the shell starts (the first fill is no change) | `status/.../main.qml` |
| 설정 › 앱 지원 | the eight anti-cheat checks arrive after `sb.appsupport.eac`: they cascade in (`SListIn`) | `pages/AppSupport.qml` |
| 설정 › 배경 / 개인 설정 / 색 previews | a wallpaper that had to be loaded (new picture, light ↔ dark) fades in over the base colour (40 % → 1, `swapMs`); a cached one is there at once | `components/PreviewThumb.qml` |
| `Theme.startAfterFrame(winOrItem, anim)` | see "First frame" below; used by the shell motion above and by the shared app helpers | `DelayUI/Theme.qml` |

### First frame: an animation started with the change held the change's frame up

The first A/B of the banner swap showed **+4 ms** on the frame that shows the new notification (busy stack,
n = 12 per run: orig 7.9 / 6.3, swap started at once 12.0 / 12.1). The content was the same in both; the
difference was only that an animation was started in the same event. With the CPU scene graph the basic
render loop then waits for the animation timer's tick before it draws. Starting it from `afterAnimating`
(while that frame is being made) still cost the 4 ms (10.0 / 10.0 vs 6.1 / 6.2); starting it once the frame
has been swapped did not (6.35 / 6.47 vs 6.35 / 6.48). So:

- `Theme.startAfterFrame(winOrItem, anim)`: the caller sets the start state (≥ 35–45 % opacity, shifted,
  scaled) itself, the animation (no `from`) is started from the window's `frameSwapped` and moves from the
  next frame on. The connection's context is the Theme object, so with the threaded loop (GPU) the start is
  queued to the GUI thread. An item is mapped to its window through one probe item put in the window's root
  item for a moment (not in the item: that would relayout a Layout).
- Applied to all shell motion of this round and to the shared app helpers that run on an input: `TPageIn`,
  `SAppear` (DelaySys), `SSwapIn`, `SPage.enter`, `SDialog.open`, `SExpander` (설정 and DelaySys), the
  keyboard focus ring, 작업 관리자's page change and 성능 detail switch, 시작하기's step change.

### Shell: before / after

Final version (start after the swapped frame), n = 24 per run except the banner (12) and the OSD show (2):

| Path | Before | After | Frames in the 400 ms after / gaps > 25 ms (before → after) |
|---|---|---|---|
| OSD value change (`osdService.volumeChanged` while up) → frame | 6.65 / 6.32 | 6.59 / 6.28 | 46 → 612 frames (the glide); gaps 22 → 22–23 (one idle gap per window, the next change 250 ms later: the same before) |
| OSD show → frame | 16.7 / 14.5 | 13.3 / 12.8 | unchanged (the island motion was there) |
| Banner, busy stack (second `notify-send` while the first is up) → frame | 6.35 / 6.48 | 6.35 / 6.47 | 12 → 180 frames, 0 gaps |
| 집중 모드 on (bell indicator comes) → frame | 2.88 / 2.92 | 3.01 / 2.97 | 50 → 356–373 frames, gaps 1 / 0 → 1 / 0 |
| 집중 모드 off (indicator goes, row closes up) → frame | 2.14 / 2.13 | 2.09 / 2.15 | 48 → 335 frames, 0 gaps |

The two versions measured on the way (banner swap, n = 12): animation started in the change's event 12.0 /
12.1 ms against 7.9 / 6.3 before; started from `afterAnimating` 10.0 / 10.0 against 6.1 / 6.2 — both rejected.

### The app motion of §4: checked

Read against the rules (GPU-only properties, first frame = target state, instant with motion 0, Theme
tokens); all of it uses opacity, scale, translation and Theme tokens and is guarded by `Theme.motion > 0`.
Changed:

- **Every motion started in the input's event** (all helpers above): moved to `Theme.startAfterFrame`, see
  the numbers below.
- 드라이버: the device rows cascaded on **every** scan (다시 확인, after each install) and the stagger had no
  cap (`index × staggerMs`); now only the first list cascades (as `SListIn` / Android's `appsIn`), at most 8
  steps.
- 작업 관리자 process table: a process that starts faded in from **0** (a blank row in its first frame); now
  from 35 %, like the other lists.

Kept as they are: the Android tile cascade (first list only, capped), 시작하기's step marks and 완료 check,
the Store `SAppear` uses (scales only where content arrives from the backend, AppPage at 99 %, or on a
panel like a dialog card, GamesPage at 96 %: not on a click's page; not measured, the Store needs the
network here), `SListIn`, the expander
arrow's rotation (a transform, no relayout). Changed after measuring: see "DelayStrap" below.

App A/B: three versions in turn (orig = 69ef61e, before §4; draft = 3efee1a, §4 as committed; fixed = this
round), each app started under `WAYLAND_DEBUG` and placed at 1090×758, clicks through uinput, release → next
committed buffer, medians of n = 6 per run, two runs each (second in reverse order):

| Click | orig | draft | fixed |
|---|---|---|---|
| 설정: another category (page built) | 27.6 / 17.3 | 16.6 / 19.7 | 19.2 / 15.4 |
| 설정: 시스템 (kept page) | 3.20 / 4.09 | 3.50 / 4.07 | 3.92 / 3.66 |
| 설정: 시스템 › 디스플레이 | 3.90 / 5.05 | 4.11 / 4.02 | 8.68 / 4.97 (run 1: two slow page builds of six) |
| 설정: breadcrumb back | 3.10 / 3.92 | 3.58 / 3.72 | 3.48 / 3.71 |
| 작업 관리자: 성능 | 4.96 / 6.05 | 5.16 / 6.69 | 5.13 / 5.02 |
| 작업 관리자: CPU / 메모리 / 디스크 switch | 3.03 / 3.35 | 2.34 / 2.80 | 3.03 / 3.27 |
| 작업 관리자: 프로세스 / 서비스 / 시작 앱 | 16.7 / 11.5 / 12.9 | 16.5 / 11.7 / 13.8 | 15.9 / 12.3 / 13.1 |
| 시작하기: 시작하기 / 다음 / 뒤로 | 1.36 / 1.46 / 1.28 | 1.53 / 1.90 / 1.54 | 1.76 / 2.04 / 1.70 |
| 시작하기: browser card picked | 0.52 / 0.62 | 0.70 / 0.79 | 0.77 / 0.77 |
| 드라이버: 다시 확인 | 1.11 / 1.46 | 1.19 / 1.47 | 1.46 / 1.19 |
| DelayStrap wizard: 다음 / 뒤로 | 10.2 / 6.1 | 11.4 / 8.0 | 12.4 / 8.8 |

No frame gaps were added (0–2 per run in every version; DelayStrap's 다음 has 6 in all three, a page build).
Two follow-ups:

- **DelayStrap +1.5–2 ms** (draft and fixed alike): its page and step changes grew the page from 98.5 %. A
  whole page drawn scaled is expensive for the CPU scene graph. Fading only, n = 10 × 2: 다음 12.4 / 10.4
  (orig), 14.8 / 11.4 (with scale), **9.6 / 9.7** (fade only); 뒤로 8.2 / 6.3, 9.8 / 7.5, **6.4 / 6.0**
  (6552c20). The same default sat in `TPageIn` since round 2: now `fromScale` 1 (pages fade only);
  작업 관리자 › 성능 click 5.4 / 4.9 → **3.9 / 3.2 ms** (ac37b85). Store pages, the Android setup card, the
  드라이버 rows and DelayStrap's launcher use that default too.
- 시작하기 next / pick (+0.2–0.4 ms in the first run) was noise: in the n = 10 rerun the same files gave
  2.07 / 1.91 and 1.96 / 1.75 against 1.95 / 1.45 before, 뒤로 1.94 / 1.63 and 1.56 / 1.46 against
  1.94 / 1.38; no change made.
- The draft started its motions in the input's event; in the apps that showed no cost (draft ≈ fixed), unlike
  in plasmashell. The helpers use `startAfterFrame` anyway, so they behave like the shell.

### Not added (on purpose)

- **Stock Plasma system tray** (`org.kde.plasma.systemtray`, StatusNotifier icons such as Steam): it is
  Plasma's own applet, not in this repository; DelayOS configures it with `showAllItems` (no expander). An
  icon that comes still pops there; animating it means shipping a fork of the applet. The DelayOS status
  area next to it (above) is animated.
- 작업 관리자 graphs scrolling smoothly between samples: that is a redraw every frame while the window is
  open (idle cost); they step once a second as before. The graph pane already settles on a switch.
- A process row that ends still leaves at once (the rows below close up with `displaced`).

### Not verified

- Only on the CPU scene graph (this VM has no 3D). On a GPU (threaded render loop) `frameSwapped` comes from
  the render thread; the start is queued to the GUI thread through the connection's context object, which
  was not run here. If the threaded loop does not show the 4 ms, the helper costs one frame of delay before
  the motion starts and nothing else.
- Motion in 게이밍 / 최소 / potato (instant) and 절전 / low (shorter) follows `Theme.motion` / the tokens by
  construction; the modes were not switched in this run.
- In-between frames were not looked at frame by frame (VMware capture is too slow); end states and frame
  timing only. Keyboard: nothing here takes focus; the focus ring's change was run through the app A/B only
  indirectly (it is not on the clicked paths).
- Harness note: `sbench.py shell` starts plasmashell as a transient unit **without** the unit's drop-ins, so
  every earlier shell measurement ran with Plasma's stock OSD (no `QML_IMPORT_PATH`) and without
  `delayos-render.conf`; `r3shell.py` passes the unit's environment on.

Screenshots: `round3anim/` next to this run's notes (not in the repository).

Found on the way, not changed (not motion): every 설정 start logs `PreviewThumb.qml:18: Cannot open:
file:///usr/share/wallpapers/DelaySilk` (7×): the wallpaper is now named by its package (B2-6), and the
preview reads it as a file path; the preview then shows its base colour. Same in all three versions.

Commits: eadaa91 (shell: OSD, banner, status row, `Theme.startAfterFrame`), 54796ed (app helpers, 드라이버,
작업 관리자 rows, 앱 지원, previews), 6552c20 (DelayStrap fade only), ac37b85 (`TPageIn` fade only), 8232f95
(시작하기 step change).
