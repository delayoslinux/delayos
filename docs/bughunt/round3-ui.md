# Round 3: UI that round 2 did not read, 설정 / Store / DelayStrap end to end, the four noted items

Scope: the round-2 QML nobody reviewed (StartPanel, CommandBar, ClipEmojiPanel, CalendarPopover, ProcTable,
the shared popup / search parts under them, 파일 탐색기's new transitions), every 설정 backend (`sb/*.py`) and
page, the Store and DelayStrap, and the four items of `round2-crosscheck.md` "Noted, not changed".

Method: the shell QML, the lock screen, the gaming-mode scripts and the task manager were read by me, line by
line. 설정 and Store / DelayStrap were read by two read-only reviewers in parallel (one each, about 6,000 and
5,500 lines); every finding fixed here was read again in the code before it was changed, and the ones marked
"VM" were run. Tests on `t12sb` (installed 2026.12.01 ISO, UEFI + Secure Boot, ko_KR session), files copied
from the repository. No ISO build, nothing pushed.

Commits: 95d5486 (noted items), d55ab2c (shell, 작업 관리자), e733022 (설정), 4a07a1d (Store, DelayStrap,
DelaySys controls).

## 1. The four noted items: decisions

| Item | Decision | Commit | Test |
|---|---|---|---|
| Shader caches, 90 d rule | **No age rule.** `delayos-shader-cache.conf` only makes `~/.cache/dxvk` and `~/.cache/vkd3d-proton`. With `noatime` "not used for 90 days" is "not written for 90 days": a complete cache of a game played daily was deleted. The files are one per game (tens of MB); the large caches (Mesa, NVIDIA) keep their 10 GB caps | 95d5486 | read only (tmpfiles syntax; the rule is `d … - - -`) |
| Lock screen `retryFallback` | **Fixed.** The retry password after a lockout is only sent from the prompt signal. The timer no longer sends anything: after 10 s without a prompt it ends the wait ("확인하지 못했습니다. 암호를 다시 입력하세요.") so "확인하는 중…" cannot stay | 95d5486 | VM, below |
| `/etc` `dev-zram0.swap` | **Replaced by a generator.** A drop-in cannot do it: zram-generator writes `Before=swap.target` into its unit itself, and a drop-in cannot take a dependency away (tried first: `Before=umount.target swap.target`). `delay-zram-swap-generator` runs zram-generator once more into a scratch folder and copies its unit, minus that line, into the early generator folder. Priority, options, device list: whatever zram-generator.conf says | 95d5486 | VM, below |
| Boost stays when gamemoded dies | **Hooked into gamemoded's exit**, no watcher process: `gamemoded.service.d/10-delayos-exit.conf` `ExecStopPost=-delay-gamemode gamemoded-exit` → `delay-gamemode-root game-end` (waited for; the helper already ignores it while a toggle or another user's game wants the boost) | 95d5486 | VM, below |

### Lock screen, in a session

PAM made slow on purpose (`auth optional pam_exec.so quiet /usr/bin/sleep 3` in front of `/etc/pam.d/kde`, removed
afterwards), so every conversation asks 3 s after it starts, as after a wake. Five wrong passwords (faillock
shows 5 entries, the lock message is on screen), `faillock --reset`, then the right password once.

| Version | Result |
|---|---|
| before (848be11) | `kscreenlocker_greet: Received prompt response, but no pending prompt was found!` 1.5 s after the failure; still locked 12 s later, the field waiting for Enter again |
| 95d5486 | unlocked by that one entry (`LockedHint=no`), no dropped response in the journal |

Also: a normal unlock after the idle lock, and one wrong password (message, shake, field back) with the new file.
The lock screen runs from Plasma's folder (the pacman hook copies it); a file copied by hand has to go there too,
which is why the first run of this test still showed the old behaviour.

### zram, in the VM

