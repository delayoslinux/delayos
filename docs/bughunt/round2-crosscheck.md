# Round 2 cross-check

Second reader for the commits of round 2 and the gaming round: 115c0eb, e60fe30 (gaming mode, Steam, shader
caches), dfdcc9c (F-Droid key), 40c3383 (winboot), f5fa8e1, ee8185a, 9009c34, b70dd5a, 4128925 (shell and apps),
beaef45 (install, boot, recovery, idle), d755c94, a0a911b (login gates), and the open point of 2ff8b87 (clock
next to Windows). Method: the diffs read line by line for races, restore paths, root paths, stale stamps,
unit ordering, focus traps; a few targeted runs on `t12sb` (installed 2026.12.01 ISO, UEFI + Secure Boot).
No ISO build, nothing pushed.

## Bugs

| # | Severity | Bug | Fix | Commit | Test |
|---|---|---|---|---|---|
| X1 | medium | Clock next to Windows on a system installed before (2ff8b87): the switch to a local-time hardware clock ran only in the update of delayos-settings-base and needs a synchronised clock. On the usual first boot with a network the update comes first; nothing tried again until that package was updated once more | `/usr/lib/delayos/delay-rtc-windows` (the migration, same conditions) + `delay-rtc-windows.path` on `/run/systemd/timesync/synchronized` (timesyncd makes it at its first synchronisation of a boot) + `.service` (oneshot, RemainAfterExit); pulled in by `paths.target.d`. Marker = the path unit does not start. `post_upgrade` calls the script and starts the path unit when the clock is not synchronised yet | c7aa8e6 | VM, below |
| X2 | medium | `delay-greeter-watch` (beaef45): bash unsets `MON` and `MON_PID` when the coprocess (busctl monitor) ends, e.g. the bus restarted. With `set -u` the next `[[ -n $MON_PID ]]` ended the script ("unbound variable"); the unit has no Restart=, so the login screen was not watched for the rest of the boot. The intended fallback (5 s check) never ran | own copies of the PID and of the pipe | c652954 | bash alone: "MON_PID: 바인딩 해제한 변수". New script: monitor killed, service active, NRestarts=0 |
| X3 | low | same file: logind sends `SessionRemoved` only when the last process of the session is gone. A program that outlives the logout keeps the session "closing"; the script kept waiting and a login screen that did not come back was not noticed | `read -t 60`: the leader is looked at once a minute as well (builtin `kill -0`, no process; 0.017 wake-ups/s instead of 0) | c652954 | not reproduced (the transient unit for it was refused); from logind's behaviour |
| X4 | medium | Gaming mode with two users / after a logout: `delay-gamemode status` only cleaned up its own flags. A logs out with gaming mode on, or A's gamemoded dies: boost, paused timers, irqbalance and, on a Ryzen X3D, the CCD split (system.slice on half of the cores) stayed until A logged in again or the PC restarted | status calls the helper for any plainly dead flag: a toggle whose owner has no `/run/user/UID`, a game flag whose gamemoded is gone. The helper checks again under its lock | 8baf3a3 | VM: toggle of a uid with a session kept; without one ended by another user's status; dead game flag likewise; irqbalance and fstrim.timer active again |
| X5 | low (root path) | `ccd_on` (115c0eb) runs as root and took unit names from the folder names in every logged-in user's delegated cgroup (`app.slice/*`): a user can make a folder with any name there. A tab or line break wrote lines of its own into `/run/delay-gamemode/ccd` (read back by `ccd_off`), a leading `-` was an option for root's `systemctl`. No escalation found (the values that can be forged end in `.scope` and are refused), but nothing checked it | only unit-name characters, no leading `-`; uid numeric | 8baf3a3 | regex against real names (`app-foo\x2dbar@autostart.service` passes), `-H.scope`, tab, line break (refused) |
| X6 | low | `delay-postinstall` (beaef45): an early exit killed `delay-cpu-opt prefetch` but not its `timeout pacman -Syw` child (up to 40 min of download in the new system while the installer unmounts it), and left `/var/lib/delay/cpu-opt-prefetch.*` | children first, then the script; the database copy removed | 8baf3a3 | read only, `bash -n` |

### X1 in the VM

