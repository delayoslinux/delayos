# Bug hunt, area D: system robustness, services, hardware tiers, security

Scope: every systemd unit, timer, udev rule, sysctl, tmpfiles and modprobe file DelayOS ships; `delay-hwtier`
over RAM/CPU/3D; low memory, full disk, network, suspend, time, journald/coredump; `delay-sys-helper` and
every polkit action; file permissions, listening ports, firewall/SSH/Secure Boot; static review of the
`delay-*` helpers; boot warnings.

Test bed: VM `aread` (VMware, headless, EFI, SATA SSD, 40 GB), fresh install of
`delayos-2026.12.01-x86_64.iso` with the Calamares defaults (user `test`). Results column: ✅ pass,
❌ bug (see "Bugs"), ⚠️ works with a caveat, — not run.

## Test matrix

| # | Area | Test | How | Result |
|---|---|---|---|---|
| D1 | units | every shipped unit loads without warnings | `systemd-analyze verify` on every DelayOS unit/drop-in; `journalctl -b -p warning` on a fresh boot | |
| D2 | units | no failed units, no ordering cycles on a fresh install | `systemctl --failed`, `journalctl -b \| grep -i cycle` | |
| D3 | units | oneshots survive a missing tool / read-only state | kill/mask dependencies, rerun | |
| D4 | hwtier | tier for 512 MB / 768 MB / 1 / 2 / 3 / 8 / 16+ GB × 1/2/4/8 vCPUs, 3D on/off | `DELAY_SYSFS` fake trees + real VM boots (memsize, numvcpus, mks.enable3d) | |
| D5 | hwtier | 512 MB installed system: black screen | boot at 512 MB, trace with the journal of that boot | |
| D6 | hwtier | 768 MB / 1 GB installed system reaches a usable session | boot, log in | |
| D7 | memory | OOM: a runaway user process is killed, the desktop survives | `stress-ng --vm` / python allocator in the session; oomd + kernel OOM log | |
| D8 | memory | zram active with the right size and algorithm per tier | `zramctl`, `swapon` | |
| D9 | memory | swap storm: desktop responsive, recovers | allocate 2× RAM slowly | |
| D10 | disk | root btrfs full: login, snapshots, pacman fail safely | `fallocate` until ENOSPC, then log in, `delay-snapshot create`, `pacman -S` | |
| D11 | disk | /home full (same btrfs) | as above, as user | |
| D12 | network | offline boot: no long waits, no failed units | disconnect the NIC, boot time | |
| D13 | network | DNS failure, captive portal check, resolved config | `resolvectl`, NM connectivity | |
| D14 | network | Wi-Fi power save rule | `mac80211_hwsim` radios, mains on/off | |
| D15 | power | suspend/resume (S1 in VMware), lock on resume, power profile | `systemctl suspend`, journal | |
| D16 | time | RTC in UTC, NTP active, clock skew handling | `timedatectl`, skew +/- 1 day | |
| D17 | logs | journald caps per tier, coredump limits | `journalctl --disk-usage`, `systemd-analyze cat-config` | |
| D18 | security | `delay-sys-helper`: argument injection on every command | spaces, `;`, `$()`, newlines, `../`, leading `-`, long args | |
| D19 | security | password-less root paths (polkit `yes`, sudoers NOPASSWD) | `delay-winboot-helper`, `delay-recovery-info`, `delay-gamemode-root`, waydroid rule | |
| D20 | security | file permissions: world-writable, setuid/setgid, 777 dirs, polkit rules.d mode | `find / -xdev -perm`, `pacman -Qkk` | |
| D21 | security | listening ports on a fresh install | `ss -tulpn` | |
| D22 | security | firewall default, SSH off, Secure Boot / lockdown state | `systemctl`, `/sys/kernel/security/lockdown` | |
| D23 | static | shellcheck / pyflakes / gcc -Wall of every delay-* helper | in the VM | |
| D24 | static | temp files, eval, unquoted vars, races in helpers | review | |
| D25 | boot | zero DelayOS warnings in `journalctl -b -p warning` | fresh install, 2 boots | |
| D26 | robustness | hard reset during idle and during a snapshot | `vmrun stop hard`, boot | |
| D27 | perf | boot time, idle RAM/CPU/wakeups A/B after the fixes | interleaved A/B | |

## Bugs

