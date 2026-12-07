# Android apps and apps of other Linux distributions

Two ways to run what the DelayOS repositories and Flathub do not have. Both cost **nothing while unused**: no
daemon, no container started at boot, no process behind the Store page. Everything starts with the first app and
stops with the last window.

## 1. Android apps (Waydroid), each in its own window

| | |
|---|---|
| Android | Waydroid with the LineageOS image **without Google apps** (`waydroid init -s VANILLA`, about 1 GB to download and 2.3 GB on disk, once). The store is **F-Droid** (open source); the "Install F-Droid" (F-Droid 설치) button of the Android Apps (Android 앱) window downloads the client from f-droid.org and installs it only when `F-Droid.apk.asc` is a good signature by F-Droid's release key `37D2 C987 89D8 3119 4839 4E3E 41E7 044E 1DBA 2E89`, which ships with DelayOS (`usr/share/delayos/apps/android/fdroid-release-key.asc`, from keys.openpgp.org, fingerprint checked; no key server at install time). Anything else (no signature file, another key, gpg failing) refuses the install: before 2026-12-01 an unreachable key server or a missing gpg let the APK through on HTTPS alone. |
| Windows | `persist.waydroid.multi_windows=true`: every Android app is a normal Wayland window. Its title is the app's name, its app id is `waydroid.<package>`, so the task manager and the dock take the icon of the app's desktop entry. No Android home screen or status bar. |
| Entries | Waydroid writes `~/.local/share/applications/waydroid.<package>.desktop` (name from Android, icon `~/.local/share/waydroid/data/icons/<package>.png`). `delay-android-app sync` rewrites each entry: `Exec=delay-android-app launch <package>`, `StartupWMClass`, actions "App settings" (앱 설정) and "Remove" (제거). Android's language is set to Korean (`persist.sys.locale=ko-KR`) so the names are Korean when the app has a translation. The entries stay when Android is off, so the Start menu always shows the installed apps. |
| Idle | Container and session are stopped: 0 extra MB, 0 processes. `waydroid-container.service` is never enabled (`delay-android-helper init` disables it). |
| Start | `delay-android-app launch PKG`: `systemctl start waydroid-container` (polkit rule `50-delayos-android.rules`: the active local user may start and stop this one unit, no prompt), `waydroid session start`, wait for `sys.boot_completed`, `waydroid app launch PKG`, and one supervisor. First start only: the properties are set and the session is restarted once. Boot is detected from the session's own log line "Android with user 0 is ready". While Android runs, a launch skips all checks (a ready marker holds the session's pid): the app opens in about 0.2 s instead of 2.5 s. |
| Stop | The supervisor (`delay-android-app supervise`, one at a time via flock, not a daemon: it exists only while Android runs) asks KWin every 2 s how many windows have an app id `waydroid.*` (`org.kde.krunner1.Match` on `/WindowsRunner`). 12 s after the last one is gone it runs `waydroid session stop` and `systemctl stop waydroid-container`, then exits. An install in progress (job lock) keeps Android up; the supervisor holds that lock while it stops Android, so an app opened at that moment waits and starts Android again. A launch counts as expecting one more window than were open (up to 150 s), so a slow app is not stopped under its own start. "Keep running after closing windows" (창을 닫아도 계속 켜 두기) in the Android Apps window (`keepRunning` in `~/.config/delayos/android.json`) turns the stop off. |
| .apk | Double-click: `delay-open` -> `delay-android-app install FILE`: start, `waydroid app install`, entry appears, notification "<name> installation finished" (<name> 설치를 마쳤습니다), then Android stops by itself when nothing is open. Split packages (.xapk, .apks) are not supported. |
| F-Droid apps | Inside the F-Droid app (its window), or `delay-android-app fdroid-app <package>` (suggested version from `f-droid.org/api/v1/packages/<package>`, downloaded from the F-Droid repository, installed like an .apk). |
| Graphics | `delay-android-gpu` runs before every container start (systemd drop-in): on amdgpu, radeon, i915, xe, nouveau, msm, panfrost or virtio_gpu Android uses the GPU (GBM + Mesa); on anything else (VMware vmwgfx, VirtualBox, NVIDIA's proprietary driver) it renders in software (SwiftShader). Without this every Android system process crashes in a loop on a virtual GPU and no window ever opens. |
| Removal | Right-click an app in the Android Apps window or the "Remove" action of its Start-menu entry: `delay-android-app remove PKG`. Android refuses `waydroid app remove` for apps installed from a file (error -3), so Android's own confirmation window ("Do you want to uninstall this app?" (이 앱을 제거하시겠습니까?), Cancel / OK (취소 / 확인)) is opened (`android.intent.action.UNINSTALL_PACKAGE`) and the person confirms there; the entry disappears by itself. `pkexec delay-android-helper uninit` deletes the Android system itself (2 to 3 GB). |

Files: `usr/bin/delay-android-app`, `usr/share/delayos/apps/android/{androidctl,androidback}.py`, `qml/main.qml`,
`usr/lib/delayos/delay-android-{helper,gpu}`, `usr/share/polkit-1/actions/org.delayos.android.policy`,
`etc/polkit-1/rules.d/50-delayos-android.rules`, `etc/systemd/system/waydroid-container.service.d/10-delay.conf`.

Needs a kernel with binder (the DelayOS kernel has the Rust binder built in, `CONFIG_ANDROID_BINDER_IPC_RUST=y`).
`delay-sys-helper android-init` is the old entry (Google apps, container enabled at boot) and is no longer used by
anything; the new code uses `delay-android-helper`. Installations that were set up with the old entry still
have the container enabled at boot: `delay-android-helper migrate` (pacman hook
`76-delay-android-ondemand.hook`, at the next install or upgrade of delayos-apps) disables it once, keeps it
when a user switched "Keep Android on" (Android 켜 두기) on, and never touches it again afterwards (stamp:
`/var/lib/delayos/migrations/android-ondemand`). A running Android is not stopped by it.
`delay-android-helper init` removes a cut-off `system.img` / `vendor.img` when the download or the extraction
fails (exit code 28 when `/var/lib/waydroid` has less than 1.5 GB left), so "Android setup" (Android 설정) can simply be run again.

## 2. Apps of other distributions (Distrobox + Podman): Store > Other Linux apps (다른 리눅스 앱)

Debian (stable), Ubuntu (24.04) and Fedora (latest), one container each: `delay-debian`, `delay-ubuntu`, `delay-fedora`.

* **Page**: tabs per distribution, curated apps with Korean descriptions (28 to 30 per distribution), a search field
  that also asks the distribution's own index (Debian: sources.debian.org, Ubuntu: Launchpad, Fedora: mdapi; offline
  only the curated apps are searched) and a row "Install a package of this name directly" (이 이름의 패키지를 직접 설치합니다) for any package name.
  Installed apps with Open / Remove (열기 / 제거), and a "Disk usage" (디스크 사용량) card (image + container per distribution, total).
