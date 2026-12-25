<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/banner-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/banner-light.png">
    <img alt="DelayOS: an Arch-based gaming desktop" src="docs/assets/banner-dark.png" width="100%">
  </picture>
</p>

**English** | **[한국어](README.ko.md)**

# DelayOS: an Arch-based gaming desktop

DelayOS is a gaming-focused distribution built on Arch Linux and KDE Plasma 6 (Wayland). It ships a bottom taskbar (or an optional top bar and dock), English by default with a full Korean setup one boot-menu entry away, its own apps (Notepad, Calculator, Task Manager, Snip, Files, Settings, Store, ...), and the `linux-delayos` kernel (kernel.org Linux 7.4 with BORE and other patches).

> Status: **beta**. Features that could not be verified on real hardware (for example Fortnite through EAC Linux v2) are marked as such in the docs.

## Linux 7.4 gaming beta

The general and anti-cheat kernel recipes in this tree target `7.4.0-1`.

- Both images include Steam, Wine, Proton, GameMode, Gamescope and MangoHud. Wine and Proton can run supported Windows games.
- Release builds check the recovery environment, offline packages and the gaming runtime and enforce a maximum of 2,000,000,000 bytes per ISO. See [testing progress](PROGRESS.md) for outstanding checks.
- The [Korean and global 7.4 images](PROGRESS.md) each fit in 1,995,243,520 bytes. Both include offline gaming packages and a separate graphical recovery environment with a text fallback. The normal kernel is 7.4. The optional offline anti-cheat cache is still 7.3.9. See the [compact media guide](tools/compact/README.md).

## Download (no build needed)