| # | Sev. | Bug | Root cause | Fix | Retest |
|---|---|---|---|---|---|
| D-1 | **high** | 512 MB: black screen forever (installed system; the live ISO shows the same symptom, the same tmpfiles file is in it, not retested: needs an ISO build) | MGLRU `min_ttl_ms=1000` (tmpfiles): kswapd calls the OOM killer when it finds nothing older than 1 s, and at boot every page is young. Journal of the 512 MB boot: kswapd0 OOM-killed `eglinfo` (render detection, so the PC was also taken for "software"), `plymouthd`, `sddm` and the greeter's `kwin_wayland` within 5 s, with 0.9 GB of zram free (2.6 MB used). SDDM does not restart a killed greeter: black screen, while `delay-boot-ok` still counted the boot as good | `min_ttl_ms` no longer set by tmpfiles; `delay-hwtier` sets it after boot: 1000 ms from 1.5 GB RAM (unchanged there, round 4 measured no effect either way), 0 below | 512 MB / 4 vCPU / 3D: login screen, Plasma session usable (430 MB in zram, ratio 5.5), 0 OOM kills; 768 MB / 1 vCPU: 0 OOM kills, greeter up |
| D-2 | medium, **security** | `delay-sys-helper install/remove/tools-orphans` passed pacman options as package names (`-dd`, `--asdeps`, `--dbonly`, `--noscriptlet`, `.x`) | name check `^[a-z0-9@._+-]+$` allowed a leading `-`/`.` | names must start with `[a-z0-9@_+]` (Arch rule), max 128 chars | injection matrix (23 cases × old/new): old ran pacman with `-dd`, `--asdeps`, `--noscriptlet`; new rejects all (rc 2); `install vlc` unchanged |
| D-3 | medium, **security** | root helpers used fixed `/tmp` names: `delay-deploy recovery create` wrote the partition-table backup to `/tmp/delay-ptable-<disk>.bak` and, if the second `sfdisk` failed, wrote that file back to the disk with `--force`; `delay-edition restore` (pkexec) `/tmp/delay-edition.want.$$`; `delay-kprofile` `/tmp/delay-kprofile-probe.data` | predictable names in a world-writable dir; with `fs.protected_regular=1` root's `>` into a file planted by a user fails, so the planted table was the one restored | `mktemp` for all three | `bash -n`; shellcheck clean |
| D-4 | low | `pacman -Qkk delayos-apps`: "/etc/polkit-1/rules.d (GID/permission mismatch)" on every install | `content-pkgs.sh` created the directory 0755 root:root; polkit owns it 0750 root:polkitd (GID 102) | `content-pkgs.sh install` sets 0750 0:102 on polkit rules directories (takes effect on the next delayos-apps build: the content hash does not include `content-pkgs.sh`) | fresh install showed the mismatch; package rebuild not run (no ISO/repo builds in this round) |
| D-5 | low | `DefaultLimitNOFILE=1048576` in `/etc/systemd/system.conf.d/10-delay.conf` never applied (docs said it did) | drop-ins are ordered by file name across directories: `/usr/lib/.../10-limits.conf` (2048:2097152) always came after `10-delay.conf` | dead line removed, docs/system-optimization.md states the real limits | `systemd-analyze cat-config`, `/proc/<pid>/limits` of plasmashell/kwin: 1024:1048576 (user manager), services 2048:2097152 |
| D-6 | low | `xdg-desktop-portal-gtk` started in the SDDM greeter session and exited with "Failed with result 'exit-code'" at every login | the DelayOS on-demand drop-in only skipped it for `XDG_CURRENT_DESKTOP=KDE`; the greeter (user sddm) is not KDE | `ConditionUser=!sddm` | see Results |
| D-7 | low | `delay-perfmode`: a failed write (disk full) replaced `kwinrc`/`kdeglobals` with a partial file | `awk > tmp && chmod; mv tmp f` ran `mv` even when `awk` failed | `mv` only after a complete write | `bash -n` |
| D-8 | low | `delay-hwtier`: `delay.tier=` scan did pathname expansion of the kernel command line; `TIER="low"` or a CRLF line in `/etc/delay/hwtier.conf` was ignored silently | unquoted `$(</proc/cmdline)`; no trimming | `read -ra`; blanks, CR and quotes trimmed | parser test: `TIER="low" \r`, `TIER='mid'`, ` TIER = potato` |
| D-9 | hardening | `kernel.sysrq = 1` (all functions, from cachyos-settings) | — | `244`: REISUB and Alt+SysRq+F (OOM kill of a frozen game) stay; no memory/register/task dumps or log-level change from the keyboard of a locked PC | — |
| D-10 | low | journald tier caps: "low" raised the disk cap from 50 MB to 200 MB (the doc said it keeps the journal small); potato (every PC ≤ 4.5 GB, also with an SSD) kept the journal in RAM only, so the log of a freeze or a failed boot was gone at the next start (this is how the 512 MB failure stayed undiagnosed) | the base cap is 50 MB (`00-journal-size.conf`), not systemd's 10 % | volatile only for potato on a hard disk (the stated reason: slow disk); otherwise no tier drop-in | see Results |
| D-11 | low | every boot of a PC with less than ~2.5 GB RAM and an HDD, SD card or removable disk: journal warning "61-writeback-limits.rules: Failed to write 268435456 to bdi/max_bytes: Invalid argument" | the kernel refuses a per-device `max_bytes` above the global dirty limit (dirty_ratio 10 % of available memory, 45 MB at 1 GB) | the 256 MB cap is written by a guarded `RUN` only when the device's current maximum is larger; `strict_limit` and the 16 MB USB cap unchanged | 1 GB VM: no warning, device keeps 45 MB; with `dirty_ratio=80` the rule writes the cap (366 MB → 256 MB); `udevadm verify` OK |
| D-12 | optimisation | the login screen's own session (user sddm) started pipewire + wireplumber + xdg-desktop-portal (+ document and permission stores); the portal then logged 11 "Choosing gtk.portal … as a last-resort fallback" warnings per boot | socket and D-Bus activation from the greeter's compositor and Qt; nothing in the greeter uses them | `ConditionUser=!sddm` drop-ins for `pipewire.socket`, `pipewire-pulse.socket`, `xdg-desktop-portal.service` | greeter −33 MB PSS (Results D27); the greeter's KWin now logs one "kwin_screencast: Failed to connect PipeWire context" instead of 11 portal warnings; login and the user session (sound, portals) unchanged — see D7 |

