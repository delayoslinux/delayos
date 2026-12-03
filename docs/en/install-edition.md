# Install editions: Recommended (Full) and Minimal

On the "Software" page of the installer (title "How much of DelayOS should be installed?" (Korean: "DelayOS를 얼마나 설치할까요?")) you pick one of two. There is one image, and Minimal removes packages after the copy finishes.

| | Recommended (Full, default) | Minimal |
|---|---|---|
| Desktop, file manager, Settings, Store, terminal, calculator, notepad, Korean input, drivers, Gaming mode | Yes | Yes |
| Web browser (Chrome), VLC | Yes | No |
| Windows game support (Wine, Proton, winboot, WinBoat), Lutris, Bottles | Yes | No (Steam and Proton are installed if you choose them in the Store) |
| Android (Waydroid) | Yes | No |
| Distrobox, Podman, Docker | Yes | No |
| LibreOffice, GIMP, large KDE apps (Okular, Kate, KDE Connect, Filelight, etc.) | Yes | No |
| Performance mode | Default (no file) | `Minimal` (`/etc/delay/mode.conf`) (Korean: `최소`) |
| Disk usage right after install | 8.5GiB | 6.5GiB |

## How it works

1. The installer side (`etc/calamares/branding/delayos/notesqml.qml`) puts `recommended` or `minimal` into the GlobalStorage `delayos_software`. The disk sizes are read from `InstallSizes.qml` (see "Measurements" below).
2. `shellprocess@postinstall` passes it to `delay-postinstall` as `DELAYOS_SOFTWARE`.
3. Recommended: the same as before. It installs the medium's packages (Wine, LibreOffice, GIMP, etc., `packages-medium.x86_64`), and `delay-edition apply full` only writes `full` to `/var/lib/delay/edition`.
4. Minimal: `delay-medium install minimal` installs only the driver packages marked NVIDIA. Then `delay-edition apply minimal`
   - turns the protected list (`!` lines) into explicit installs,
   - removes the packages in `/usr/share/delayos/minimal-remove.list` with `pacman -Rns` (no internet needed),
   - writes `MODE=minimal` to `/etc/delay/mode.conf`,
   - writes `minimal` to `/var/lib/delay/edition`, and the names of the packages actually removed to `/var/lib/delay/edition-removed`.

The removal list lives in only one place, `usr/share/delayos/minimal-remove.list` (package `delayos-settings-base`). The protected list (`!name`) covers boot (kernel, GRUB, SB/MOK tools, snapshots, recovery), DelayOS packages, the desktop, the input method, drivers, and Gaming mode. If removing one package on the list would also remove a protected package, that package is skipped (`/var/log/delayos-edition.log`).

On any system you can preview what would be removed with `sudo /usr/lib/delayos/delay-edition check` (it changes nothing).

## Performance mode file (the part to align with the shell owner)

`/etc/delay/mode.conf`:

```
MODE=minimal
```

Only a Minimal install creates this file. When the shell decides on the mode config file, only `write_mode()` in `delay-edition` needs to change. When going back to the Recommended configuration, the `MODE=minimal` line is removed, and if there are no other lines the file is removed too (the shell's default applies).

## "Reinstall the recommended configuration" in the Store

On a Minimal install, a card appears at the top of the Store's first screen, and one button runs `pkexec delay-sys-helper edition-full` → `delay-edition restore` (polkit action `org.delayos.syshelper.edition-full`, one authentication). It needs internet.

- What gets installed: the removed packages (`edition-removed` plus the list) + the medium package list (`/usr/share/delayos/medium-packages.list`, excluding NVIDIA-only ones), restricted to those in the repository. AUR packages (WinBoat, Bottles) are not in the repository so they are skipped; install them separately from the Store via Flatpak or similar.
- When it finishes, `/var/lib/delay/edition` becomes `full` and `MODE=minimal` is removed.

## Measurements

Values measured by installing each on a VMware test VM (4 vCPU, 5GB memory, 40GB disk, the same ISO `delayos-2026.11.29`, internet connected), logging in after the first boot, closing the Getting Started window, and measuring after about 90 seconds.

| | Recommended (Full) | Minimal |
|---|---|---|
| Disk usage (`df /`) | 8.5GiB (9.11GB) | 6.5GiB (6.94GB) |
| Idle memory usage (`free -m` used) | 1134MiB | 1129MiB |
| Installed package count | 1406 | 1097 |
| Failed units | 0 | 0 (on this ISO `delay-hwtier.service` failed with an execute-permission error. The Recommended configuration uses the same ISO, so this is an ISO problem unrelated to the configuration, and it was fixed in a later repository update) |
| Settings, Store, file manager | Opens | Opens (the recommended-configuration card at the top of the Store) |

- Idle memory is almost the same, because the removed apps were not running. Minimal's benefit is on the disk and performance mode side.
- The packages removed in Minimal total 150 including dependencies (about 1.1GiB), and the remaining difference (about 0.9GiB) comes from not installing the medium packages (Wine, LibreOffice, GIMP, etc.).
- On a Minimal install, pressing "Reinstall the recommended configuration" in the Store and authenticating ran `delay-edition restore`, which downloaded and installed about 290 packages again (about 9.4GiB of disk), `/var/lib/delay/edition` became `full`, `/etc/delay/mode.conf` was removed, and the Store card disappeared.

To change the sizes, edit `fullGb` and `minimalGb` in `etc/calamares/branding/delayos/InstallSizes.qml`.

## What was not verified

- The install screens were tested by putting `notesqml.qml` and others into a live session (temporarily adding a copy line to `shellprocess_copyboot`). An install rebuilt with a new ISO was not done.
- The two installs above were upgraded with `[delayos]` repository packages that were uploaded after the ISO was built (network during install). So the installed Store/`delay-sys-helper`/polkit files were put in separately for the test. They are not needed once this change is in the ISO.
- The Flatpak fallback install in the Recommended-configuration restore (google-chrome, bottles) exists only as code and was not run (the test was run before that code was added). The AUR winboot/winboat-bin are not restored.
- Booting with Secure Boot (MOK) on, the recovery partition, and the snapshot entries were not booted separately on Minimal. Only the dependencies were checked with the protected list (`!` lines) and `pacman -Rs --print`, and on the installed Minimal system I confirmed that linux-delayos, grub, snapper, snap-pac, mokutil, sbsigntools, Plasma, fcitx5-hangul, flatpak, and delayos-shell remain, and that boot and login work.
- I did not open the Settings page that uses `Waydroid`/Wine apps (App support) on Minimal. The Getting Started (Welcome) wizard still shows the browser and Windows/Android support choices on Minimal (to align with the Welcome owner).
- The performance mode file format (`MODE=minimal`) was not decided by the shell owner; it is a provisional agreement.
- The Windows games side (hidden Windows partition) can still be selected on Minimal as it is (off by default).
- I added an executable-permission line for `delay-edition` to `profile/profiledef.sh`, but did not commit it because the same file has uncommitted changes from another owner (`delay-postinstall` and `delay-sys-helper` are invoked via `bash`, so they work without the permission).