| Case | Result |
|---|---|
| no Windows, clock synchronised | service runs once (`active (exited)`), no marker, `LocalRTC=no`; no second start |
| Windows' boot manager on the EFI partition, timesyncd stopped, no `synchronized` file | path `waiting`, service `dead`, nothing changed |
| timesyncd started | 2 s later `LocalRTC=yes`, RTC raw = local time, `/etc/adjtime` LOCAL, marker |
| owner: `timedatectl set-local-rtc 0`, path started again | `ConditionResult=no`, stays UTC |
| marker written while the path waits (the package update did it), then the file appears | one start, no trigger loop, 0 failed units |

Note: this VM reports `NTPSynchronized=yes` before timesyncd has had an answer (packet count 0); the new
trigger waits for timesyncd's own file, the script then asks `NTPSynchronized` as before.

## Looked at, fine

- Packaging: the new units, drop-ins and scripts are covered (`usr/lib/systemd/`, `usr/share/delayos/apps/`
  as folders; the three session scripts and `dev-zram0.swap` by name; modes in profiledef.sh).
- `delay-perfmode login` early exit reads the mode as `mode_of`/`saved_mode` do; with `normal` and no
  `perfmode.power` the full path does nothing either.
- `delay-steam-compat-session`, `delay-winboot-session`: the stamps go stale on every event that changes
  the answer (pacman's local database, both tool folders, config.vdf; the firmware boot list, which the
  hidden Windows of delay-winsetup changes too). VM: 3 ms and 28 ms.
- Autostart entries after a0a911b through `systemd-xdg-autostart-generator`: `sh -c "if grep -q … fi"`, no
  escaped character. (The image on t12sb predates a0a911b and shows the escaped `\$c`.)
- `dev-zram0.swap` from /etc: active, 5.8G, priority 100, `Before=umount.target` only.
- `NetworkManager.service` wants `systemd-hostnamed.service`; faillock.conf `deny = 5`, `unlock_time = 300`.
- F-Droid key file: fingerprint 37D2…2E89 = `FDROID_KEY`; `_gpg_ok` fails closed on every path.
- `delay-edition installed_set`: `pacman -T` and `pacman -Qq NAME` both answer for a "provides".
- `ccd_detect`: the associative array in `(( ))` works with keys like `0-7,16-23` (run in bash on the host).
- `MenuItem.keySlides`: both menus that use MenuNav (Win+X, power menu) have a `MenuKeyHighlight`.
- 설정 controls (SButton, SDropdown, SRow, SSlider, SToggle), DelaySys SCheck/SExpander, TNavItem,
  `Theme.focusRing`/`keyClick`, ResultRow, lock screen and SDDM buttons: no focus trap, no binding to an
  undefined name found by reading.

## Noted, not changed

- Shader cache folders (`delayos-shader-cache.conf`, 90 d): DelayOS mounts with `noatime`, so "not used for
  90 days" is "not written for 90 days". A game whose DXVK/VKD3D cache is complete loses it although it is
  played. Low (one session of compiling); either no age or a much longer one.
- Lock screen (ee8185a): `retryFallback` sends the kept password after 1.5 s whether PAM has asked or not.
  The comment in the same file measures up to 2.6 s for the prompt after a wake; in that case the answer is
  dropped, the field comes back with the prompt and the password has to be typed again. Needs a session
  test before it is changed.
- winboot (40c3383): with Fast Startup on (the Windows default) the switch is refused on UEFI until it is
  turned off (install.ps1 asks). Deliberate; first-time users will meet the message.
- `dev-zram0.swap` fixes `Priority=100` and `Options=discard`: a changed `swap-priority`/`options` in
  zram-generator.conf is ignored while the file is there (the file says how to get the generator's back).
- Gaming mode: a gamemoded that dies in the middle of a session leaves the boost until the next switch or
  login (status is only asked then); apps started between the switch and the next game start are not moved
  to the other CCD. As designed.
- `delay-postinstall`'s mkinitcpio hook override stays if the script is killed with SIGKILL; the installation
  is not finished then anyway.

## Not covered

- install.ps1 on a Windows (owner reset, ACL), wbui's logout watch and the lockout flow of the lock screen
  in a real session, the CCD split and the IRQ move on a Ryzen X3D (the VM has one L3 domain).
- Most of f5fa8e1 beyond the controls: StartPanel, CommandBar, ClipEmojiPanel, CalendarPopover, ProcTable,
  the Store pages, SInstallButton, 파일 탐색기 (read in part or not at all, not run).
- Recovery image (zstd, masks): needs an ISO build. `delay-edition restore`, the Proton prefetch and the
  hook override in a real installation.
- t12sb keeps the files of this pass (delay-rtc-windows + units, delay-greeter-watch, delay-gamemode,
  delay-gamemode-root); clock and markers are as before.