## Results

| # | Result | Notes |
|---|---|---|
| D1/D2 | ✅ | fresh install (4 vCPU, 4 GB, 3D): 0 failed units, no ordering cycles; boot 1.2 s kernel + 0.8 s initrd + 4.7 s userspace |
| D4 | ✅ | `delay-hwtier --print` over 8 RAM sizes × 5 CPU counts × 4 GPUs (fake sysfs + bind-mounted `/proc/meminfo`): every result follows the table in hw-tier.md. Real boots: 447 MB/4 vCPU, 699 MB/1 vCPU, 951 MB/2 vCPU, 3905 MB/4 vCPU → potato (zram zstd 1×–2× RAM, lz4 from the next boot when CPUs ≤ 2, scx off) |
| D5 | ✅ fixed (D-1) | 512 MB: login screen, then a usable Plasma session |
| D6 | ✅ | 768 MB / 1 vCPU and 1 GB / 2 vCPU: greeter up, 0 OOM kills, boot userspace 6.5 s / 2.7–3.1 s |
| D17 | ⚠️ fixed (D-10) | caps: 50 MB disk, 10 MB per file, 1 month; coredump 2 GiB per dump, 1 GiB total, keep 2 GiB free |
| D18 | ✅ fixed (D-2) | 23 injection cases on every `delay-sys-helper` command (spaces, `;`, `$()`, newline, `../`, leading `-`/`.`, empty): all rejected with rc 2 now; nothing reaches a shell (no `eval`, arrays only) |
| D19 | ✅ | password-less root paths reviewed: `delay-winboot-helper` (fixed commands, ids `^[a-z0-9][a-z0-9._-]{0,63}$`, user's custom games file opened `O_NOFOLLOW`, size-capped, every field normalised), `delay-recovery-info` (no arguments, read-only), sudoers NOPASSWD `delay-gamemode-root on/off/game-start/game-end` (wheel only, fixed words), Waydroid rule (start/stop of one unit, local active session). `pkexec` without an agent: "No authentication agent" for every action. No escalation found |
| D20 | ✅ | no world-writable files, no world-writable dirs without sticky bit, no setuid/setgid file from a delayos-* package, every delayos-* file root-owned and not group/other-writable; `/etc/sudoers.d` 0750, files 0440; `/run/delay*` 0755/0644; `/dev/ntsync` 0666 (by design), `cpu_dma_latency`/`hpet` 0660 audio. polkit rules.d on disk 0750 root:polkitd (package side fixed, D-4) |
| D21 | ✅ | `ss -tulpn` on a fresh install: only systemd-resolved (127.0.0.53/54:53 and mDNS 5353 UDP in resolve-only mode, `MulticastDNS=resolve`: it answers nothing) |
| D22 | ⚠️ | sshd installed, disabled; firewalld/nftables/iptables installed, all disabled: no firewall by default (nothing listens, see D21). Secure Boot off in this VM, lockdown `[none]` (the EAC mode sets `lockdown=integrity`) |
| D23 | ✅ | shellcheck 0.10 `-S warning` on 52 shell helpers: only unused variables and two intentional word splits; pyflakes 4.1 on 23 Python helpers + winboot/common/syskit modules: only intentional preload imports |
| D24 | ✅ fixed (D-3, D-7, D-8) | fixed `/tmp` names in root code, a non-atomic config rewrite, glob expansion |
| D25 | ⚠️ partly fixed | fixed: D-6, D-11, D-12. Remaining warnings are upstream/VM: vmwgfx `vmw_kms_fb_create … -22` twice a second at the login screen (KWin on vmwgfx, VM only), kwin_vulkan, irqbalance thermal, piix4_smbus, SRSO microcode, D-Bus service-file names of dolphin/plasma, `org.freedesktop.home1` activation (systemd-homed not installed), `shadow.timer` "timestamp in the future" (see "Not fixed") |
| D27 | ✅ | greeter session PSS, 1 GB VM, reboots interleaved B A B A: 314.3 / 348.9 / 316.1 / 346.9 MB → −33 MB (−9.5 %), 13 → 8 processes; boot userspace 3.07 / 2.70 / 2.80 / 2.73 s (noise) |
