# Bug hunt, area A: install, boot, recovery, update, Windows-side installer

ISO under test: `delayos-2026.12.01-x86_64.iso` (public). VMs: headless VMware Workstation under `BrookOS-vm\test\a-*`
(4 vCPU, 6 GB, SATA SSD 70/80 GB): `a-uefi` (UEFI), `a-luks` (UEFI, LUKS2 + swap file), `a-bios` (BIOS, ext4, Minimal,
offline). Driven over VNC and the root HTTP agent (`tools/vm`). Static tools ran inside the live ISO: shellcheck
(`-S warning`), pyflakes 4.1, qmllint (Qt 6). Fixes were tested by copying the changed files into the VMs; the
recovery environment of the ISO keeps its own copies of the tools, so fixes inside it were tested by copying the
installed system's newer file into the running recovery environment (RAM).

Status: PASS, FIXED (bug found, fixed, retested), NOTE (works, remark below), N/T (not tested, reason given).

## Matrix

| ID | Area | Test | Status | Result / notes |
|---|---|---|---|---|
| S1 | static | shellcheck of all area-A shell scripts | PASS | only SC2034/SC2154/SC2053 noise |
| S2 | static | pyflakes: delay-autoinstall, delay-winsetup, Calamares modules, autoinstall UI | PASS | |
| S3 | static | qmllint: Calamares branding QML, autoinstall.qml | PASS | |
| S4 | static | review of postinstall/firstboot/deploy/snapshot/recovery/grub.d/edition/medium/autoinstall/Preparer.cs | FIXED | bugs A1, A3, A9 found by reading |
| C1 | Calamares | Full, erase, btrfs, UEFI, defaults | PASS | 232 s, recovery partition 2 GiB, @factory, 0 failed units, boot 6.4 s |
| C2 | Calamares | first boot: journal -p warning, units, fstab, efibootmgr | PASS | only VM noise (vmwgfx, smbus, CORB) |
| C3 | Calamares | LUKS2 erase + swap file, passphrase with symbols and a space | FIXED | installs and boots; 8.5 s key stretching per boot (A7) |
| C4 | Calamares | ext4 root | NOTE | no snapshots/recovery as designed; 370 MB unusable recovery image copied (A8) |
| C5 | Calamares | Minimal edition, offline | PASS | 136 s, 1096 packages, MODE=minimal; ext4 uses 9.8 GB (UI says 6.5 GB, a btrfs+zstd number) |
| C6 | Calamares | BIOS (legacy) install, MBR | PASS | boots, GRUB on MBR |
| C7 | Calamares | 60-character full name; LUKS passphrase `Lk$9 !@#%x\y'z` | PASS | login name derived (`testuwavlfna`), passphrase works in GRUB, initramfs and recovery |
| C8 | Calamares | kill Calamares during unsquashfs, start again | FIXED | second start offered only manual partitioning (A10) |
| C9 | Calamares | network cut (default route removed) during install | PASS | offline install completes, nothing queued |
| C10 | Calamares | "파티션 바꾸기" over an existing DelayOS with a recovery partition, 60-char full name | PASS | 154 s, existing DELAYOS-RE reused (environment reinstalled), boots; status as non-root claimed the entry missing (A14) |
| G1 | GRUB | Korean menu, 고급 옵션, safe mode entry | PASS | safe mode boots with nomodeset |
| G2 | GRUB | 3 DelayOS boots hard-reset before 90 s -> recovery | PASS | (with the A1 fix) |
| G3 | GRUB | another OS chosen from the menu 3 times | FIXED | opened "자동 복구" (A1) |
| G4 | GRUB | snapshot submenu boot (overlay) | FIXED | boots; titles showed `&lt;` (A2) |
| R1 | recovery | delay-recovery-ctl status/reboot/boot-ok | FIXED | boot-ok after 90 s works; menuEntry always true (A9) |
| R2 | recovery | startup repair (UEFI, LUKS); stale kernel image in /boot | FIXED | repair kept a kernel image without modules (A4) |
| R3 | recovery | system file check/repair in the recovery environment | PASS | found exactly the 3 changed files, reinstalled, 37 s check |
| R4 | recovery | rollback (running system) + reboot | PASS | 0.1 s, marker files right, @old removed at boot |
| R5 | recovery | reset keep (menu) | PASS | apps gone, home/Wi-Fi/account kept |
| R6 | recovery | reset wipe (menu), invalid then valid account name | FIXED | old Wi-Fi passwords were carried over (A3) |
| R7 | recovery | firmware entry "DelayOS Recovery", command prompt, continue, power off | PASS | |
| D1 | delay-deploy | dry-run of every subcommand, bad arguments, protected targets | PASS | ESP/mounted/whole disk refused |
| U1 | update | `pacman -Syu` after an offline install | PASS | nothing to do (repos set up) |
| U2 | update | dead mirror | PASS | clean error, no lock left |
| U3 | update | hard reset during pacman post-transaction hooks | FIXED | stale db.lck blocked every later update (A5) |
| E1 | edition | Minimal -> `delay-edition restore` | PASS | 171 s, 158 packages, Flatpak fallback Chrome + Bottles installed, edition=full |
| S5 | snapshot | create with `<a&b> "q" 'x'` description | FIXED | broken info.xml (A6) |
| F1 | autoinstall | finalize after power loss between DELAYSETUP delete and grow | FIXED | A11; tested with a mocked partition table (20 -> 25 GiB, already-grown case, old conf), not on a real disk |
| W1 | 설치 도우미 | unit tests | PASS | 113 checks, 15 tests |
| W2 | 설치 도우미 | interrupted preparation (app killed / power loss), then next start | FIXED (code) | A13 found by reading Preparer/MainWindow; Release build 0 warnings, tests 113/113, demo pages render; not run on Windows |
| W3 | 설치 도우미 | 다른 드라이브, USB boot, low disk, BitLocker, Fast Startup on a Windows VM | N/T | see "Not verified" |

