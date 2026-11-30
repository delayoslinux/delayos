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