**[2026.12.24 beta release notes](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.24-beta)** · [Website](https://delayos.org/) · [Discord](https://discord.gg/pzfYzCfx6d)

Each image is 1,995,243,520 bytes. Both include Linux 7.4 and [offline recovery](docs/en/recovery.md). Back up your data before installing.

| ISO | Starts in | SHA-256 |
|---|---|---|
| [delayos-2026.12.24-global-7.4-gaming-x86_64.iso](https://github.com/delayoslinux/delayos/releases/download/v2026.12.24-beta/delayos-2026.12.24-global-7.4-gaming-x86_64.iso) | English (Korean and 18 partly translated languages follow the system language) | [`aab17d63f90baf4f0f20c9aa333f053f264efc36dd6e0bd157e147020f6eb791`](https://github.com/delayoslinux/delayos/releases/download/v2026.12.24-beta/delayos-2026.12.24-global-7.4-gaming-x86_64.iso.sha256) |
| [delayos-2026.12.24-ko-7.4-gaming-x86_64.iso](https://github.com/delayoslinux/delayos/releases/download/v2026.12.24-beta/delayos-2026.12.24-ko-7.4-gaming-x86_64.iso) | Korean (Hangul input, Korean fonts, Asia/Seoul) | [`fd4f7e01741c40e510e56a0213ac3c982deef408473aea91dd674d79b0464778`](https://github.com/delayoslinux/delayos/releases/download/v2026.12.24-beta/delayos-2026.12.24-ko-7.4-gaming-x86_64.iso.sha256) |

1. Download the ISO and its matching SHA-256 file. Run `sha256sum -c delayos-*.iso.sha256` or compare the output of `Get-FileHash` on Windows with the digest above.
2. Write it to a USB stick with Rufus (ISO or DD mode), balenaEtcher, or `dd`.
3. Boot the USB and choose **Try it first** or **Install DelayOS**. If the screen breaks up on UEFI, restart from USB, press **F4** and select **Start DelayOS (safe graphics)**.
4. The installation takes about 7.5 minutes in our test VM and works without a network. At the first sign-in, the "App support" window asks which of Windows, Android, Linux and Mac apps this PC runs. The web browser and other apps install from Delay Store.

What needs a network: the web browser, the NVIDIA driver (`delay-gpu-setup` installs it from `[delayos]` on PCs with an NVIDIA GPU, during the installation or at the first start with a network), Android app support (about 1 GB download), and Store apps such as LibreOffice and GIMP.

**One edition** (since 2026.12.09): Windows apps and games (Wine + Proton), Steam, Linux app support (Distrobox + Podman), the Store and the KDE extras are installed together. At the first sign-in, the "App support" window removes the supports that are not chosen (Windows, Android, Linux, Mac apps) and takes them out of the Store and Start too; "App support" in Start changes it at any time. Measured after a fresh install of 2026.12.06.1: 4.7 GB on disk (Global; 5.0 GB Korean), 1168 packages.

Details: [docs/en/install-edition.md](docs/en/install-edition.md).

**Coming from Windows?** Step-by-step guide with the boot-menu keys, Rufus settings and Secure Boot: [How to install DelayOS](https://delayos.org/install/).

## Requirements

- A 64-bit x86 PC. The default kernel and Proton build run on every x86-64 CPU; faster kernel builds exist for x86-64-v3, x86-64-v4, Zen 4 and Zen 5 (see Kernels).
- Both editions completed offline UEFI installation in QEMU. The global image also reached the live installer in legacy BIOS safe graphics mode. The Korean live image booted under Secure Boot with the project certificate enrolled.
- [Hardware tiers](docs/en/hw-tier.md) are selected at boot. We tested desktop installation with 4,200 MiB of memory and an empty 80 GiB disk. These are test conditions, not minimum requirements.
- These are VM results. Checks on real hardware (suspend and resume, real GPUs, laptops) are still pending.

## Kernel recipes in this tree

| Package | For | Version |
|---|---|---|
| `linux-delayos` | every x86-64 CPU (installed by default) | 7.4.0-1 |
| `linux-delayos-v3`, `-v4`, `-znver4`, `-znver5` | the same kernel compiled for that CPU level; `delay-cpu-opt kernel install` picks the one for the PC | 7.4.0-1 |
| `linux-delayos-eac` | anti-cheat mode (Easy Anti-Cheat Linux v2): signed with the DelayOS key, boots only with Secure Boot, kernel lockdown on | 7.4.0-1 |
| `linux-lts` | fallback in the boot menu | Arch |

`linux-delayos` is kernel.org Linux 7.4 with the BORE scheduler, BBRv3, Clang full LTO, -O3, 1000 Hz, full preemption and sched-ext. The NVIDIA, xpadneo and v4l2loopback modules are built with each kernel, so no DKMS and no compiler are needed on the PC. Anti-cheat mode: `delay-eac setup`, then the boot entry "DelayOS (Anti-Cheat Mode)". The DelayOS key is waiting for Epic's approval, so EAC games do not start yet ([docs/en/eac-linux-v2.md](docs/en/eac-linux-v2.md)).

## Proton

The December 24 image ships `proton-delayos 1:11.0.3-1`. The measurements below refer to the earlier build.

`proton-delayos` 11.0.20261015-2 is our build of Valve's Proton source (tag proton-11.0-3) with `-O3`, for every 64-bit CPU. Measured in a VM against our first `-O2` build (median of 10 rounds, lower is better): strings −13.2 %, heap −6.6 %, WaitForMultipleObjects −3.3 %, C runtime −1.5 %; process start, registry, GDI, .NET and D3D11 frames within ±2 % (noise). The VM has no GPU, so these are CPU-side numbers, not frame rates. ntsync is the default; a Zen 5 build and LTO for the D3D layers were measured and not shipped. Method, full table and reasons: [docs/en/gaming-performance.md](docs/en/gaming-performance.md#2-proton).

## Build

**Windows (builds in WSL2; no window opens):**
```powershell
powershell -ExecutionPolicy Bypass -File .\build-windows.ps1 -Unsigned
```
**Arch Linux:**
```bash
sudo ./build.sh --unsigned
```
These commands produce an unsigned test image in `out/`. Release builds also require [Secure Boot signing](docs/en/secure-boot.md) and a [separate compression step](tools/compact/README.md).

## Secure Boot

If Secure Boot is enabled and the PC does not yet trust the DelayOS certificate, you may see a blue key management screen. Verify the ISO checksum and the [certificate fingerprint](docs/en/secure-boot.md) before enrolling a key.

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
| Android apps | Waydroid-based Android apps with a game-key overlay; apps from F-Droid or .apk files (installed on first use, about 1 GB) |
| App store | Delay Store: Flathub, the `[delayos]` repository and the makers' official installers |
| System info | `delayfetch` (fastfetch with the DelayOS logo) |
| Low-end PCs | Lightweight session and automatic zram when RAM is small |
| Anti-cheat (EAC Linux v2) | `delay-eac setup`: boot entry with DelayOS's own signed EAC kernel (the DelayOS key is waiting for Epic's approval; not yet verified on real hardware); `delay-eac launcher`: installs the Epic Games Launcher (Preview) ([docs/en/eac-linux-v2.md](docs/en/eac-linux-v2.md)) |
| Installer | Calamares (install next to Windows, LUKS2 encryption) |
| No telemetry | KDE user feedback disabled |

## Performance

- **Kernel:** see [Kernel recipes](#kernel-recipes-in-this-tree). Patch list and sources: [docs/en/packaging.md](docs/en/packaging.md).
- **Scheduler:** sched-ext `scx_lavd`, ananicy-cpp (DelayOS's own rules), irqbalance, GameMode.
- **Memory:** zram (zstd), MGLRU, maximum `vm.max_map_count`.
- **I/O:** BFQ for HDDs, mq-deadline for SATA SSDs, kyber for NVMe (picked automatically).
- **GPU:** larger shader cache, ntsync, fullscreen compositor bypass.
- **Network:** BBRv3 with fq.
- **Boot:** automatic boot menu choice, unneeded wait services removed.
- **Own package repository:** the kernel, the DelayOS shell, apps and settings (`delayos-*` packages) and Proton are published in the `[delayos]` repository, so `pacman -Syu` keeps an installed system up to date. For x86-64-v3/v4 and Zen 4/5 CPUs the kernel is published per level (`delay-cpu-opt`); rebuilds of other core packages for those levels are not published yet. Details: [docs/en/packaging.md](docs/en/packaging.md), [docs/en/gaming-performance.md](docs/en/gaming-performance.md).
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
profile-net/          optional network installer settings
recovery/             separate offline recovery environment
windows-setup/        Windows setup assistant and tests
profile/              archiso profile
  packages.x86_64     official-repo packages (live image)
  packages-medium.x86_64  packages kept off the image, carried in /delayos/pkgs on the USB and installed at install time
  airootfs/           system configuration, shell widgets, apps, themes
```

## Languages

The documentation is in [docs/en](docs/en/README.md) (English) and [docs/ko](docs/ko/README.md) (Korean). The Global ISO starts in English and the Korean ISO in Korean, the installer offers both languages, and the apps follow the system language ([docs/en/i18n.md](docs/en/i18n.md)).

## Credits / Inspiration

- **The DelayOS desktop (taskbar, apps, themes, wallpapers) was written from scratch for this project.** All code here is open under GPL-3.0.
- **Performance tuning.** Every scheduler, sysctl and I/O setting was measured and kept, changed or dropped ([docs/optimization-audit-round18.md](docs/optimization-audit-round18.md)). The kernels, including the anti-cheat kernel, are DelayOS's own builds signed with DelayOS keys.
- Built on Arch Linux, KDE Plasma, Wine/Proton, DXVK, Sober, and many other open-source projects.

## Recovery

The [offline recovery environment](docs/en/recovery.md) in the December 24 beta can repair startup, check system files and restore snapshots without the installation USB. Press **F8** in recovery for the text menu.

If an update ever breaks the DelayOS desktop, pick **Plasma (stock, recovery)** in the session menu on the login screen. It starts plain KDE Plasma with its own empty config (`~/.config/delay-stock`), so you can fix things from a working desktop. A text-mode fallback is also available with `Ctrl+Alt+F3`.

## License

The DelayOS source is licensed under [GPL-3.0](LICENSE). Bundled packages retain their respective licenses.
