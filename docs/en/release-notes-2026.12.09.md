# DelayOS 2026.12.09

Released 2026-12-09. Built from commit `81e71fa` (main branch). The previous public build is [2026.12.07](release-notes-2026.12.07.md).

## Download

| ISO | Size | SHA-256 |
|---|---|---|
| [delayos-2026.12.09-global-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.09/delayos-2026.12.09-global-x86_64.iso/download) | 2,860,777,472 bytes | `f677a56f75d0a7240d02789d34a14e52f3c07d1e1c22088290f0e7ab805f9816` |
| [delayos-2026.12.09-ko-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.09/delayos-2026.12.09-ko-x86_64.iso/download) | 2,860,777,472 bytes | `7c12a5ea112beedbf9bcce85587964b66e168f1c293eb44ede3da7cf360e1ea4` |

Download page: <https://delayos.org/download/>. All files: <https://sourceforge.net/projects/delayos/files/2026.12.09/>. The ISOs are not attached to the GitHub release (2 GB per-file limit).

Check: `sha256sum -c delayos-2026.12.09-global-x86_64.iso.sha256` (Windows: `Get-FileHash`).

## Changes since 2026.12.07

One edition, app support you choose
- The installer no longer asks for an edition (Full/Lite). Its steps are Region, Drive, User, Install.
- At the first sign-in after the installation, the "App support" window asks which kinds of apps this PC runs: Windows apps, Android apps, Linux apps (for Debian, Ubuntu, Fedora; .deb and .rpm files), Mac apps. Several can be chosen. What is chosen is installed; what is not is removed from the system, which stays lighter. No apps are pushed.
- An app support that was left out also leaves Delay Store's sections and the Start menu. "App support" in the Start menu changes the choice at any time; installing a support from Settings › App compatibility or the Store brings it back too.
- Linux app support (Distrobox + Podman, about 100 MB) is installed with the system.

Desktop and Start
- The desktop shows This PC with the Recycle Bin below it. There is no Delay Store icon (it is on the taskbar and in Start). An update removes only the Store icon DelayOS made.
- The user name at the bottom of Start opens Settings › Accounts.
- The "DelayOS Tips" window and Kate are gone. Kate can be installed from Delay Store.

Updates
- DelayOS no longer looks for updates by itself: only the "Check for updates" buttons in Settings › Updates and in the Store's Library do. Installing always needs a click as before.

Apps
- Task Manager: the network column sorts, and shows each process's real network use (TCP).
- File Explorer: on the Home page, quick access, recent items and drives select with one click and open with a double click (as inside folders).
- The leave screen has no countdown: shut down, restart and sign out wait for a click.
- Settings: sound, network, power, notification, clock, region, multi-display and the last mouse options are changed inside DelayOS Settings instead of KDE windows; the KDE windows that remain use the DelayOS Settings colours.
- Delay Store: every section says in one line what it is for; Arch packages are labelled "Arch Linux repository"; [delayos] packages such as DelayStrap install in the live session and after an offline installation.
- Terminal: fastfetch speaks the UI language. The install window is no longer called "python3" on the taskbar.

## Tested

Each item of LiuBang's feedback was checked in VMware VMs (first in a live session with the changed files, then by installing this ISO). Four problems found on the way were fixed: a left-out app support stayed in Start's pinned apps, on the Store's home page and in the recommended bundle, and did not come back when installed elsewhere. Every DelayOS app opens and all 221 QML files load. The full test table of 2026.12.07: [test-2026.12.07.md](test-2026.12.07.md).

## Known issues

- Suspend and resume were only tried in a VM. They need a check on real hardware.
- Easy Anti-Cheat games do not start yet: the DelayOS key is waiting for Epic's approval.
- Not yet checked on real hardware: the NVIDIA driver install and frame rates, laptops (battery, lid, brightness), Wi-Fi and Bluetooth devices, TPM and IOMMU for anti-cheat mode, displays faster than 60 Hz.
- Removing Windows app support keeps Steam's Proton (for Steam games), so .exe files can still open with Proton.
