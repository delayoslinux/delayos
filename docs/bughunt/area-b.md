# Bug hunt, area B: desktop shell and DelayOS apps (2026-12-01)

Test bed: VM `areab` (full clone of `optapp`: installed DelayOS, Secure Boot, 4 vCPU, 6 GB, 3D on, headless,
1280×800), `pacman -Syu` to the published repository (shell 2026.11.30.1447, apps 2026.11.30.1126; their files
are identical to the repository HEAD 789ad07), then each fix copied over. Input: uinput mouse/keyboard in the
guest (`uin.py`), timings from `WAYLAND_DEBUG`, logs from `journalctl --user`, hangs from `/proc/*/wchan` + gdb.
Static: two independent read-throughs of every shell QML/JS file and every app (Python + QML), `qmllint`
(Qt 6.12) and `pyflakes` in the VM.

Status: PASS / FIXED (commit) / OPEN (not fixed, why) / n/t (not tested, why).

## Test matrix and results

### Static
| # | Check | Status |
|---|---|---|
| S1 | `qmllint` (Qt 6) over 215 QML files | PASS after fixes. Found the Connections block I had put into DockMenu (became the Dialog's mainItem: duplicate binding); fixed before commit. Remaining warnings are unresolved KDE imports and stylistic ones |
| S2 | `pyflakes` over every app / shell Python file | PASS (only unused imports/variables; two removed) |
| S3 | Blocking calls on the GUI thread | the update check, Wi-Fi connect etc. already run in the syskit pool; pool widened 4 → 8 (long calls blocked quick ones) |
| S4 | Cross-check QML ↔ Python names (173 backend calls) | PASS (all exist) |
| S5 | Journal after login and after every component | FIXED: `TypeError … clientArea` (KWin, every app window), `No signal handler for "dbusToggle"` (every `delay-shell` call). Left: `QProcess: Destroyed while process ("/bin/sh") is still running` ×2 at shell start, "Failed to get image from provider" for the two Settings rows whose icon is missing from the theme |

### Shell
| # | Component | Cases | Status |
|---|---|---|---|
| H1 | Top bar | Korean date/clock, status icons, gaming pill, menus | PASS |
| H2 | Dock | launch, running dot, app menu, empty slot, launch zoom | FIXED: launch zoom never ran (`effects.clientArea` is not in KWin 6 scripted effects; TypeError per window) — 7405e0f. FIXED: app menu could act on the wrong app after the task list changed; Esc did nothing — 7405e0f |
| H3 | Start | open/close ×100, search EN/KO, power menu, keyboard, Esc | FIXED: the Hangul syllable being composed was not searched (계산 → only "ㄱ"; verified before/after on screen) — 7405e0f. FIXED: power menu closed by a click elsewhere re-activated Start (stole focus) — 7405e0f. FIXED: off the top of the screen at 125 %+ on 800 px screens (clamped below the bar) |
| H4 | Command bar | type, results, web row, IME | FIXED: same preedit bug; the "웹에서 검색" row was cut off (8 results + web row in 8 rows) — 7405e0f |
| H5 | Control Center | tiles, mode chip, sliders, spam | FIXED: speaker click set volume to ~3 % instead of muting (verified: mute yes/no, 40 % kept); chip jumped back to the old mode when reopened during a switch (`delay-perfmode get` now waits on the set's lock); Focus with an end time never ended — 7405e0f. Rapid mode switching (6 sets 30 ms apart ×3): final mode always the last one PASS |
| H6 | Notifications / DND | banner, hover, click, +N, DND | FIXED: banner window was input-transparent: hover did not pause it, a click did nothing (verified: hovered 7 s stays, click puts it away) — 7405e0f. OPEN: 15 rapid mode switches produce 15 "게이밍 모드 켜짐/꺼짐" notifications (`delay-gamemode`, area C file) |
| H7 | Calendar | open, month nav, wheel | FIXED: touchpad/horizontal scrolling flipped months per event — 7405e0f |
| H8 | Task View, Alt+Tab, Meta+↓, snapping | | see below |
| H9 | Win+X | entries, Esc | PASS; FIXED: off-screen at 200 % (clamp) |
| H10 | Lock screen | lock, idle hide, keys, unlock | FIXED: after the 30 s idle hide no key woke the login part (focus stayed in the hidden field) — 7405e0f |
| H11 | SDDM | login | PASS (uinput password + Enter) |
| H13 | Perf modes | switch, rapid, persist | PASS (switch via CC; `perfmode` file and gaming flag consistent; rapid switching ends in the last mode) |
| H14 | Light theme | hover/selection | FIXED: 20 hover/selection/divider colours in Start, CC, calendar, clipboard, menus, results, banner and OSD were white overlays, invisible on light glass; now Theme tokens — 7405e0f |
| H15 | Scaling | OSD | FIXED: OSD showed 67 % at 100 % volume when the maximum is 150 % — 7405e0f |
| — | Clipboard / emoji | keyboard | FIXED: after using the emoji tab, Enter in the clipboard tab pasted an emoji and Delete edited the hidden field (verified: Down Down Enter now picks the clip) — 7405e0f |
| — | All apps | narrow screen, after installs, empty search | FIXED — 7405e0f |

### Apps
| # | App | Status |
|---|---|---|
| A0 | all syskit / delayapp apps | FIXED (high): **deadlock that froze the window** (Store showed KWin's "응답 없음" dialog during the app sweep). gdb: GUI thread holds the GIL inside a Python callback that makes QML load an image and waits in `QQuickPixmap::load`; Qt Quick's image thread is in the Python `image://icon` provider waiting for the GIL. A 40-line PySide test reproduces it in 8 s (sync and async providers); with file:// URLs it ran 15 s / 961 updates clean. Python image providers removed: icons and thumbnails are resolved by Python threads and loaded as plain files — 719b217 |
| A1 | 설정 (all 24 pages opened, screenshots) | PASS; FIXED: 화면 끄기 "안 함" read back as 10분; offline update check said "최신 상태"; linux-firmware counted as a kernel update; startup toggles read a different key than 작업 관리자 — 2c3c43c |
| A2 | Store | FIXED: remove during install marked the app 제거됨; cancelled password prompt showed pkexec's English text — 2c3c43c; deadlock above |
| A3 | 작업 관리자 | FIXED: 작업 끝내기 could not end a hung / stopped app (SIGCONT + SIGKILL after 3 s) — 2c3c43c |
| A4 | 파일 탐색기 | FIXED (high): after any trash/copy/move/undo the list kept the old entries and rename/new folder broke (reproduced with the shipped file: f1 deleted on disk, still listed) — 2c3c43c. Also: stale search results over a newer folder, undo of rename overwrote a file, partial trash not undoable, one bad mount emptied the drive list, `copy_file_range` 0 on FUSE/NFS wrote empty copies |
| A5 | 계산기 | PASS; OPEN (low): overflow shows "0으로 나눌 수 없음" (JS cannot tell 1/0 from overflow without a larger change) |
| A6 | 메모장 | FIXED: Ctrl+S while a big file was still loading wrote an empty file over it; characters the encoding cannot hold became "?" silently; second launch got relative paths — 2c3c43c |
| A7 | 캡처 도구 | FIXED: spectacle failing/hanging left the window hidden; same-second captures overwrote — 2c3c43c |
| A8 | 시작하기 | FIXED: "Windows 앱 지원 설치" always failed (five package names passed as one) — 2c3c43c |
| A9–A12 | 드라이버, 터미널, Android 앱, DelayStrap | PASS (open, first page, no journal errors) |
| — | prefork | FIXED: a slow answer (>0.5 s) started the app twice — 2c3c43c |
| — | icons | FIXED: Flatpak app icons were never found by the apps' own lookup; misses were cached for the whole session — 2c3c43c |

### Leaks
| Check | Result |
|---|---|
| plasmashell, 100 × 6 popups (Start, CC, calendar, command bar, Win+X, clipboard) open/close | RSS 544.8 → 542.8 MB, PSS 321.5 → 326.5 MB after 50, 326.5 after 100: no growth |

### Round 2 (after the host reboot)
| # | Item | Status |
|---|---|---|
| H3/H4 | Search results | FIXED: the KRunner default web search row came 250 ms late, duplicated our web row, reset the selection; DelayOS apps ranked after KCalc/LibreOffice; global-shortcut and developer-tool noise — 7d9f9b8 |
| H3 | Start 추천 full of 캡처 도구 temp grabs ("rootrun/user/1000") | FIXED: removed from the activity statistics after a grab and after quit, grabs deleted on quit — 15b603e |
| H15 | Start at 150 % on 1280×800 cut at the bottom | FIXED: height follows the screen — 15b603e (checked at 150 % and 100 %) |
| H9 | Win+X / power menu keyboard | FIXED: ↑/↓/Enter/Space — 7d9f9b8 (checked) |
| H13 | Gaming → log out → log in → 일반 | FIXED: animations stayed off for good (shipped script: saved speed "0") — 959b392 (checked before/after). Note for area C: `delay-gamemode anim_off` overwrites an existing gaming-anim file; keeping it would fix the cause there too |
| H13 | Power profile after 절전 → 일반 from test shells | n/t: power-profiles-daemon refuses switches from processes outside the active session (polkit), so the VM harness cannot test it; from the Control Center it switched |
| A5 | 계산기 overflow text | FIXED — 7d9f9b8 |
| H11 | SDDM double Enter | FIXED (one login at a time) — 7d9f9b8; not exercised |
| H10 | Lock screen after idle hide | NOT reproduced (keys work in the shipped version); a defensive focus reset is in 7d9f9b8 |
| — | Files "최근 항목" listing temporary files | FIXED — 7d9f9b8 |

### Not tested / still open
- Multi-monitor: VMware headless VM has one virtual output (n/t).
- Lite session, SDDM wrong password, Task View / Alt+Tab / Meta+↓ / snapping keyboard checks: not re-run this round
  (unchanged code; last round's results in docs/latency.md).
- Offline Store and disk-full: n/t (the update check offline message was fixed statically and is untested at run time).
- Notification "Critical" urgency under Focus mode, Wi-Fi tile when wired, accent-text contrast (#2A0F0A on the accent):
  design decisions, left as they are.
- 계산기 programmer mode shows "0으로 나눌 수 없음" for every error.
- 15 rapid mode switches = 15 gaming notifications (delay-gamemode, area C).
- `delay-store`/apps measured +0–10 ms first frame after the deadlock fix (see docs/latency.md); cause not isolated.

### Places that would benefit from animation (for the animation round)
- Start 추천 and search results appear without transition (rows swap in place).
- Command bar height changes when results change: a size animation exists, results themselves pop.
- Clipboard panel: deleting a clip removes the row instantly.
- Notification list in the Control Center: "모두 지우기" removes everything at once.
- Win+X / power menu keyboard highlight jumps (no slide like the hover fade).
- Files: thumbnails pop in when ready (a short fade would hide it); folder switch has no transition.
- Settings: dropdown value change and page switch inside a category.
- Store: install button → progress has no morph.
- Lock screen: login part appears with a fade only, the clock does not move smoothly on wake.
