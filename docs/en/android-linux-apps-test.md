# Android apps and other-distribution apps: test report (2026-11-30)

Design: `docs/en/android-linux-apps.md`. Test machine: a headless VMware Workstation VM (`vmrun ... nogui`, 4 vCPU, 4 GB, UEFI,
the 2026.11.30 live ISO, a 40 GB second disk for the Waydroid image and the Podman storage), driven with
`tools/vm/vm.ps1` (HTTP agent), `spectacle` for screenshots and a virtual uinput mouse/keyboard for clicks and the Start
menu. The VM has a VMware virtual GPU (vmwgfx), so Android rendered in software (SwiftShader, `delay-android-gpu`).

## What was verified

| Check | Result |
|---|---|
| Waydroid starts in the VM (Rust binder kernel, binderfs) | yes: Android 13 (LineageOS 20) VANILLA, no Google apps; cold start 35 to 47 s on 4 vCPU / 4 GB |
| Android on a virtual GPU | without `delay-android-gpu` every Android system process crashes in a loop and no window opens; with SwiftShader it works |
| One window per Android app | yes: F-Droid, Notes and Markor open as three separate windows at the same time; each has its Android title ("Markor", "Calculator" (계산기)) and its own dock icon (the entry's icon, matched by app id `waydroid.<package>`); no Android home screen |
| Korean | Android locale `ko-KR`: names of the system apps ("Calculator", "Files", "Contacts"; 계산기, 파일, 주소록), Markor's first-run screen in Korean |
| Close cleanly | the window's own close button, and a close request from a KWin script, end the activity; with three windows closed together nothing stays behind. (Once, the KWin close request was ignored by the Calculator window; the close button worked.) |
| Stop with the last window | the supervisor stops session and container 12 to 15 s after the last window is gone; afterwards no waydroid, lxc, dnsmasq or Android process exists (`delay-android-app status`: container false, session false) |
| Start on demand | the Start-menu entry runs `delay-android-app launch`; container, session and app come up with one click |
| F-Droid | the client (`F-Droid.apk`, 12 MB) downloads from f-droid.org, its detached signature verifies against the F-Droid release key (`37D2C987...DBA2E89`, fetched from keys.openpgp.org), installs, opens as a window |
| An app from F-Droid | `delay-android-app fdroid-app org.fossify.notes` (API + repository download) installs and opens as a window |
| An .apk file | `delay-open markor.apk` (what a double-click runs) installs it; its Start-menu entry appears; notification "Markor installation finished" (Markor 설치를 마쳤습니다) |
| Uninstall an Android app | `waydroid app remove` fails with -3 for these apps; the fallback opens Android's own dialog "Do you want to uninstall this app?" (이 앱을 제거하시겠습니까?), OK (확인) removes the app and its entry (all three apps removed that way) |
| Polkit rule | for a subject that is local and active (a process of the user's Plasma session, `systemd-run --user`) `systemctl start/stop waydroid-container` needs no prompt (polkit log: `local=true active=true`) |
| Store page "Other Linux apps" (다른 리눅스 앱) | renders in Korean: tabs Debian/Ubuntu/Fedora, curated rows, search (curated match + "Install a Debian package of this name directly" (이 이름의 Debian 패키지를 직접 설치합니다)), installed section, disk card |
| Install a Debian app through the Store | typed "galc" in the page, clicked Install (설치) on Galculator: container created, set up, `apt-get install`, entry exported; progress bar with text on the row ("20% · Preparing the Debian container for the first time…" (Debian 컨테이너를 처음 준비하는 중…)) |
| Start menu | the DelayOS Start menu finds "Galculator (Debian)" with its icon; Enter starts it as a native Wayland window; the dock shows the entry's icon (window class `galculator` = `StartupWMClass`) |
| Container follows the app | up while the app runs; stopped 1.5 s after its window closed (`podman ps -a`: Exited); no `delay-linuxapp`, conmon or podman process left |
| Uninstall through the Store | clicked Remove (제거): package purged, entry removed; as it was the last app the container and its image are deleted (`podman ps -a`, `podman images` empty, state file `{}`) |
| Disk card | "Image 118 MB + apps 576 MB = 695 MB" (이미지 118 MB + 앱 576 MB = 695 MB) for the Debian container with Galculator (the 576 MB include the packages distrobox puts into every container on its first start) |

## Memory (VM, fresh boot, caches dropped, VMware balloon excluded)

"Used" = MemTotal - MemFree - Buffers - Cached - SReclaimable, which includes the zram pool. Same session, same open windows
(a Konsole), 4 GB VM.

| State | Used | Android / container processes |
|---|---|---|
| M0: idle, nothing started | 865 MB | 0 |
| Android running, one app (Notes) | 1803 MB (+938 MB) | 22 |
| M1: that app closed, Android stopped by itself | 937 MB (+72 MB) | 0 |
| M2: end of the whole run (Android: F-Droid, Notes, Markor installed, opened, removed; Debian: Galculator installed, opened, removed) | 906 MB (+41 MB, of which 109 MB zram pool holding 334 MB of swapped-out desktop pages) | 0 |

The 72 MB and 41 MB are not held by any Android or container process (the process table is empty, no loop device or overlay
mount is left, only `/dev/binderfs`, a few KB). They are desktop growth (KWin and Plasma buffers for the windows that were
opened, kernel slab of the mounted images); the target "0 extra MB" holds at the process level and is
within 1 to 8 % of the idle figure at the system level. A first set of measurements was spoiled by the VMware balloon: with the
host short of RAM it inflated by 0.4 to 1.1 GB, which looks like guest use unless `nr_balloon_pages` is subtracted
(`/usr/local/bin/mem.sh` of the test session does that).

While a Debian app runs the container adds `conmon` (2.5 MB x 2), `podman exec` (50 MB, distrobox) and the bash wrapper
(4 MB) next to the app (galculator 51 MB).

## Problems found while testing (fixed)

* Android crashed in a loop on a virtual GPU (vmwgfx): `delay-android-gpu` as `ExecStartPre` of the container service.
* `waydroid app remove` returns without error when it fails: the output is not trusted, the entry file is.
* The supervisor stopped Android under a running install when the session was restarted for the first-run properties, and
  stopped the container service too early: job lock first, `expect_window()` grace, container stop through polkit.
* A bind-mounted host font directory over `/usr/share/fonts` broke `dpkg` in the container: mounted at
  `/usr/local/share/fonts/delayos-host` instead.
* GIMP pulled in a terminal emulator that got an entry of its own: only the package's own `.desktop` files are exported
  (a meta package without any gets the new ones).
* `StartupWMClass` that distrobox writes when given a path is wrong: replaced by the desktop file's name.
* Exported entries had no icon when the package ships a pixmap only: the icon is copied out of the container.
* 22 MB Python wrapper per running Debian app: `delay-linuxapp run` is bash (4 MB).

## Not verified

* Hardware GPU path of Android (amdgpu, i915, nouveau): only SwiftShader was possible in the VM.
* The polkit rule for a subject that would otherwise be refused (the live user has a blank password and can always
  authenticate); the polkit log proves the rule's inputs (`local=true active=true`) for a Plasma-session process.
* Ubuntu and Fedora containers were not created (same code path; only package names and `dnf` differ). The Fedora and
  Ubuntu search APIs were checked with `curl`, not through the page; the Debian page search was.
* `.deb` / `.rpm` double-click (`delay-linuxapp install-file`) was not run.
* Android Apps (Android 앱) window buttons (Install F-Droid (F-Droid 설치), Install .apk (.apk 설치), right-click Remove (제거), "Turn off now" (지금 끄기), keep-running switch) were not clicked; the commands behind them were run.
* The content packages, the `profiledef.sh` file modes and the installed (non-live) system were not built or tested.
* Real windows size: the Android windows come up as large as the screen (Waydroid default).
