# DelayOS 2026.12.07

Released 2026-12-08. Built from commit `47fbd47` (branch main). The previous public build was [2026.12.06.1](release-notes-2026.12.06.1.md).

## Downloads

| ISO | Size | SHA-256 |
|---|---|---|
| [delayos-2026.12.07-global-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.07/delayos-2026.12.07-global-x86_64.iso/download) | 2,826,960,896 bytes | `29a816cb2c40ed23abf8df18a26cd1c86ae86d72746b1531fd33064ea0c5df49` |
| [delayos-2026.12.07-ko-x86_64.iso](https://sourceforge.net/projects/delayos/files/2026.12.07/delayos-2026.12.07-ko-x86_64.iso/download) | 2,826,960,896 bytes | `0f63fd25c0b263cc8d4c51c2687efd6e04103d2759a86eb476c841355cb2d5b4` |

Download page: <https://delayos.org/download/>. All files: <https://sourceforge.net/projects/delayos/files/2026.12.07/>. The ISOs are not attached to the GitHub release (2 GB file limit).

Verify: `sha256sum -c delayos-2026.12.07-global-x86_64.iso.sha256` (Windows: `Get-FileHash`).

## Changes since 2026.12.06.1

Fixes from the first real PC (Ryzen 9 9950X3D, RTX 5080, next to Windows)
- Task Manager: the uptime no longer turns negative when network time corrects a clock that Windows keeps in local time.
- Task Manager: no wrong "max speed" on AMD CPUs (6.00 GHz was shown for a 5.7 GHz CPU); GPUs without a working driver are left out until the driver is installed.
- Startup apps list only what really starts at login: no Baloo with indexing off, no backup scheduler without backups, no VM guest tools on a real PC.
- The global-menu helper no longer starts for new users (the DelayOS taskbar has no global menu).

Live medium
- No boot menu: DelayOS starts after one second. Esc or F4 in that second, or Shift held from the start, shows the menu (BIOS: any key) with safe graphics, the other language, the hard disk and the firmware settings.
- Pressing Esc more than once stays in the menu instead of landing at the `grub>` command line.

Desktop without a GPU driver
- An NVIDIA card on the open nouveau driver (the live session, or before the NVIDIA driver is installed) is checked with Mesa: when the CPU would draw the desktop, DelayOS knows it.
- PCs with 16 or more CPU threads and 8 GB of RAM keep the full look (blur, rounded corners, animations) when the CPU draws; weaker PCs get the light profile. Costs measured: [hw-tier.md](hw-tier.md).
- With the full look drawn by the CPU, the renderer uses 12 threads and the taskbar draws without OpenGL: the start menu costs a third less CPU.

Alt+Tab
- The switcher appears at once: KWin's 90 ms wait is off, and DelayOS's own layout (same look as Thumbnail Grid) is built once instead of at every Alt+Tab. Key press to switcher on screen: 148–154 ms before, 9–12 ms now (VM with 3D, 60 Hz); 174 ms to about 32 ms when the CPU draws. Numbers: [latency.md](latency.md).

DelayStrap
- DelayStrap (the Roblox launcher) is no longer preinstalled. Install it from the Delay Store (search "DelayStrap"); Remove on the same page takes it away again. Without it, the Store's Roblox entry installs and starts Sober directly.
- A PC installed from 2026.12.06.1 loses DelayStrap with this update; installing it again from the Store keeps its settings. Details: [delaystrap.md](delaystrap.md).

Speed (Round 19)
- Delay Store: no 60 ms hitch at each block while scrolling. Files: typing in the filter of a 3,000-file folder 21 → 11 ms. Task Manager: first rows 11.6 → 5.7 ms. Capture tool: release to editor 47 → 34 ms. Login tasks and the game-mode status start fewer processes. Tables: [latency.md](latency.md).

Fixes from the full test
- Win+R opens Run (it started a screen recording).
- Settings › Updates: "Check for updates" works on a fresh install; the status text follows the current language.
- Changing the display language: Korean typing works at the next sign-in without a restart, the desktops are named in the new language, "Check system files" reports no false damage, and the boot menu (with its snapshot submenu and recovery entry) changes with it, without GRUB's "ko.gmo not found" message.
- Recovery environment: the menu uses the language of the installed system (it was always Korean), and every English line fits the screen.
- Settings › Storage: the "Cleaned up" message appears again.
- Delay Store: a removal is no longer counted as "1 installing".
- Game mode (Win+G): every switch shows its banner, also when pressed again within seconds.

## Tested

The full test: every feature was tried on the release ISOs in VMware VMs (legacy BIOS, UEFI with Secure Boot, Korean ISO), failures were fixed and the ISOs built again until everything passed. The table with every item is in [test-2026.12.07.md](test-2026.12.07.md). In short:
- Install: BIOS and UEFI with Secure Boot, whole disk and next to another system; boot menu and recovery environment.
- Session: first login, lock, sign out, restart, shut down.
- Every default app and all 25 Settings pages, the Store (pacman and Flathub install, open, remove), shortcuts, clipboard, notifications, search.
- Languages: the Korean ISO, Korean typing, switching the display language both ways.
- Games: Steam's first start, Proton console and .NET programs, DelayStrap from the Store and its Sober install, anti-cheat mode with the signed kernel, a virtual controller.
- Not testable in a VM and so not claimed: Wi-Fi, Bluetooth, a real controller, a real wake-up from suspend, displays over 60 Hz, Direct3D/Vulkan games, TPM and IOMMU.

## Known issues

- Suspend and resume were only tried in a VM, where the wake-up could not be tested. They need a check on real hardware.
- After a restart of the PC, windows come back with their size but not at their position (Wayland apps cannot set their position; KWin does not store it across logins).
- The protection of a running game from systemd-oomd is a preference, not a guarantee.
- Easy Anti-Cheat games do not start yet: the DelayOS key is waiting for Epic's approval.
- The full look drawn by the CPU costs about three CPU cores while a window moves (33–50 frames per second in the test VM). `delay.render=software` on the kernel command line forces the light profile.
- DelayStrap asks once more before it installs Sober (two clicks, then it installs and starts by itself); installing DelayStrap itself from the Store asks for the password like every repository package. The Lite edition was not retested for this release.
- Not yet checked on real hardware: the NVIDIA driver install and frame rates, laptops (battery, lid, brightness), Wi-Fi and Bluetooth devices, TPM and IOMMU for anti-cheat mode, displays faster than 60 Hz.
- Packages rebuilt per CPU level other than the kernel are not published yet.
