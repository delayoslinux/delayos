# Installation images and app support

The [December 24 beta](https://github.com/delayoslinux/delayos/releases/tag/v2026.12.24-beta) includes the same packages on both images. Global starts in English. Korean defaults to Hangul input and the Seoul time zone. Both installers let you choose a language.

Since December 9, 2026, the USB installer has used a single package selection. The [Windows setup assistant](windows-setup.md) still offers Full and Minimal for automatic installation. On first sign-in, choose the Windows, Android, Linux and Mac app options you want in **App Support**. Reopen **App Support** from Start to change these settings.

- Offline installation includes Steam, Wine, Proton and [recovery](recovery.md).
- Downloading a browser, Store apps or an Android image for Waydroid requires a network connection.
- The [low-memory session](hw-tier.md) is independent of the installer edition.

## Older installations with Full and Lite editions

The rest of this page describes installations made with the earlier installer, before December 9. The size and memory figures apply to the builds named in the table.

| | Full (default) | Lite |
|---|---|---|
| For | most PCs: everything ready, offline | older or small PCs, small disks, people who want only the basics |
| Installed size | 4.7 GB (measured, fresh install of 2026.12.06.1 Global; 5.0 GB Korean) | not measured for 2026.12.06.1 |
| Memory in use after login | about 1.4 GB (6 GB VM, 2026.12.06.1 Korean, Welcome window open) | not measured for 2026.12.06.1 |
| Windows apps | yes (Wine) | yes (Wine) |
| Windows games | yes (Proton) | add Proton in one click from the Store |
| Steam | yes | from the Store |
| Android apps | one click on first use (round 18) | one click on first use |
| Apps from other Linux systems (.deb/.rpm) | one click when you open one (round 18) | one click when you open one |
| Look | the hardware tier's look | the "potato" look (light) |

A Lite installation can become Full later, from the Store (see below).

## Full

Everything:

- Windows apps and games through the Delay Engine (Wine + Proton), and Steam.
- Android apps (Waydroid) and apps from other Linux systems (double-click a `.deb` or `.rpm` file). Since round 18
  both are installed with one click the first time they are used, as in Lite: each downloads a whole system
  image before the first app runs, so it needs the internet then anyway, and the ISO and the installed system
  are about 160 MB smaller ([diet](diet.md)).
- The NVIDIA driver on a PC with an NVIDIA GPU (Turing / GTX 16xx / RTX 20xx or newer; removed offline on every other PC).
- The fallback kernel `linux-lts` (GRUB advanced options) comes from the network: during the installation, or, when the PC was installed offline, automatically at the first start with a network (`delay-online-setup`, round 18).
- No web browser: a preinstalled one is already old after the first update, and people want different ones. The first-start wizard installs the one you pick (Chrome, Firefox, Edge, Brave, Opera or Vivaldi) in one click; the Store has them all any time.
- The Store, and all the KDE extras (text editor Kate, document viewer Okular, KDE Connect, disk usage, weather, clock, character map).

## Lite

The desktop and what you need every day:

- The core DelayOS apps: Files, Settings, Store, Task Manager, Notepad, Calculator, Terminal, Capture.
- Okular (PDF viewer) and VLC (video playback). The browser comes from the first-start wizard or the Store, as in Full.
- Drivers, including the NVIDIA driver when the PC has an NVIDIA GPU.
- Input methods.
- The Delay Engine on Wine (wine-staging, wine-mono, wine-gecko): Windows apps work; add Proton for games from the Store.
- Game mode, all DelayOS settings, the Start menu with All apps.

Never removed in Lite: search, notifications, the Store and updates, Bluetooth, printing, network, sound, screen lock, sleep, multiple monitors, the Delay Engine, input methods, game mode.

### What Lite removes

Lite copies the same system as Full and then removes these packages, offline, with `pacman -Rns` (so their unused dependencies go too):

| Removed | Why |
|---|---|
| `proton-delayos`, `umu-launcher`, `protonup-qt` | Proton is for games; Wine is enough for Windows apps. One click brings Proton back. |
| `steam` | Games; one click in the Store. |
| `vkd3d`, `lib32-vkd3d` | Direct3D 12 for Wine, needed mainly by games. |
| `waydroid` (+ its helper and script, `python-pyclip`, `lxc`) | Android apps need a whole Android system in the background. |
| `distrobox`, `podman`, `fuse-overlayfs` | "Linux app support" for .deb/.rpm files; installed in one click when you open one. |
| `kate`, `kdeconnect`, `filelight`, `kweather`, `kclock`, `kcharselect` | KDE extras; Notepad covers the basics. All in the Store. (Okular stays: with no browser in the image it is the PDF viewer.) |
| `linux-delayos-v4l2loopback` | Virtual camera (screen as webcam), only needed with OBS. |
| `ttf-carlito`, `ttf-caladea` | Office metric fonts, only needed for office documents. |

### Light defaults

Lite also starts light:

- The "potato" look of the hardware tier: no blur, no animations, opaque surfaces, no pre-started app interpreter and no pre-built popups, and background timers wait until the PC is idle.
- A smaller zram cap: 8 GB instead of 16 GB.

To use another look anyway, set `TIER=...` in `/etc/delay/hwtier.conf` (see [hw-tier.md](hw-tier.md)).

## Proton in Lite

In Lite the Delay Engine runs Windows programs with Wine, without errors. For games, install Proton in one click:

- in the Store (the games page and the Steam pages; game and Steam entries say "Proton recommended" in Lite), or
- in Settings > App compatibility: "Install Proton (for games)".

This installs `proton-delayos`; on a CPU without x86-64-v3 it installs `umu-launcher`, which downloads GE-Proton the first time it is used. After that, Proton is the default again, as in Full.

## Switching from Lite to Full

The Store home shows "Install everything (switch to Full)" in Lite. One click (internet needed) installs what Lite removed and the packages of the install medium. After a restart the light defaults go back to what the hardware tier chooses.

## .deb and .rpm files

- Full: double-click the file -> "Install this Linux app?" and a progress bar.
- Lite: double-click the file -> "This needs 'Linux app support' — Install (one click)", then the app installs.

Technical note: "Linux app support" is Distrobox with Podman (and fuse-overlayfs); the app runs in a container of the Linux system it was made for.

## PCs installed as "Minimal" before

Older installers offered Full and Minimal. A PC installed as Minimal counts as Lite: the Store shows the same "Install everything (switch to Full)" button. The Store button runs `delay-sys-helper edition-full`.

Not to be confused with the low-memory session: a separate sway login session for PCs with very little memory (its login entry was once called "DelayOS Lite"). It has nothing to do with the Lite edition.