* **Install** (`delay-linuxapp install DISTRO PKG`, the Store runs exactly this): create the container on first use
  (`distrobox create`, the host's `/usr/share/fonts` mounted read-only at `/usr/local/share/fonts/delayos-host` so
  Korean text renders), let it set itself up (about 45 s), `apt-get install` / `dnf install`, find the new
  `*.desktop` files (diff of `/usr/share/applications` plus the package's own file list), export each with
  `distrobox-export --export-label "(Debian)"` to `~/.local/share/applications/delay-debian-<app>.desktop`, then fix the
  entry: `Exec=delay-linuxapp run <box> ...`, `StartupWMClass` = the app's desktop file name (the Wayland app id, so
  the taskbar shows the entry's icon), the icon copied out of the container when distrobox did not find it.
* **Running**: `delay-linuxapp run BOX CMD` is a bash script (3 MB): it records itself, runs the app, and when the app
  closes it stops the container (`podman stop -t 1`) unless another exported app or a `distrobox enter` terminal of
  the same box is still open. A stopped container costs nothing; starting it again takes 2 to 3 s.
* **Remove**: package (`apt-get remove --purge` + autoremove / `dnf remove` + autoremove), exported entries and icons.
  When it was the last app of that distribution the container and its image are deleted (`distrobox rm`, `podman rmi`).
* `.deb` / `.rpm` files: double-click -> `delay-open` -> `delay-linuxapp install-file`.
* State: `~/.local/share/delayos/linuxapps.json`, log: `~/.cache/delayos/linuxapps.log`. The page reads the state file
  and Podman's `containers.json`; Podman itself is asked only for the disk usage and only when a container exists.

Files: `usr/bin/delay-linuxapp`, `usr/share/delayos/apps/store/linuxapps.py`, `qml/LinuxPage.qml` (and 5 lines in
`qml/main.qml`: the sidebar item, `--linux`).

## Test (headless VMware, tools/vm)

Measured numbers and the checklist are in `docs/en/android-linux-apps-test.md`.
