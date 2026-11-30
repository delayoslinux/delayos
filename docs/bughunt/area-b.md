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

## 2nd pass (cross-check, 2026-12-01)

Same VM (`areab`, now with `svga.numDisplays = "2"`), every fix copied over the installed files and tried there.
Method: code reading of the shell QML, DelayUI/DelaySys, syskit and the app backends for what the first pass
did not look at, then targeted tests of the areas it left open. Not repeated: what it verified.
New harness pieces (in the VM only): `vmwlayout.py` (DRM_VMW_UPDATE_LAYOUT: gives a headless VMware guest a
second display), `hx.py` (the Store installer in a bare Qt loop, with an nftables rule that drops every
packet N seconds into the job), a KWin script that prints every window's geometry and output.

### New bugs

| # | Sev. | Bug and how to see it | Fix | Commit |
|---|---|---|---|---|
| B2-1 | high | **Notifications that arrived before the Control Center was first opened were never in its list.** Shell start, `notify-send` ×2, wait, open the Control Center: no 알림 section; only later ones appear. The panel is built at its first open (always under 8 GB and on the low tiers), and a *grouped* notification model created when rows already exist starts with 0 rows (an ungrouped one made at the same moment had both) | the model lives in the applet from the start; the list reads it | 9cf14a5 |
| B2-2 | high | **Sober / Store install on a network that swallows packets: no answer for > 350 s** (the first pass's "대기 중 200+ s"). gdb: libflatpak's first step is a blocking libcurl call whose name lookup (nss-resolve) cannot be interrupted, cancellable or not | stall watchdog (below) | d49daed |
| B2-3 | high | **Firewall "off" left the rules loaded**: `systemctl mask --now` masks first, and the masked unit has no ExecStop: unit inactive, table `inet delay_fw` still filtering (found while building the switch) | stop, mask, then delete the table if it is still there | b4fd91e |
| B2-4 | medium | **Three wrong passwords lock the account for 10 minutes and both the login and the lock screen keep saying "암호가 올바르지 않습니다"**, for the right password too (pam_faillock, Arch default) | PAM's message is shown in Korean with the minutes ("암호를 여러 번 틀려서 계정이 잠겼습니다. 10분 뒤에 다시 시도하세요.") | ee3baf2 |
| B2-5 | medium | **Lite session: no DelayOS app opens** on some GPUs (sway + Qt Quick OpenGL: "importing the supplied dmabufs failed", the app exits; all six tried on vmwgfx) | the session uses the CPU scene graph (`QT_QUICK_BACKEND=software`) | afc9250 |
| B2-6 | medium | **Second monitor shows Plasma's stock wallpaper** (also a new activity): the look-and-feel default named the wallpaper by path, Plasma 6 wants the package name | `Image=DelaySilk` | aa8c297 |
| B2-7 | medium | **White text on pale accents**: `Theme.textOnAccent` switched to dark only above a brightness of 0.72; white on 7 of the 11 accents of 설정 › 색 is under 3:1 (틸 2.1, 그린 1.9, 바이올렛 2.8). SButton and SCheck drew white whatever the accent | chosen by WCAG contrast | 01c11b9 |
| B2-8 | medium | **Power profile stuck on power-saver in 일반**: `power_restore` removed the saved profile before setting it; when the daemon refuses (a switch from outside the active session) nothing puts it back. The VM was in exactly this state from the first pass | the file goes only after the profile is back; next switch and next login retry | f2b12b3 |
| B2-9 | medium | **파일 탐색기 search**: an older search that ends after a newer one leaves the list empty and "searching" on for good (every thread wrote one result slot); superseded searches kept walking the tree; a second search from the results searched the home folder | only the current search answers, old ones stop | 49e2ef9 |
| B2-10 | medium | **Store offline**: an install without any route failed with "No such ref 'app/…/stable' in remote flathub"; every other failure was the tool's English last line (pacman's generic one) | answered at once in Korean; network / disk / lock / cancelled prompt said in Korean for all apps that use the installer | d49daed |
| B2-11 | low | Store, first start without an index and a dead network: catalog download up to 300 s with the index lock held | 25 s in the foreground, skipped without a route, the background refresh fetches it | d49daed |
| B2-12 | low | Lite session: 설정 rows with a theme-named icon were empty tiles (no KDE platform theme, Qt's theme "hicolor") | syskit names the theme of kdeglobals itself | afc9250 |
| B2-13 | low | Installer: progress was written to the job state and emitted from the libflatpak thread; every finished job leaked its QProcess; a program that failed to start said "failed to start" | queued signal, `deleteLater`, Korean text | d49daed |
| B2-14 | low | Greeter: a login that never gets an answer left Enter dead (the "one attempt at a time" guard) | 20 s guard | ee3baf2 |
| B2-15 | low | 계산기 programmer mode: +/- and NOT changed the hidden value while an error was shown | ignored during an error | 49e2ef9 |

### Decisions the first pass left open

- **Critical notifications during Focus: they show** (Windows' priority-only). Everything else is expired into
  the list unseen. The notification model's filters cannot express this (measured with Plasma 6: a model
  limited to critical urgency, and one with `showAddedDuringInhibition: false`, both list a normal
  notification that arrives during inhibition), so the banner applies the rule itself. Verified on screen:
  normal before → banner; Focus on, normal → none; critical → banner; Focus off → nothing pops up late;
  normal → banner. (9cf14a5)
- **Wi-Fi tile on a wired PC**: the tile is the connection in use ("이더넷", lit). Where there is a Wi-Fi
  adapter its circle still switches Wi-Fi and the status line now says so ("연결됨 · Wi-Fi 끔"); before, the
  click changed Wi-Fi with nothing on screen moving. Without an adapter the circle does nothing. (9cf14a5)
- **Text on accent fills**: white or near-black (#14161C), whichever has the higher WCAG contrast; the
  crossover is at a relative luminance of 0.198. Worst case of any colour 4.2:1. The default blue #4D6BFE
  keeps white at **4.3:1** (the shell's fixed dark brown #2A0F0A, left from an older accent, was 4.1:1);
  코럴 goes from 2.8:1 to 6.5:1. 4.3:1 passes AA for the bold labels and glyphs it is used for (3:1) but not
  for small body text (4.5:1): reaching that would mean a darker brand blue, which is not changed here.
  (01c11b9, 9cf14a5)
- **계산기 programmer mode error text**: "0으로 나눌 수 없음" only for ÷ and % by zero; anything else (a shift
  by a negative count, an unreadable expression) says "결과가 정의되지 않음". Backend checked with nine
  expressions. (49e2ef9)
- **Meta+↓**: already as on Windows (`delayos_windowkeys`): verified restore first, then minimise.

### Firewall switch (설정 › 네트워크 및 인터넷 › 보안 › 방화벽)

State without privileges (`sb.net.firewall`, part of `sb.net.state`): installed, active, masked, another
firewall enabled (firewalld / ufw / nftables: ours does not start then), `delay.firewall=off`, number of the
owner's rule files. Switch: `pkexec delay-sys-helper tools-service delay-firewall on|off` (polkit action
`org.delayos.syshelper.tools-service`, "시스템 서비스를 켜거나 끄려면 인증이 필요합니다"). Off asks first
("방화벽을 끌까요?") and is stop + mask (the unit is pulled in by NetworkManager, so `disable` changes
nothing); on is unmask + start, and fails with a message when a Condition skipped the start.
On: "밖에서 이 PC로 먼저 걸어오는 연결을 막습니다. 내가 시작한 연결과 집 안 네트워크의 게임, 스트리밍, 기기 연결은
그대로 됩니다." Off: "꺼져 있습니다. 이 PC의 열린 포트에 다른 기기가 접속할 수 있습니다. 공용 Wi-Fi에서는 켜 두세요."
Search: 방화벽 / firewall / 보안; `delay-settings firewall`. Verified through the UI: off (prompt, masked,
table gone), stays off across a NetworkManager restart, on again without a second prompt (table back);
`tools-service sshd on` and a bad action are refused (rc 2). (b4fd91e)

### Installer stall watchdog (syskit/installer.py)

A libflatpak install is cancelled when for 90 s (`DELAY_INSTALL_STALL`) neither its progress moved nor
TCP segments arrived (an operation at 100 % gets 600 s: deploying needs no network). Not the interface
byte counters: on a dead route the other devices' broadcasts still arrive and looked like a living download
(seen: never cancelled while two other VMs talked). Because the lookup step ignores the cancel, the
watchdog answers the job itself 12 s later and drops the stuck thread's late answer.

| Case (org.kde.kcalc from Flathub) | Before | After |
|---|---|---|
| packets dropped before the job, cold DNS cache | > 354 s, then killed by hand ("대기 중") | 104 s: "서버에서 응답이 없어 설치를 중단했습니다…" |
| the same with a 20 s limit | — | 32 s |
| packets dropped 10 s into the download, 20 s limit | — | 30 s after the drop |
| no route (`nmcli networking off`) | 0.1 s: "No such ref 'app/org.kde.kcalc/x86_64/stable' in remote flathub" | 0.0 s: "인터넷에 연결되어 있지 않습니다. 연결한 뒤 다시 시도하세요." |

Limits: another program's download counts as "the network is alive" (then libflatpak's own time-outs
decide, as before); the pacman and flatpak-CLI paths have no watchdog (pacman has its own low-speed
time-out, and a silent package hook must not be killed).

### Areas the first pass did not cover

| Area | Result |
|---|---|
| Multi-monitor (2 × 1280×800, second display added and removed live) | Panels and every popup (Start, Control Center, calendar, command bar, banner) on the panel's screen, at the right place, also with the pointer on the other screen. Window to screen 2 (Meta+Shift+→), maximise 1280,0 1280×800, snap left 640×800: correct. Unplug: window back on screen 1 under the top bar; plug: back on screen 2. No QML error, no crash. FIXED: wallpaper (B2-6) |
| Lite session (sway) | The VM's package still had the `swaybar_command` bar (no bar at all): already fixed in the repository (245205f), verified here: bar with Korean labels, terminal, Korean input started. FIXED: DelayOS apps (B2-5), icons (B2-12). 설정 and 파일 탐색기 screenshots taken |
| SDDM wrong password | Wrong ×1: red field + message, focus back in the field. Double Enter: one attempt. Empty password: refused. FIXED: lockout message (B2-4) |
| Task View, Alt+Tab, Meta+arrows, snapping | Meta+← 0,28 640×772; Meta+→ 640,28; Meta+↑ maximised; Meta+↓ restore, then minimise; snapped + Meta+↓ unsnaps; Alt+Tab switches and brings a minimised window back; Meta+W starts the overview effect, Esc ends it; title-bar drag to the left edge snaps. All correct after this round's changes |
| Power profile after 절전, from inside the session (`systemd-run --user`, as the Control Center does) | balanced → 절전: power-saver → 일반: balanced. PASS. (Outside the session the daemon refuses, which is how the first pass's VM got stuck: B2-8) |
| Store offline | PASS after B2-10 / B2-11 (installer message and index build); the footer text was already there |

### Still not verified / open

- **Disk full**: the Korean message for it (libflatpak "No space left", pacman "Partition / too full",
  "not enough free disk space") is matched by text only; no install was run on a full disk.
- B2-8's failure branch (the daemon refusing) was read, not provoked; the normal path was run.
- B2-9 (search race) and B2-13/14 are from code reading; the changed code ran without errors but the race
  itself was not reproduced.
- The firewall switch with firewalld/ufw enabled and with `delay.firewall=off`: the texts are there, the
  states were not set up.
- Multi-monitor with different scales or sizes, a panel moved to the second screen, and real hardware.
  The pointer of the test harness maps to one output only, so clicks on screen 1 with two screens on were
  not possible: popups were opened by `delay-shell`.
- After a lockout ends, the first correct password on the **lock screen** is still refused once: the PAM
  conversation that is waiting was started while the account was locked (kscreenlocker + pam_faillock;
  restarting it would count as another failure). The lock itself (3 tries, 10 minutes) is the Arch default;
  5 tries would be kinder on a home PC. For area D to decide.
- `loginctl terminate-user` while in a session left a black screen (SDDM: "Process crashed", no new
  greeter) until `systemctl restart sddm`. The VM's packages predate `delay-greeter-watch`; not checked
  with it.
- Keyboard access: DelaySys / Settings controls (SToggle, SRow, SButton, SDropdown) take no key focus, and
  the login screen's power buttons are mouse-only. A Tab order for the apps is a piece of work of its own.
- The default blue with white text is 4.3:1 (see the decision above).
- `Theme.qml` has both a property and a function named `pill` (qmllint); neither is used.
- 설정 › 네트워크's status card shows the Wi-Fi category icon for a wired connection.