## Bugs

| # | Severity | Bug | Fix | Commit |
|---|---|---|---|---|
| A1 | high | GRUB counted every start of GRUB as a DelayOS start: choosing Windows from the menu three times opened "자동 복구" | DelayOS entries count themselves (`delay_boot_try`, also in the submenu) | ce6ca14 |
| A2 | low | snapshot titles in GRUB showed XML entities | unescaped in delay-grub-ko | 168b3c8 |
| A3 | medium (privacy) | "모두 제거" carried the old owner's saved Wi-Fi passwords over | wipe drops system-connections | 168b3c8 |
| A4 | high | startup repair kept a /boot kernel image that no longer matched the installed kernel (power loss before the pacman hook): still unbootable after "repair" | compare with /usr/lib/modules/*/vmlinuz (signed copy counts as matching) | 3a9eff6 |
| A5 | medium | power loss during pacman left db.lck: all updates/Store failed until removed by hand | tmpfiles `r!` at boot | 838a090 |
| A6 | medium | bash 5.2 patsub_replacement: `<` written as `<lt;`, invalid info.xml that snapper ignored | quoted replacements | 168b3c8 |
| A7 | perf | LUKS key-file slot argon2id 1 GiB, tried second: 8.5 s per boot | PBKDF2 1000 it., preferred slot | 286a516 |
| A8 | low | ext4/xfs installs got an unusable 370 MB recovery image | copy only on btrfs | fbb004b |
| A9 | low | `delay-recovery-ctl status` menuEntry always true; non-btrfs hint suggested a command that refuses | check the entry id; message | fbb004b |
| A10 | medium | after a killed/crashed Calamares the next one offered only manual partitioning | delay-calamares-clean before start | 79b7201 |
| A11 | low | autoinstall finalize: power loss between deleting DELAYSETUP and growing left the space unused for good | finish grow/resize/recovery next start, bounded by STAGING_END | 7aab5c8 |
| A13 | high | 설치 도우미: a preparation interrupted by closing the app, a crash or power loss was forgotten (journal "preparing" ignored, then overwritten): shrunk C:, DELAYSETUP and boot entry stayed; the install check could even call it "installed" | single-instance mutex; interrupted journal -> failed -> 모두 되돌리기; install check only for a complete preparation | a2d1032 |
| A14 | low | recovery status as a normal user said the GRUB entry was missing (grub.cfg is 0600) | line only when readable | 8582256 |
| A15 | low (tooling) | tools/vm/autotest.ps1 found agents only in .128-.160 | .128-.254 | 7aab5c8 |
| A12 | medium | dual boot: Linux UTC vs Windows local RTC, clock 9 h off in the other OS | local RTC next to Windows; hwclock step before postinstall | 286a516 |

## Optimisation

| What | Before | After |
|---|---|---|
| Boot of an encrypted install (initrd, VMware 4 vCPU) | 9.1 s initrd, 13.4 s total | 1.0 s initrd, 4.0 s total |
| Disk of an ext4/xfs install | +370 MB recovery image | 0 |

## Not verified

- Windows side on a Windows VM: the A13 fix (kill during preparation, then undo), low disk, BitLocker, Fast Startup, 다른 드라이브 (Linux side: new EFI partition), USB boot of a written stick. Only unit tests, a Release build and the demo pages ran.
- Secure Boot + MOK on the 2026.12.01 ISO (covered by earlier reports, not repeated here), xfs root, manual partitioning, "함께 설치" (shrink) on a disk with data.
- Korean full name typed in Calamares (VNC cannot type Hangul); the 60-character Latin name worked.
- Calamares summary page does not mention disk encryption; the LUKS passphrase fields sit half below the fold at 1280x800 (cosmetic, not changed).
- With LUKS the btrfs ends 64 MiB before the end of its partition after the recovery partition is made (cryptsetup resize needs the key inside the session); harmless, not changed.
- RTC change (A12) checked in a VM for the commands, not in a real Windows dual boot.
- Fixes inside the recovery environment reach PCs only with a rebuilt recovery image (ISO build).
- Installed systems from earlier ISOs keep UTC RTC and the old GRUB counter until their packages update.

## Hand-off notes

- Fixes in delay-snapshot / delay-deploy reach the recovery environment only through a rebuilt recovery image (ISO build).
- Earlier installs keep the old GRUB counter until a package update brings 10_delayos/45_delayos-recovery and runs grub-mkconfig, and keep a UTC hardware clock next to Windows (no migration written).
- `BrookOS-vm\tools\autotest.ps1` (the day-to-day copy) still has the old .128-.160 range; the repository copy is fixed.
- The test VM `BrookOS-vm\test\a-uefi` (installed DelayOS, powered off) is kept; a-luks and a-bios were deleted.

---

# 2nd pass (cross-check)

Same ISO (`delayos-2026.12.01-x86_64.iso`). The fixes were laid over it: in the live session by copying the changed
files in and adding one `cp -a` line to `shellprocess_copyboot.conf` (so the new system gets them before
`delay-postinstall` runs), in the unattended installation through `DELAY_AUTOINSTALL_OVERLAY`. VMs (headless, own
copies, deleted or reverted afterwards): `a2-live` (UEFI, 4 vCPU, 6 GB, SATA 80 GB; also with Secure Boot and booted
from the USB stick the Windows app wrote) and `a2-win` (Windows 11 Enterprise evaluation 26H2, a copy of the base
disk of `wintest2`, Secure Boot off, VMware time sync off, later with a second 40 GB disk and a 16 GB USB disk).
Code review by reading: the scripts named in the task; the C# of 설치 도우미 and delay-autoinstall / delay-winsetup
were read by two helper reviews and every finding that was fixed was read again in the code first.

## Matrix (what the first pass left open)

| ID | Test | Status | Result |
|---|---|---|---|
| W4 | 설치 도우미: app killed the moment `Resize-Partition` starts, started again, 모두 되돌리기 | FIXED | A26. journal `preparing` + `c-shrunk`; the orphaned PowerShell finished the shrink 3 s after the kill (84.5 → 54.2 GB). Status page (no demo text), undo → C: 84 515 225 600 bytes again, journal filed. With the resize lock held by another process for 45 s the undo waited 31 s for it, then restored C: |
| W5 | power cut (`vmrun stop hard`) during the file copy (1.0 of 5.2 GB), Windows started again | PASS | state.json intact (`.bak` next to it), `c-shrunk, staging-created`; 모두 되돌리기 removed DELAYSETUP, C: back to its size, no boot entry, `Repair-Volume -Scan` NoErrorsFound |
| W6 | window closed (X → 닫기) during the copy, "다른 드라이브" | FIXED | A27. the window stayed 6 s, the undo ran to the end (DELAYSETUP removed, journal filed), then the app closed. Closed during the ISO check: nothing was started |
| W7 | low disk on C: (40 GB file, 14.6 GB free) | PASS / FIXED | "Windows 옆에" refused with the reason; the text said "9.1 GB free" (free space minus the ISO still to download), now both numbers (A34) |
| W8 | full run next to Windows, power cut at the account form, "다시 시작해서 설치" | FIXED | A19, A20. Before: DelayOS without an account first in the boot order. Now Windows starts, the app offers the retry, the second run removes the half-made partition and installs in 89 s; DelayOS and Windows both start, `EFI\Boot\bootx64.efi` of Windows untouched |
| W9 | account names `games`, `wheel` in the unattended installation | FIXED | A21. refused with a Korean message (exit 2) |
| W10 | clock in a real dual boot (A12), installation with an unsynchronised clock | FIXED | A17. Live session set to the offline state (hardware clock = Windows local time, system clock 9 h ahead, kernel `STA_UNSYNC`): `/etc/adjtime` LOCAL, hardware clock not rewritten. DelayOS: RTC raw = local time. Windows afterwards 07:01:05 (host 07:00:59 to 07:01:14, w32time stopped, no VMware time sync). DelayOS after Windows: RTC raw 07:03:06 = system 07:03:06 (host 07:03:03) |
| W11 | "다른 드라이브", Linux half | PASS | empty 40 GB disk: GPT + MSR by Windows, DELAYSETUP; the installer made a 512 MiB EFI partition and DelayOS (34.3 GB) on that disk, firmware entry on it, 107 s; first start: DELAYSETUP removed, DelayOS 39.5 GB, GRUB has Windows; Windows' own EFI partition unchanged; Windows starts and the app reports "설치되었습니다" (disk found by its GUID) |
| W12 | USB stick written by the app, booted | PASS | 16 GB USB disk only candidate, written in 5.5 min, read back and compared; a Secure Boot VM started from it as a USB device: shim → MokManager (`delayos-general-ca.cer` is the second entry of the stick's EFI partition) → live session, `SecureBoot enabled` |
| W13 | BitLocker with / without suspend, Fast Startup left on | N/T | this VM has no vTPM (a password protector asks at every start anyway) and no hibernation ("Fast Startup: Hibernation is not available"), so neither shows what a real PC would do. Earlier report (windows-setup.md): suspend and resume of protection work |
| C11 | Secure Boot + MOK, manual partitioning (EFI 512 MiB, / ext4 40 GiB, /home ext4), from the USB stick | PASS | installs, `SB_MOK=enrolled`, starts with Secure Boot on in 6.5 s, 0 failed units; ext4 root uses 13.4 GiB (label says 13.5) |
| C12 | xfs + LUKS, erase | FIXED | installs and starts; every start logged `fsck.xfs: execute failed` (A18); xfs Full uses 13.5 GiB |
| C13 | btrfs + LUKS, erase | FIXED | A16 (see below); initrd 1.2 s with the first pass's key-slot change on a fresh installation (A7 confirmed) |
| C14 | "함께 설치" on a disk with data (an installed DelayOS, btrfs, 372 289 files) | PASS / NOTE | sda2 77.5 → 38.7 GiB, sha256 over every file of @, @home, @log identical before and after, second system starts. The first DelayOS is not in the menu afterwards (os-prober does not find a Linux on a btrfs subvolume, and both use `EFI/DelayOS`): not changed, see "Left as it is" |
| C15 | Calamares after a finished installation, started again | PASS | all choices offered (first pass A10) |
| M1 | migration: old boot menu → `delay-grub-ko setup --migrate` | PASS | installation with the ISO's old `45_delayos-recovery`: first run writes the menu again (`delay_boot_try` function + call in all 7 entries, `grub-script-check` ok), second run changes nothing |
| M2 | migration: UTC clock next to Windows → `_rtc_windows` | PASS | no Windows: nothing, no marker; Windows' boot manager present and clock synchronised: `LocalRTC=yes`, RTC raw = local time, marker; owner sets UTC again: stays UTC |
| K1 | cosmetic items | FIXED | summary names encryption (only while the box is ticked), file system and disk use; passphrase fields whole at 1280x800; software page shows both sizes; `unsquashfs-lowmem` in the live-only list (`content-pkgs.sh check`: no longer reported) |

## Bugs (second pass)

| # | Severity | Bug | Fix | Commit | Tested |
|---|---|---|---|---|---|
| A16 | medium | encrypted btrfs: `cryptsetup resize` got the node name (`dm-0`, after `readlink`) → "Device dm-0 is not active": the volume kept its old size in the installer and the file system stayed 64 MiB short for good (the first pass's "needs the key" note; the passphrase was fine) | mapping name from `lsblk`; the module also accepts an obscured passphrase | dd2e660 | installer: mapper = partition − 16 MiB, btrfs 77.48 GiB (was 77.42) |
| A17 | medium | offline installation next to Windows: the live session reads Windows' local-time clock as UTC, and `hwclock --systohc --localtime` (A12) wrote that back: clock 9 h ahead in both systems | hardware clock only rewritten when the kernel says the clock is synchronised; otherwise only marked local | dd2e660 | W10 |
| A18 | low | xfs root: `fsck.xfs` is a shell script and the systemd initramfs has no `/bin/sh`: "fsck failed with exit status 8" at every start | no `fsck` hook on an xfs root (mkinitcpio drop-in) | dd2e660 | drop-in by hand on the xfs installation: message gone, starts; the postinstall branch itself not run in an installation |
| A19 | high | unattended installation: the firmware entry and boot order were made at 78 %, before the account. Power off at the account form → DelayOS without any account starts from then on, Windows only from the firmware's menu | `apply --no-nvram`; `delay-deploy boot` after the account | 3ab4675 | W8 |
| A20 | medium | an unattended installation cut off by a power loss could not be started again ("space is not free"); the half-made partition stayed between C: and DELAYSETUP | start note on DELAYSETUP; the next start removes what the cut-off run made (its name, type, inside the planned space) and installs again | 3ab4675 | W8 |
| A21 | medium | a login name the system already uses (`games`, `mail`, `wheel` …) passed the check, `useradd` failed and the finished installation was undone | refused in `set-account`; a failed account step asks again | 3ab4675 | refusal: W9. The ask-again loop and the form coming back: read only |
| A22 | low | `sh(check=False, timeout=…)` raised on a timeout (a slow `sb-install` undid everything); any non-`Refuse` error in `check()` left the screen on "1 %" with no result for Windows | timeout = failed step; `check()` catches everything | 3ab4675 | read only |
| A23 | medium | Secure Boot set-up replaced `EFI/BOOT/BOOTX64.EFI` without looking (next to Windows that is Windows' fallback loader; the docs say it stays) | only a missing one, a GRUB or a shim is replaced | 3ab4675 | fresh disk with Secure Boot (C11): written as before. Next to Windows with Secure Boot on: not run |
| A24 | low | hidden-Windows stage: firmware entry made with the root's disk and the EFI partition's number (wrong when they are on different disks) | disk of the EFI partition | 3ab4675 | read only |
| A25 | low | Windows ISO prefetch: after a failed write the resumed download appended behind the partial block (checksum failure after the whole download) | file cut back to the counted length | 3ab4675 | read only |
| A26 | high | 설치 도우미: killing the app does not stop the PowerShell that shrinks C:. An undo in between saw C: untouched, did nothing and filed the journal; then the shrink landed with no record | named lock held by the resize, taken by the undo; an untouched C: is looked at again after 8 s | fba90b7 | W4 |
| A27 | high | closing the window during the preparation ("닫으면 되돌립니다") ended the process and with it the undo | the window stays until the work has stopped and is undone | fba90b7 | W6 |
| A28 | medium | after an undo that left something behind, the wizard came back and the next attempt overwrote the journal (old C: size, partition and entry to remove lost) | never overwritten while it lists steps; the app goes to the undo page | fba90b7 | read only |
| A29 | medium | the journal's disk was looked up by its number; after a change of numbers "partition not found" read as "DelayOS is installed" (entry and journal removed) or as "undone" | disk by GPT GUID; not found = error | fba90b7 | normal path: W8, W11 |
| A30 | medium | state.json written without a flush; an unreadable one was silently treated as "no journal" | flush before the step, `.bak` fallback | fba90b7 | W5 |
| A31 | low | a real interrupted preparation showed the demo's made-up report "(데모)" | demo only | fba90b7 | W4 |
| A32 | low | a refresh that ended on the work page could start the work twice; cancel during the ISO check still began the disk work | one run; check after the ISO step | fba90b7 | W6 |
| A33 | low | download folder: a complete file of the ISO's name was turned into the `.part`, "resumed", failed the checksum and was deleted (in "ISO만" that is the user's own folder) | used when the sha256 matches, renamed otherwise | fba90b7 | read only |
| A34 | low | "빈 공간이 9.1 GB" on a drive with 14.6 GB free | both numbers | fba90b7 | read only (seen before the fix) |

A12 as fixed in the first pass was right for an online installation; A17 is its offline case.

## Optimisation (interleaved A/B, 4 vCPU VM)

| What | Before | After | Commit |
|---|---|---|---|
| unattended installation, copying the 4 GB image onto btrfs zstd:1 (`delay-deploy apply`): `cp -a` from the mounted squashfs → `unsquashfs` | 93.7 s, 99.0 s | 33.1 s, 30.8 s | dd2e660 |
| unattended installation, start to "account" (Full, next to Windows) | about 3 min (windows-setup.md) | 86 s; 89 s to "done" with the account at hand | dd2e660, 3ab4675 |
| LUKS key-file slot lookup in delay-postinstall | 5.6 s | 2.8 s | dd2e660 |
| system file check, `pacman -Qkk` batches of 20 → 100 (1425 packages, cold cache) | 27.6 s, 27.5 s | 22.8 s, 23.8 s | 2a8d048 |

Measured and left alone:

- Calamares Full on btrfs: 119 s here (232 s in the first pass; the difference is the network part). Unsquashfs 33 s,
  delay-postinstall 49 s (delay-cpu-opt 14 to 75 s depending on the network, medium packages 15 s, GPU set-up 5 to 9 s),
  the four initramfs images 20 to 24 s, LUKS adds 17 s format + 13 s key file.
- initramfs: compression does not matter. Fallback image of linux-delayos: zstd default 15.2 / 14.6 s, `-T0 -3` 15.5 / 14.9 s,
  `-T0 -1` 15.4 / 14.6 s, uncompressed 15.0 / 14.2 s. The time is collecting 230 MB of modules and firmware.
- sysfiles with one batch per CPU: 24.8 / 24.6 s, no better than 100 per batch, and no progress steps.

## Left as it is (seen, not changed)

- "함께 설치" next to another DelayOS: data intact, but the first system is no longer in the boot menu (C14).
- `/usr/lib/clock-epoch` of the ISO is stamped 2026-12-01 00:00 UTC, nine hours ahead of the Korean build time:
  for the first nine hours after a build, systemd moves a correct clock forward to 09:00 at boot until the network
  corrects it. Only visible when testing an ISO on its build day.
- A13/A26: a power cut in the 3 s of the shrink itself was not hit; the journal is written before the resize and
  the undo handles both sizes (the kill at that moment and the cut during the copy were tested).
- 설치 도우미: `bcdedit /copy` runs before its GUID is saved (a kill in those milliseconds leaves a firmware entry
  "DelayOS 설치" nothing removes); the USB writer locks only volumes with a drive letter. Both read only.
- Calamares: the file-system drop-down shows white corners, the slideshow frame has a visible border; with an empty disk
  the partition page shows the "함께 설치" hint before a choice is made.
- `usr/lib/delayos/firewall.nft` (another work stream, uncommitted) is in no files.list yet (`content-pkgs.sh check`).

## Still not verified

- BitLocker with a TPM, Fast Startup with hibernation, real PC firmware (W13).
- 설치 도우미 with Secure Boot on next to Windows after A23 (the EFI/BOOT guard), the account form coming back
  after a failed account (A21), A22, A24, A25, A28, A33: by reading only.
- Korean full name typed in Calamares (VNC cannot type Hangul).
- Fixes inside the recovery environment still need a rebuilt recovery image; the migrations reach installed PCs
  with the next `delayos-settings-base` package.

Test VM kept: `BrookOS-vm\test\a2-win` (27 GB, powered off, snapshot `base` taken while off: clean Windows with the
ISO and DelayOS-Setup.exe in `C:\DelayOS`). `a2-live` was deleted.
