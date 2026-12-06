<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/banner-light.png">
    <img alt="DelayOS: an Arch-based gaming desktop" src="docs/assets/banner-dark.png" width="100%">
  </picture>
</p>

**English** | **[한국어](README.ko.md)**

# DelayOS: an Arch-based gaming desktop

DelayOS is a gaming-focused distribution built on Arch Linux and KDE Plasma 6 (Wayland). It ships a bottom taskbar (or an optional top bar and dock), English by default with a full Korean setup one boot-menu entry away, its own apps (Notepad, Calculator, Task Manager, Snip, Files, Settings, Store, ...), and the `linux-delayos` kernel (kernel.org Linux 7.3.x with BORE and other patches).

> Status: **beta**. Features that could not be verified on real hardware (for example Fortnite through EAC Linux v2) are marked as such in the docs.

## Download (no build needed)

**[Download the ISO](https://delayos.org/download/)** (`delayos-YYYY.MM.DD-x86_64.iso` plus `.sha256`, served from [SourceForge](https://sourceforge.net/projects/delayos/files/); the ISO is larger than GitHub's 2 GB release file limit). Website: [delayos.org](https://delayos.org/). Publishing steps and verification: [docs/en/release.md](docs/en/release.md). The ISO is about 4.2-4.3 GB <!-- size: measure --> (estimate until the next build is measured) and installs fully offline: the NVIDIA driver and the kernel headers for DKMS are included. A web browser is not: the first-start wizard installs the one you pick (Chrome, Firefox, Edge, Brave, Opera, Vivaldi), and apps like LibreOffice and GIMP install from the Store in one click.

1. Download the ISO and verify it: `sha256sum -c delayos-*.iso.sha256` (Windows: `Get-FileHash`).
2. Write it to a USB stick with Rufus (ISO or DD mode), balenaEtcher, or `dd`.
3. Boot the stick and run "DelayOS Install". You can also just try the live session without installing.

**One download, two editions.** The installer asks "Choose your edition":
- **Full** (default): everything, offline: Windows apps and games (Wine + Proton), Steam, Android apps, apps from other Linux systems (.deb/.rpm), the NVIDIA driver on NVIDIA PCs, the Store and all KDE extras. About X GB installed <!-- size: measure -->.
- **Lite**: the desktop, the core DelayOS apps, a PDF viewer, drivers, input methods and Windows apps (Wine), with a lighter look and a smaller zram cap; Proton for games is one click in the Store, and "Install everything (switch to Full)" brings the rest. About X GB installed <!-- size: measure -->.

Details: [docs/en/install-edition.md](docs/en/install-edition.md).

**Coming from Windows?** Step-by-step guide with the boot-menu keys, Rufus settings and Secure Boot: [How to install DelayOS](https://delayos.org/install/) ([source](site/install/index.html)).

## Build

**Windows (builds in WSL2; no window opens):**
```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1
```
**Arch Linux:**
```bash
sudo ./build.sh
```
The result is `out/delayos-YYYY.MM.DD-x86_64.iso`. The build downloads about 4 GB and takes 1-2 hours.

## Secure Boot

The DelayOS USB stick and installed DelayOS boot **with Secure Boot enabled**; you do not need to turn it off. Once per PC, enroll the DelayOS key on the blue screen that appears when booting the stick (about 1 minute, no password):

1. `Verification failed: (0x1A) Security Violation` -> **Enter**
2. `Shim UEFI key management` -> press **any key** within 10 seconds
3. Choose **`Enroll key from disk`**
4. Pick the DelayOS USB (`ARCHISO_EFI`; `DELAYOS_...` for sticks made in Rufus ISO mode) -> **`delayos-general-ca.cer`**
5. **`Continue` -> `Yes` -> `Reboot`**

After the reboot DelayOS starts, and DelayOS installed from this stick boots with the same key (it will not ask again). Screenshots, troubleshooting and how it works: [docs/en/secure-boot.md](docs/en/secure-boot.md).

<p>
  <img alt="Enroll key from disk" src="docs/assets/secure-boot/03-enroll-key-from-disk.png" width="49%">
  <img alt="Select delayos-general-ca.cer" src="docs/assets/secure-boot/05-select-cer.png" width="49%">
</p>

## Features

| Feature | Implementation |
|---|---|
| Translucent glass UI, blue accent (#4D6BFE) | KWin blur, `DelayDark`/`DelayLight` color schemes, DelayOS desktop theme and window decoration |
| Bottom taskbar (default), or top bar + dock | `org.delayos.topbar`, `org.delayos.dock`, `delay-shell-layout` |
| Start menu, command bar (Win+S), control center (Win+A), calendar, clipboard (Win+V), Win+X menu | `org.delayos.*` widgets and the `DelayShell` QML module |
| Game mode (Control Center, Win+G) | `delay-gamemode` (sched-ext LAVD performance mode) |
| Windows 11 keyboard shortcuts (Win = the Windows key) | KDE global shortcuts, KWin script `delayos_windowkeys`, fcitx5 ([docs/en/keyboard-shortcuts.md](docs/en/keyboard-shortcuts.md)) |
| Own apps | Notepad, Calculator, Task Manager, Snip, Files, Terminal, Settings, Store, Welcome, Drivers |
| Run .exe/.msi | Delay Engine (Wine/Proton, DXVK) |
| Android apps | Waydroid-based Android apps with a game-key overlay |
| App store | Flathub |
| System info | `delayfetch` (fastfetch with the DelayOS logo) |
| Low-end PCs | Lightweight session and automatic zram when RAM is small |
| Anti-cheat (EAC Linux v2) | `delay-eac setup`: boot entry with DelayOS's own signed EAC kernel (the DelayOS key is waiting for Epic's approval; not yet verified on real hardware); `delay-eac launcher`: installs the Epic Games Launcher (Preview) ([docs/en/eac-linux-v2.md](docs/en/eac-linux-v2.md)) |
| Installer | Calamares (install next to Windows, LUKS2 encryption) |
| No telemetry | KDE user feedback disabled |

## Performance

- **Kernel:** `linux-delayos` - Linux 7.3.x with BORE scheduler, BBRv3, Clang full LTO, -O3, 1000 Hz, full preemption, sched-ext; `linux-lts` as a fallback. Patch list and sources: [docs/en/packaging.md](docs/en/packaging.md#2-커널).
- **Scheduler:** sched-ext `scx_lavd`, ananicy-cpp (CachyOS rules), irqbalance, GameMode.
- **Memory:** zram (zstd), MGLRU, maximum `vm.max_map_count`.
- **I/O:** BFQ for HDDs, mq-deadline for SATA SSDs, kyber for NVMe (picked automatically).
- **GPU:** larger shader cache, ntsync, fullscreen compositor bypass.
- **Network:** BBRv3 with fq.
- **Boot:** automatic boot menu choice, unneeded wait services removed.
- **Own package repository:** the kernel, the DelayOS shell, apps and settings (`delayos-*` packages) and Proton are published in the `[delayos]` repository, so `pacman -Syu` keeps an installed system up to date. On x86-64-v3/v4 and Zen 4/5 CPUs, core packages rebuilt for that level (Mesa, Qt, KWin, ...) are used (`delay-cpu-opt`). The CachyOS repository is optional (`--source cachyos`). Details: [docs/en/packaging.md](docs/en/packaging.md), [docs/en/gaming-performance.md](docs/en/gaming-performance.md).
- **Gaming mode:** CPU EPP performance, LAVD gaming mode, highest AMD GPU power state, Ryzen X3D V-Cache core preference; restored to the previous values when turned off.
- **Benchmark:** `delay-bench` compares Windows (PresentMon/CapFrameX) and DelayOS (MangoHud) captures in the same way ([docs/en/benchmark.md](docs/en/benchmark.md)).

## Layout

```
build.sh              build the ISO on Arch (kernel -> AUR -> local repo -> mkarchiso)
build-windows.ps1     run build.sh in WSL2 Arch from Windows
aur-packages.txt      AUR packages (? marks optional ones)
kernel/               linux-delayos, linux-delayos-eac
packages/             pahole, delayos-sb-signed, delayos-* (PKGBUILDs and files.list that package airootfs),
                      proton-delayos, repo/curated.list (rebuild list per CPU level)
tools/                repository build/publish (repo-build.sh, repo-publish.sh, repo-update.sh, repo-fetch.sh), key generation,
                      iso-secureboot.sh (make the ISO boot under Secure Boot: shim + signed GRUB/kernel),
                      iso-medium.sh (/delayos on the ISO: install packages and recovery, 4 GiB file-size check),
                      vm/ (scripts to build and test headlessly on Windows + VMware)
profile/              archiso profile
  packages.x86_64     official-repo packages (live image)
  packages-medium.x86_64  packages kept off the image, carried in /delayos/pkgs on the USB and installed at install time
  airootfs/           system configuration, shell widgets, apps, themes
```

## Languages

The documentation is in [docs/en](docs/en/README.md) (English) and [docs/ko](docs/ko/README.md) (Korean). The ISO starts in English ("DelayOS (Korean)" in the boot menu starts it in Korean), the installer offers both languages, and the apps follow the system language ([docs/en/i18n.md](docs/en/i18n.md)).

## Credits / Inspiration

- **The DelayOS desktop (taskbar, apps, themes, wallpapers) was written from scratch for this project.** All code here is open under GPL-3.0.
- **Performance tuning inspired by CachyOS.** Scheduler, sysctl and I/O settings follow CachyOS's published work, and the optional anti-cheat mode uses CachyOS's EAC kernel and certificate.
- Built on Arch Linux, KDE Plasma, Wine/Proton, DXVK, Sober, and many other open-source projects.

## Recovery

If an update ever breaks the DelayOS desktop, pick **Plasma (stock, recovery)** in the session menu on the login screen. It starts plain KDE Plasma with its own empty config (`~/.config/delay-stock`), so you can fix things from a working desktop. A text-mode fallback is also available with `Ctrl+Alt+F3`.
## License

GPL-3.0