| Case | Result |
|---|---|
| generator's own unit (the `/etc` file removed), `swap-priority = 90` in a test `.conf.d` | priority 90, `Before=swap.target` |
| with a drop-in `DefaultDependencies=no` | priority 90, still `Before=umount.target swap.target`: not enough |
| with `delay-zram-swap-generator` | `FragmentPath=/run/systemd/generator.early/dev-zram0.swap`, `Before=umount.target` only, priority 90 from the configuration, swap active 5.8G, 0 failed units, scratch folder gone; `sysinit.target` @678 ms (701 ms with the generator's unit) |

A system that still has the old `/etc/systemd/system/dev-zram0.swap` keeps using it until the package update
removes it (it is no longer in `files.list`).

### gamemoded, in the VM

`gamemoderun sleep 600` as a user unit: game flag on, boost on, fstrim.timer and irqbalance inactive. `pkill -9
gamemoded`: 3 s later flag and boost off, both units active, power profile balanced; `ExecStopPost` exited 0,
sudo logged `delay-gamemode-root game-end`.

## 2. Bugs

Severity: high = a feature cannot be used or the wrong thing is acted on in normal use; medium = wrong state
shown or a failure hidden; low = narrow window or cosmetic.

### Shell and 작업 관리자 (d55ab2c)

| # | Sev | Bug and repro | Fix | Test |
|---|---|---|---|---|
| U1 | medium | **작업 관리자, keyboard acts on another process.** The table keeps the selected row as key (highlight) and as index (keyboard). Sorted by CPU or memory the model keeps the rows and swaps their content at every refresh, so the index points at another process a second later: Enter opened that one's details, ← → folded another group, ↑ ↓ continued from the wrong place. (Delete and the menu use the key and were right.) | `RowModel.indexOfKey`; ProcTable looks the index up before every key, scrolls the row into view, and drops the selection when the process has ended. "PID 복사" on an ended process no longer throws | app starts without QML errors; logic read, not driven with keys |
| U2 | low | **Enter in a burst ("calc" + Enter) can run another result.** `SearchModel.activate` ran `rows[0]` as it was at that moment: KRunner gets the text 12 ms after the key and the runners answer one after the other. While building the fix a version that took the first answer started KCalc for "calc" (the finished list has 계산기 first), which shows the partial list is real. HEAD itself gave the right app 6 times out of 6 at VNC typing speed: not reproduced there | an activation that comes before the runners have finished the current query waits for `querying` to end (as Milou's own view does), 300 ms at most; a changed query drops it | VM: Start and command bar, "calc" / "notepad" + Enter in one burst, 6 of 6 right, no QML warning |
| U3 | low | **Meta during the popup warm-up closes instead of opening.** `toggle()` saw the invisible warm-up window (150 ms, a few seconds after login) as open | `toggle()` treats warming as closed; `open()` already ends the warm-up | read only |
| U4 | low | **클립보드 / 이모지: a pane stays half faded and shifted.** Switch the tab and back within the animation, close, open the other tab by its shortcut (Win+. / Win+V): the pane that was interrupted is shown at about 50 % opacity and 14 px off, because only the incoming pane was reset | both panes are reset on every tab change (as StartPanel does) | read only |
| U5 | low | **클립보드: keyboard selection outside the list** after clips were removed with the mouse or 모두 지우기 (no highlight, Enter does nothing until ↓) | clamped when the count changes | read only |

Read and found fine: StartPanel (pane swap resets all four values; rows are slots keyed by index, hover only on
a real pointer move; Enter with no rows does nothing), CommandBar (own Hangul composition, read-only field,
suggestions vs. slots, `>cmd` quoting), CalendarPopover (month motion, wheel accumulator, midnight), PopupWindow
open / close / toggle in every order, ResultRow, SearchField (placeholder knows the preedit), LazyPopup, 파일
탐색기's direction-aware folder motion and the thumbnail fade (delegate reuse, source cleared mid-fade).

### 설정 (e733022)

| # | Sev | Bug and repro | Fix | Test |
|---|---|---|---|---|
| S1 | high | **비행기 모드 cannot be switched off.** The state was `"disabled" in` the table of `nmcli radio all`, which is translated under ko_KR ("사용 안 함"). Switch it on: the radios go off, the page reads "off" and the switch jumps back; every later click sends "on" again | one terse call `nmcli -t -f WIFI,WWAN radio all` for Wi-Fi and airplane state; a refused switch is reported | VM, ko_KR: `enabled:enabled` → False / True; all off → airplane True; Wi-Fi off alone → airplane False |
| S2 | high | **설치된 앱: no pacman app can be removed on a Korean system.** `pacman -Qo` / `-Qi` were parsed by their English words without `LC_ALL=C`: no package, no size, no 제거 button for any of them | `LC_ALL=C` for both calls | VM, ko_KR: 77 pacman apps, 77 with package and size, 54 removable (0 English lines in pacman's ko output before) |
| S3 | medium | **표시 언어 offers languages that are not generated and reports success when nothing changed.** The installer generates the chosen language and en_US; the list had seven. `plasma-localerc` was written before `localectl`, whose result was ignored: with the password prompt cancelled the session and the system disagreed and the page said "다시 로그인하면 적용됩니다" | only generated locales (and the current one) are listed; `localectl` first, the session files only when it succeeded; failure toast | VM: list is ko_KR, en_US |
| S4 | medium | **Snapshot name longer than 26 Korean characters fails without a reason.** The page cuts at 60 characters, the helper (LC_ALL=C) counted 80 bytes | helper limit 240 bytes | `bash -n`; read |
| S5 | medium | **"내 사진 사용" is never shown as the current wallpaper** (preview, border and name fall back to the first DelayOS wallpaper); a failed change still said "배경을 변경했습니다" | a path that is in no list is shown as itself ("내 사진: 이름"); a file inside a wallpaper package maps to that package; failure toast | read only |
| S6 | low | PC name from Korean input became `--PC`, taken as an option by hostnamectl | leading / trailing hyphens cut, `--` before the name, a message when nothing is left | read only |
| S7 | low | 업데이트: "마지막 확인" showed the current time at every redraw, also before any check and after a failed one | time of the last check that got an answer | read only |
| S8 | low | A cancelled password prompt (pkexec 126 / 127) was reported as an error in 복구 (다시 시작), 앱 지원, 설치된 앱, 업데이트 | no toast for 126 / 127, as the other pages do | read only |
| S9 | low | 앱 지원: the Android and distrobox 설치 buttons could start a second pkexec install beside a running one (the Windows one could not) | same `enabled` guard | read only |
| S10 | low | Wi-Fi key dialog ignored a key of 1 to 7 characters without a word; battery state "Unknown" shown in English | message below 5 characters (WEP keys are 5 or 13); "상태를 알 수 없음" | read only |

Checked and fine (reviewer, spot-checked): no subprocess on the GUI thread anywhere in 설정 (all `sb.*` calls go
through the worker pool, privileged jobs through QProcess); no shell strings from user text; helper arguments
match `delay-sys-helper`, `delay-shell-layout`, `delay-perfmode`, `delay-gamemode`; firewall switch on cancel and
failure; `nmcli -t`, `systemctl show`, `pactl -f json`, `kscreen-doctor -j`, `timedatectl show` are locale-safe.

### Store, DelayStrap, shared controls (4a07a1d)

| # | Sev | Bug and repro | Fix | Test |
|---|---|---|---|---|
| T1 | medium | **DelayStrap controls stop following the configuration after the first click.** DelaySys SToggle / SDropdown / SSlider assigned their bound property, which ends the page's binding: 그래픽 최적화 set to 품질, then the 저지연 preset: the file says performance, the dropdown still 품질; a write that failed left the switch on; "자동" did not move a slider back | the controls never write `checked` / `currentIndex` / `value`: the pick is shown (`on` / `index` / `shown`) until the bound value follows, and goes back by itself after 2.5 s when the page did not take it. The one unbound switch (FastFlag 편집기) sets its own value | VM: HiDPI switch → file `true`; 품질 → file `quality`; 저지연 preset → file `performance` and the dropdown shows 성능 |
| T2 | medium | **Store 설치됨 says "모든 앱이 최신 상태입니다" when the check failed** (offline) and during the first seconds of the check | `updates()` returns an error when `flatpak remote-ls` fails; the page shows "확인하는 중…" / "업데이트를 확인하지 못했습니다. 인터넷 연결을 확인하세요." | VM: online → list, `nmcli networking off` → `{'error': 'offline'}` |
| T3 | medium | **둘러보기: 게임, then quickly 오피스 can show the 게임 cards under the 오피스 chip** (answers come from a thread pool, the first load had no staleness check) | an answer for another category is dropped | read only |
| T4 | medium | **DelayStrap: the link from the website is joined again and again.** `pendingUri` was never cleared: every later 플레이, and starting DelayStrap from the menu, rejoined it | cleared when it has been launched | read only |
| T5 | medium | **DelayStrap profile import installs shell commands unseen.** "함께 실행" lines run through `sh -c` at every Roblox start and were taken from the imported file; a failing Sober part left the other parts already written | commands are not imported, the toast says how many were left out; the Sober part is written first | `py_compile`; read |
| T6 | low | Sober installed with `--user` was updated / repaired / removed with `--system` (fails, or installs a second copy); the Store removed Flatpaks with `--system` only | scope from the detected installation; Store uninstall without `--system` | read only |
| T7 | low | 다른 리눅스 앱: offline or any apt error (exit 100) was reported as "패키지를 Debian에서 찾지 못했습니다"; the disk-full / broken-storage detection never got the output | a failed `apt-get update` gives the network message; exit 100 alone is not "not found"; `_fail` gets the last lines | `py_compile`; read |
| T8 | low | Store / DelayStrap search fields: the placeholder was drawn over the Hangul syllable being composed | hidden while there is preedit text | read only |
| T9 | low | Bare "실패" toasts in DelayStrap | "완료하지 못했습니다" / "가져오지 못했습니다" | read only |

Checked and fine (reviewer): install / remove state is keyed by app id, not held in delegates; pkexec 126 / 127
returns the button; duplicate jobs are dropped; stale-answer guards on search, game results and the app page;
`delay-sys-helper` validates package names; Sober `config.json` writes are atomic with backup and keep unknown
keys; no shell strings from user input.

## 3. Found, not changed

- **Wi-Fi password on nmcli's command line** (`sb/net.py connect`): readable by other local users in
  `/proc/*/cmdline` for up to 45 s. No injection (argv list). The clean way (`nmcli --ask` on stdin, or a
  connection profile with a password file) needs a Wi-Fi adapter to test; the VM has none.
- **Store search and the Hangul preedit**: the search runs on `text`, so the syllable being composed is not
  searched until it is committed (Start and the command bar use `displayText`). Needs a run with the input
  method on.
- 설정: sidebar avatar stays the old picture until restart after a change; 디스플레이 배율 / 방향 and 전원 timeouts
  keep the failed pick when `kscreen-doctor` / the write fails; a custom scale (110 %) or timeout shows as the
  nearest list entry; the clock card after a time-zone change; nine sequential `du` calls on 저장소; Bluetooth
  pairing without an agent for PIN devices; avatar formats (webp / svg) copied as they are.
- Store: closing the window during an install (no guard); Flatpak CLI jobs without `LC_ALL=C`; `linuxapps.stream`
  checks its timeout only when a line arrives; the 0.25 s `installed_set` cache can serve the list from before a
  removal; `GameStore.reload` dropped while one is in flight.
- DelayStrap: CPU / memory / FastFlag fields save on Enter only; `mem=0` and CPU lists beyond the PC's cores
  are accepted; 모두 삭제 without confirmation; "게임 비공개 서버" as a default name; `delay-edition` messages
  with a space before the particle ("$fp 를").
- Start: the 고정됨 grid, 모든 앱 and the power button are mouse-only (typing searches, Esc closes: no trap).
  이모지: only the first search result can be picked with the keyboard.
- Calendar: 오늘 from the same month of another year does not play the month motion (cosmetic).

## 4. Not covered

- Driven by hand in the VM: only the lock screen, Start / command bar bursts and the DelayStrap 설정 page. The
  other fixed pages were started (설정 네트워크 / 시간, Store, DelayStrap, 작업 관리자: no QML or Python error
  in their logs) but not clicked through; U1, U3 to U5, S3 to S10 and T3 to T9 rest on reading.
- 비행기 모드 through the switch itself: commands from the test harness run outside the session and NetworkManager
  ignores their radio changes, so the state parser was tested with the radios switched as root.
- Wi-Fi, Bluetooth, battery, backlight, a second display: the VM has none.
- Store installs for pacman, Flatpak and 다른 리눅스 앱, the edition banner, DelayStrap pages other than 설정,
  the wizard: read by the reviewer, not run this round (round 2 ran a Flathub install).
- `delay-snapshot` with a 240-byte description; the package update that removes the old `/etc` swap unit.
- A kernel call trace appeared in the VM's journal at 15:06:04, the moment of an unlock; the VM was stopped
  before it was read (the virtual GPU driver is the usual source there). Not examined.
- `t12sb` keeps the files of this pass; the test autologin, the PAM delay, the zram test priority and the
  screen-lock setting were removed again.
