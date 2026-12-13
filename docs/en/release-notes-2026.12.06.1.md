# DelayOS 2026.12.06.1

Released 2026-12-07. Built from commit `ffb0b60` (branch main). The previous public build was 2026.12.06.

## Downloads

| ISO | Size | SHA-256 |
|---|---|---|
| [delayos-2026.12.06.1-global-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.06.1/delayos-2026.12.06.1-global-x86_64.iso/download) | 2,826,764,288 bytes | `3d64eb8329635393d952bd52bf45cce4cc94aee1101c381a4a75cf3d8f1eacce` |
| [delayos-2026.12.06.1-ko-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.06.1/delayos-2026.12.06.1-ko-x86_64.iso/download) | 2,826,764,288 bytes | `ecb5305f9256870785394dc74669ebf0279709e60f82f5504abf5996965ea1bd` |

Download page: <https://delayos.org/download/>. All files: <https://sourceforge.net/projects/delayos/files/2026.12.06.1/>. The ISOs are not attached to the GitHub release (2 GB file limit).

Verify: `sha256sum -c delayos-2026.12.06.1-global-x86_64.iso.sha256` (Windows: `Get-FileHash`).

## Changes since 2026.12.06

Smaller ISO
- 2.8 GB instead of 4.3 GB. NVIDIA, xpadneo and v4l2loopback modules are built with the kernel, so the image carries no DKMS, kernel headers, compilers or NVIDIA driver; `delay-gpu-setup` installs the NVIDIA driver from `[delayos]` on NVIDIA PCs.
- About 700 MB fewer files and 270 MB fewer packages in the image; Android app support and Linux app support install on first use; `mangohud` without the plotting dependencies (about 139 MB).

Proton and gaming
- `proton-delayos` 11.0.20261015-2: built with `-O3` for every 64-bit CPU. Against our first `-O2` build, in a VM: strings −13.2 %, heap −6.6 %, WaitForMultipleObjects −3.3 %. The package is 113 MiB smaller.
- ntsync stays the default after an ntsync/fsync comparison. A Zen 5 build and LTO for the D3D layers were measured and not shipped. Numbers: [gaming-performance.md](gaming-performance.md).
- Game unit CPU weight 400, notifications held back while playing, the game is marked for systemd-oomd as preferred to keep.

Kernel and anti-cheat
- `linux-delayos` 7.3.7-4 with a 1 ms minimum slice; builds for x86-64-v3, v4, Zen 4 and Zen 5 in their own repositories.
- Anti-cheat mode uses only DelayOS's own signed kernel `linux-delayos-eac` 7.3.7-2. The mode that used a kernel signed by another project is gone.
- The boot entry of anti-cheat mode follows the system language. No error loop when the key-enrollment prompt is missed.

System tuning
- Every tuning setting was measured and kept, changed or dropped: [optimization-audit-round18.md](../optimization-audit-round18.md). NVMe power states, SATA link power and PCIe ASPM follow the power source.

Desktop and apps
- Apps remember their window size and maximised state across restarts.
- Settings: pages fit a narrow window; names appear in the UI language; search finds the animation setting; About shows the release version; the Tools page no longer lists bpftune.
- Android: apps from F-Droid, the real download size is shown, the Android system follows the session language.
- Update notifications are off by default. Nothing installs by itself.
- File dialogs are the KDE dialogs. No web browser is preinstalled: the Welcome app installs the one you pick.

## Tested

In VMware VMs (UEFI, Secure Boot on):
- Global and Korean: fresh install in about 7.5 minutes, 0 failed units; online and offline installs.
- Boot to the login screen: 3.1 s median (6 GB VM).
- Tiers: 2 GB + HDD ("potato", boot 3.9 s), 6 GB + HDD and 8 GB + SSD ("low", boot 4.5 s).
- Anti-cheat kernel booted with Secure Boot on: lockdown on, taint 0, 0 failed units.
- Korean ISO: Hangul input, Korean UI in Settings and the apps looked at.
- Settings and Store fit a 1280×720 screen at 100 %.

## Known issues

- Suspend and resume were only tried in a VM, where the wake-up could not be tested. They need a check on real hardware.
- After a restart of the PC, windows come back with their size but not at their position (Wayland apps cannot set their position; KWin does not store it across logins).
- The protection of a running game from systemd-oomd is a preference, not a guarantee.
- Easy Anti-Cheat games do not start yet: the DelayOS key is waiting for Epic's approval.
- Legacy BIOS boot and the Lite edition were not retested for this release.
- Not yet checked on real hardware: real GPUs (NVIDIA driver install, frame rates), laptops (battery, lid, brightness), Wi-Fi and Bluetooth devices, TPM and IOMMU for anti-cheat mode.
- Packages rebuilt per CPU level other than the kernel are not published yet.
