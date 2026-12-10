# Disk diet

DelayOS installs fewer files than the packages contain. The rules are in one file,
`/etc/pacman.d/delayos-noextract.conf` (pacman `NoExtract`). They apply three times:

- `build.sh` builds the live image with them;
- the installed system reads them from `/etc/pacman.conf`, so updates and new packages follow the same rules;
- `delay-postinstall` removes matching files from the packages the installer brings from the medium.

Nothing is removed from `/usr/share/licenses`.

## What is left out

| What | Size (image, unpacked) | Why it is safe |
|---|---|---|
| Manual pages, info pages, package docs, help pages except C and Korean | (round 1) | no viewer is installed |
| Translations except Korean and English | (round 1) | another language gets its own files (`delay-langpack`, [i18n](i18n.md)) |
| Python test suites | ~100 MB | nothing imports them |
| Noto CJK: 4 Sans and 5 Serif weights | ~190 MB | the UI uses Regular, Medium and Bold |
| Papirus-Light and the 32/64 px Papirus copies | ~40 MB | SVG scales from the next size |
| **Round 18:** development files: headers, `.gir`, static libraries, CMake files, Qt metatypes | ~420 MB | no compiler is in the image; see below |
| **Round 18:** sched_ext schedulers other than `scx_lavd`, `scx_bpfland` and `scx_loader`, plus `scxtop` | ~136 MB | Settings offers only BORE, lavd and bpfland |
| **Round 18:** Marvell Prestera firmware | ~71 MB | it is for data-centre Ethernet switch chips |
| **Round 18:** NVIDIA GSP 535.113.01 firmware for nouveau | ~38 MB | kernels since 6.16 load 570.144 first, and it ships in the same package |
| **Round 18:** Noto "UI" duplicates, Noto Serif Display, five historic scripts | ~31 MB | fontconfig uses the plain family for the same text |
| **Round 19:** more development files: qmake `mkspecs`, `aclocal` macros, Vala `.vapi`, Python type stubs (`.pyi`), sanitizer runtimes (`libasan`, `libtsan`, `liblsan`, `libubsan`, `libhwasan`) | ~25 MB (estimate, not measured on an image yet) | only a build, an IDE or a program built with `-fsanitize` reads them; `delay-devfiles on` brings them back |
| **Round 19:** the stock Plasma wallpaper "Next" (package `breeze`) | to be measured (PNG: the same size in the ISO) | every DelayOS screen names its own wallpaper |
| **Round 19:** Qt's SBOM files (`/usr/lib/qt6/sbom`) | a few MB | text for licence audits; nothing reads them at run time |

## Packages that are no longer in the image (round 18)

| Package(s) | Size | Instead |
|---|---|---|
| `qt5-wayland` (with all of Qt 5) | ~108 MB | nothing in the image uses Qt 5; a Qt 5 app installed later runs through Xwayland |
| `distrobox`, `podman`, `fuse-overlayfs` | ~106 MB | one click on first use: Store "Linux 앱 지원 설치", or a double-clicked .deb/.rpm |
| `waydroid`, `waydroid-helper`, `waydroid-script-git`, `python-pyclip` | ~50 MB | one click on first use: the Android window, Settings › App support or the Welcome app; the helpers come from the `[delayos]` pool together with waydroid |
| `tesseract-data-afr` | 7.5 MB | `tesseract-data-eng` (Spectacle's text recognition reads English; pacman used to pick Afrikaans) |
| `python-matplotlib`, `python-numpy` and their 11 dependencies (BLAS/LAPACK, Pillow, fonttools, ...) | ~139 MB | only the graph script `mangoplot` needs them: optional in our `mangohud` build (`pacman -S python-matplotlib` brings them back); overlay and logging unchanged |
| Microcode of the other CPU vendor (installed system) | up to 34 MB | `delay-postinstall` keeps `amd-ucode` or `intel-ucode` for the CPU of the PC |
| **Round 19:** `xf86-video-amdgpu`, `xf86-video-ati`, `xf86-video-nouveau` | ~1 MB | Xorg drivers; SDDM and every session are Wayland, and the net-install image never had them |
| **Round 19:** `mkinitcpio-nfs-utils`, `nbd` | under 1 MB | only the PXE hooks of the live initramfs used them, and `build.sh` removes those hooks |

Android apps and Linux app support both download a full system image before the first app runs, so they
need the internet anyway. Installing them on first use costs one extra click and no capability.

## Development files

The image has no compiler: DKMS needs only kernel headers and gcc's own include directory, which are not
affected. Userspace builds need the headers, and they come back automatically:

- `/usr/local/bin/makepkg` (found before `/usr/bin/makepkg` in `PATH`, so `yay` uses it too) runs
  `delay-devfiles ensure` before a real build. Steps that build nothing (`--printsrcinfo`, `--verifysource`)
  skip it.
- `delay-aur` (the Store's AUR installs) runs it after installing `base-devel`.
- After `gcc` or `clang` is installed, a pacman hook prints how to get them for builds by hand.

```
delay-devfiles status    # on/off, and how many packages still miss development files
sudo delay-devfiles on   # keep them from now on and reinstall the packages that miss them
sudo delay-devfiles off  # leave them out again for packages installed or updated from now on
```

`on` writes `/etc/pacman.d/delayos-noextract-dev.conf` (read last, after the language rules) and runs one
`pacman -Syu` with the affected packages as targets. It never does a partial upgrade. The first time this is
about 600 packages, roughly 900 MB to download. Packages that no repository has, such as AUR builds, are skipped.

An existing installation that already has `gcc` or `clang` is switched `on` when `delayos-settings-base`
updates, so its builds keep working. Any other installation leaves the files out from its next updates.

## Getting something back

Comment out the line in `delayos-noextract.conf`, or add a `!path` rule at the end of the file, then reinstall
the package. For example, all manual pages: `sudo pacman -S man-db man-pages $(pacman -Qqn)`.

## Package cache

pacman keeps every downloaded package version under `/var/cache/pacman/pkg`; after a year of updates that is
easily more than 10 GB. Since round 18 a pacman hook (`90-delay-paccache.hook`) runs after every transaction
what Settings' "clean cache" does: `paccache -rk0`: the cache is emptied (since 12-11; before, the installed version
was kept). An installed package file is not needed any more, like an installer after the program is set up. To roll back the whole
system, use the btrfs snapshots.
