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
| D-5 | low | `DefaultLimitNOFILE=1048576` in `/etc/systemd/system.conf.d/10-delay.conf` never applied (docs said it did) | drop-ins are ordered by file name across directories: `/usr/lib/.../10-limits.conf` (2048:2097152) always came after `10-delay.conf` | dead line removed, docs/ko/system-optimization.md states the real limits | `systemd-analyze cat-config`, `/proc/<pid>/limits` of plasmashell/kwin: 1024:1048576 (user manager), services 2048:2097152 |
| D-6 | low | `xdg-desktop-portal-gtk` started in the SDDM greeter session and exited with "Failed with result 'exit-code'" at every login | the DelayOS on-demand drop-in only skipped it for `XDG_CURRENT_DESKTOP=KDE`; the greeter (user sddm) is not KDE | `ConditionUser=!sddm` | see Results |
| D-7 | low | `delay-perfmode`: a failed write (disk full) replaced `kwinrc`/`kdeglobals` with a partial file | `awk > tmp && chmod; mv tmp f` ran `mv` even when `awk` failed | `mv` only after a complete write | `bash -n` |
| D-8 | low | `delay-hwtier`: `delay.tier=` scan did pathname expansion of the kernel command line; `TIER="low"` or a CRLF line in `/etc/delay/hwtier.conf` was ignored silently | unquoted `$(</proc/cmdline)`; no trimming | `read -ra`; blanks, CR and quotes trimmed | parser test: `TIER="low" \r`, `TIER='mid'`, ` TIER = potato` |
| D-9 | hardening | `kernel.sysrq = 1` (all functions, from cachyos-settings) | — | `244`: REISUB and Alt+SysRq+F (OOM kill of a frozen game) stay; no memory/register/task dumps or log-level change from the keyboard of a locked PC | — |
| D-10 | low | journald tier caps: "low" raised the disk cap from 50 MB to 200 MB (the doc said it keeps the journal small); potato (every PC ≤ 4.5 GB, also with an SSD) kept the journal in RAM only, so the log of a freeze or a failed boot was gone at the next start (this is how the 512 MB failure stayed undiagnosed) | the base cap is 50 MB (`00-journal-size.conf`), not systemd's 10 % | volatile only for potato on a hard disk (the stated reason: slow disk); otherwise no tier drop-in | see Results |
| D-11 | low | every boot of a PC with less than ~2.5 GB RAM and an HDD, SD card or removable disk: journal warning "61-writeback-limits.rules: Failed to write 268435456 to bdi/max_bytes: Invalid argument" | the kernel refuses a per-device `max_bytes` above the global dirty limit (dirty_ratio 10 % of available memory, 45 MB at 1 GB) | the 256 MB cap is written by a guarded `RUN` only when the device's current maximum is larger; `strict_limit` and the 16 MB USB cap unchanged | 1 GB VM: no warning, device keeps 45 MB; with `dirty_ratio=80` the rule writes the cap (366 MB → 256 MB); `udevadm verify` OK |
| D-12 | optimisation | the login screen's own session (user sddm) started pipewire + wireplumber + xdg-desktop-portal (+ document and permission stores); the portal then logged 11 "Choosing gtk.portal … as a last-resort fallback" warnings per boot | socket and D-Bus activation from the greeter's compositor and Qt; nothing in the greeter uses them | `ConditionUser=!sddm` drop-ins for `pipewire.socket`, `pipewire-pulse.socket`, `xdg-desktop-portal.service` | greeter −33 MB PSS (Results D27); the greeter's KWin now logs one "kwin_screencast: Failed to connect PipeWire context" instead of 11 portal warnings; login and the user session (sound, portals) unchanged — see D7 |
| D-13 | low | `audio-pm-ctl` (HDA power saving on battery): a PC with two mains supplies (dock + charger port; here VMware's AC + a `test_power` AC) went to battery mode when one of them went offline, while still charging | `is_on_ac` required every mains supply online, and the `battery` action did not check at all; `delay-wifi-pm` uses "any mains online" | "any mains online, or no mains at all (desktop)"; `battery` returns early when still on AC | `test_power`: test_ac off with ACAD on → stays 0 (was 10); single-supply behaviour unchanged |
| D-14 | **medium** | hard reset / power cut shortly after snapshots were made: 28 of 29 snapshots had an **empty `info.xml`** and the last one none. `snapper list` then showed only 3 of 31, so snapper's cleanup and the GRUB snapshot menu ignored them for good (their disk space never came back); `delay-snapshot list` showed them without date or description | `info.xml` written without fsync; btrfs is mounted `commit=120`, so up to 2 minutes of new files are lost on a power cut (the snapshot itself is committed at once) | `snap_create`: write `info.xml.tmp`, fsync, rename, fsync the directory; on a failed write (disk full) the snapshot is removed and the command fails instead of reporting success. `post-boot` (every start) rebuilds a missing/empty `info.xml` from the snapshot's creation time, and removes a directory left without a snapshot | before: 31 dirs, 29 bad after a reset 2 s into a 30-snapshot loop. after: the repair restored all 29 (snapper lists them); same loop + reset with the new code: 61 dirs, 0 bad |
| D-15 | medium | SDDM never brings a dead login screen back: kill the greeter's kwin_wayland (what the OOM killer did at 512 MB, or a GPU driver crash) or kill a user session as a whole (`loginctl terminate-session`) and the screen stays black for good while `sddm.service` is "active" (a normal logout and a KWin crash inside a session are fine) | SDDM 0.21 behaviour | new `delay-greeter-watch` (pulled in by `sddm.service.d/22-delay-greeter-watch.conf`): no greeter and nobody logged in on seat0 for 10 s → restart SDDM, at most twice in a row; a third time → stop SDDM, switch to tty2 and print a note (English + romanised Korean: the text console has no Hangul font). Fork-free while waiting (`kill -0` on the greeter's/session's PID, bash's loadable `sleep`) | greeter killed 3×: restart, restart, text login with the note (screenshot); session killed: greeter back after one restart; normal login/logout: no restart. Cost: 2 ms CPU per minute at the login screen (a first pgrep version: ~150 ms/min) |

## Results

| # | Result | Notes |
|---|---|---|
| D1/D2 | ✅ | fresh install (4 vCPU, 4 GB, 3D): 0 failed units, no ordering cycles; boot 1.2 s kernel + 0.8 s initrd + 4.7 s userspace |
| D4 | ✅ | real boots also at 1957 MB / 2 vCPU / 3D off (potato: render software, `QT_QUICK_BACKEND=software`, min_ttl 1000) and 7930 MB / 8 vCPU / 3D (low: "RAM, HDD" — VMware's SATA disk reads as rotational; scx_lavd on; timers delayed; 256 MB writeback cap written). `delay-hwtier --print` over 8 RAM sizes × 5 CPU counts × 4 GPUs (fake sysfs + bind-mounted `/proc/meminfo`): every result follows the table in hw-tier.md. Real boots: 447 MB/4 vCPU, 699 MB/1 vCPU, 951 MB/2 vCPU, 3905 MB/4 vCPU → potato (zram zstd 1×–2× RAM, lz4 from the next boot when CPUs ≤ 2, scx off) |
| D5 | ✅ fixed (D-1, D-15) | 512 MB: login screen, then a usable Plasma session. Graceful fallback for any later login-screen death: D-15 (restart, then a text login on tty2 with a note) |
| D6 | ✅ | 768 MB / 1 vCPU and 1 GB / 2 vCPU: greeter up, 0 OOM kills, boot userspace 6.5 s / 2.7–3.1 s |
| D7 | ✅ | 1 GB / 2 vCPU, Plasma session: a user app (`app.slice`) allocating 3× RAM is killed by systemd-oomd after 4.8 s at 90 % swap ("memory used / swap used"); kwin_wayland and plasmashell keep their PIDs; no kernel OOM kill |
| D8 | ✅ | zram: 447 MB → 0.9 GB, 699 MB → 1.4 GB, 951 MB → 1.9 GB (2× under 1.5 GB), 3.9 GB → 3.8 GB; zstd, lz4 from the next boot on ≤ 2 CPUs; swappiness 150 once zram is up; zswap off |
| D9 | ✅ | swap storm: 1.6× RAM kept hot for 40 s on 1 GB: D-Bus ping plasmashell 66–151 ms, KWin 51–121 ms (idle 123 / 61 ms incl. vmrun overhead), PSI full avg10 22 % → 1 %, nothing killed, session unchanged after |
| D10/D11 | ✅ / fixed (D-14) | root btrfs (also `/home`) filled to 252 KB free: a user can still save a small file; `pacman -S` and `delay-sys-helper install` stop with "not enough free disk space", no `db.lck` left behind; a snapshot can still be made; after a reboot with the disk full, SDDM and the Plasma login work. The helper retries a failed install with `-Syu` (also on ENOSPC; harmless, it fails the same way) |
| D12 | ✅ | `NetworkManager-wait-online` masked; only `archlinux-keyring-wkd-sync` (timer) wants `network-online.target`: no boot wait offline. Flathub remote comes from flatpak's own `remotes.d` file, so an offline first boot still has it (checked: `remote-add` from the URL fails offline, but is not needed) |
| D13 | ⚠️ upstream | DNS server unreachable: one `getent hosts` took 264 s (systemd-resolved retries for 120 s per address family; no knob for this in resolved.conf). After the server comes back the next lookup works (6 s, cache flushed). NM connectivity check (captive portal) points at `ping.archlinux.org`. `tools-dns cloudflare/auto` write and remove the drop-in correctly, lookups 25 ms |
| D14 | ✅ | Wi-Fi power save (mac80211_hwsim radio + `test_power` AC): forced "on" → the `add` rule sets "off" on mains; stays "off" while any mains supply is online. Audio power save: see D-13 |
| D15 | ✅ | VMware S1 (`mem_sleep=shallow`, `chipset.onlineStandby`), `rtcwake -m mem -s 20`: back after 22 s, session locked (`LockedHint=yes`, `kscreenlocker_greet --immediateLock`), power profile kept (power-saver). The default `s2idle` also suspends, but in VMware nothing in our headless tooling can wake it (VNC input does not reach a frozen guest); hard reset afterwards booted cleanly |
| D16 | ✅ / note | RTC in UTC, NTP active (time.cloudflare.com); clock skewed +3 days and −1 day: back within 2 s of `set-ntp true`. Note: at every boot the clock is first advanced to `/usr/lib/clock-epoch` = `SOURCE_DATE_EPOCH` of the build (2026-12-01 00:00 UTC), which was 9 h ahead of real time when this ISO was built: until that hour passes, every boot starts in the future (`shadow.timer: timestamp in the future`, journal "Time jumped backwards"), and offline it stays there. Build process: `SOURCE_DATE_EPOCH` must not be later than the real build time (build.env set it by hand) |
| D26 | ✅ fixed (D-14) | hard reset while idle, while suspended (s2idle) and 2 s into a loop of 30 snapshots: boots cleanly, btrfs device stats 0, no csum errors; only the ESP (FAT) reports "not properly unmounted" (normal for a reset) |
| D17 | ⚠️ fixed (D-10) | caps: 50 MB disk, 10 MB per file, 1 month; coredump 2 GiB per dump, 1 GiB total, keep 2 GiB free |
| D18 | ✅ fixed (D-2) | 23 injection cases on every `delay-sys-helper` command (spaces, `;`, `$()`, newline, `../`, leading `-`/`.`, empty): all rejected with rc 2 now; nothing reaches a shell (no `eval`, arrays only) |
| D19 | ✅ | password-less root paths reviewed: `delay-winboot-helper` (fixed commands, ids `^[a-z0-9][a-z0-9._-]{0,63}$`, user's custom games file opened `O_NOFOLLOW`, size-capped, every field normalised), `delay-recovery-info` (no arguments, read-only), sudoers NOPASSWD `delay-gamemode-root on/off/game-start/game-end` (wheel only, fixed words), Waydroid rule (start/stop of one unit, local active session). `pkexec` without an agent: "No authentication agent" for every action. No escalation found |
| D20 | ✅ | no world-writable files, no world-writable dirs without sticky bit, no setuid/setgid file from a delayos-* package, every delayos-* file root-owned and not group/other-writable; `/etc/sudoers.d` 0750, files 0440; `/run/delay*` 0755/0644; `/dev/ntsync` 0666 (by design), `cpu_dma_latency`/`hpet` 0660 audio. polkit rules.d on disk 0750 root:polkitd (package side fixed, D-4) |
| D21 | ✅ | `ss -tulpn` on a fresh install: only systemd-resolved (127.0.0.53/54:53 and mDNS 5353 UDP in resolve-only mode, `MulticastDNS=resolve`: it answers nothing) |
| D22 | ⚠️ | sshd installed, disabled; firewalld/nftables/iptables installed, all disabled: no firewall by default (nothing listens, see D21). Secure Boot off in this VM, lockdown `[none]` (the EAC mode sets `lockdown=integrity`) |
| D23 | ✅ | shellcheck 0.10 `-S warning` on 52 shell helpers: only unused variables and two intentional word splits; pyflakes 4.1 on 23 Python helpers + winboot/common/syskit modules: only intentional preload imports |
| D24 | ✅ fixed (D-3, D-7, D-8) | fixed `/tmp` names in root code, a non-atomic config rewrite, glob expansion |
| D3 | ✅ fixed (D-15) | killed the greeter, a user session, the user's KWin (restarted by Plasma itself), systemd-oomd under load (D7); every DelayOS unit and drop-in passes `systemd-analyze verify` (22 units, no output) |
| D25 | ⚠️ partly fixed | fixed: D-6, D-11, D-12. Remaining warnings are upstream/VM: vmwgfx `vmw_kms_fb_create … -22` twice a second at the login screen (KWin on vmwgfx, VM only), kwin_vulkan, irqbalance thermal, piix4_smbus, SRSO microcode, D-Bus service-file names of dolphin/plasma, `org.freedesktop.home1` activation (systemd-homed not installed), `shadow.timer` "timestamp in the future" (see "Not fixed") |
| D27 | ✅ | greeter session PSS, 1 GB VM, reboots interleaved B A B A: 314.3 / 348.9 / 316.1 / 346.9 MB → −33 MB (−9.5 %), 13 → 8 processes; boot userspace 3.07 / 2.70 / 2.80 / 2.73 s (noise) |

## Not fixed (reported)

- **Clock epoch in the future** (D16): `/usr/lib/clock-epoch` = `SOURCE_DATE_EPOCH` of the build, set by hand in
  `build.env` to 2026-12-01 00:00 UTC while the ISO was built about 9 hours earlier. systemd advances the clock to
  it at every boot until NTP corrects it (offline: never). Build process: use the real build time.
- **DNS server down** (D13): every lookup waits ~2 minutes per address family (systemd-resolved; not configurable).
- **No firewall by default** (D22): nothing listens except resolved's local stub and resolve-only mDNS, so there is
  nothing to filter today; firewalld is installed but disabled. A decision for the product, not changed here.
- **`delay-boot-ok`** counts a boot as good after 90 s even when no login screen could be shown (the 512 MB case).
  With D-15 the login screen comes back or a text login is offered; the recovery counter itself (area A) unchanged.
- **Potato tier on 512 MB–1.5 GB keeps Plasma** if the PC had more RAM at its first boot: the Lite session is only
  chosen by `delay-firstboot` once. Plasma did run at 512 MB after D-1 (430 MB in zram), so this was left alone.
- **Upstream/VM journal noise** (D25): vmwgfx `vmw_kms_fb_create -22` at the login screen, kwin_vulkan, irqbalance
  thermal, piix4_smbus, SRSO microcode, D-Bus service-file names, `home1` activation, swap-table "page allocation
  failure" warnings at 512 MB (kernel 7.3 swap clusters; harmless).

## Not verified

- Live ISO at 512 MB with the D-1 fix (needs an ISO build; the same tmpfiles file is in the live image).
- Package-level effect of D-4 (needs a delayos-apps rebuild; `content-pkgs.sh` is not part of the content hash).
- Real hardware: Wi-Fi power save with a real card and battery, S3 on a laptop, an HDD/SD card for D-11.
- `s2idle` resume in VMware (no way to wake a frozen guest through the headless VNC tooling).

---

# 2nd pass (cross-check)

What the first pass missed, found by reading every root-running path and by targeted tests on the same
VM (`aread`, 2026.12.01 install, 1–2 GB, 2 vCPU). Nothing of the first pass was repeated. Commits:
`4a2297c` (clock epoch), `b3d4566` (boot-ok), `d398086` (Lite session), `dee89f4` (firewall),
`5ad9800` (winboot/android helpers), `6e98924` (gaming mode, two users), `1f68099` (temp names).

## Threat model

**Assets.** Root on the PC; the boot chain (ESP, GRUB, recovery loader, firmware boot entries); the
owner's Windows installation (the Windows helper runs what DelayOS asks for); the package database and
keyring; other users' sessions and files.

**Who can attack, and what DelayOS assumes about them.**

| Attacker | Starting point | Must not be able to |
|---|---|---|
| A. Program in the session of an administrator (wheel) | the user's files, D-Bus session, `sudo -n`, `pkexec` without a prompt where an action says `yes` | become root, change the boot chain or run commands in Windows without the password |
| B. A second, non-admin account at the same PC | an active local session (polkit `allow_active`) | do any of the above, or change the first user's session state |
| C. The login screen's user (`sddm`) after a greeter bug | `/var/lib/sddm`, the greeter process | make root write elsewhere |
| D. Somebody who can write the Windows drive (Windows itself, a mounted NTFS) | NTFS content, incl. links and junctions | make the root helper write outside that drive |
| E. The network (LAN and internet) | packets to the PC | reach a service the owner did not open |

Out of scope: physical access with the disk unencrypted, a compromised package repository or mirror
(covered by signatures), the owner running `sudo` on purpose.

**Root entry points, and the rule each one is held to.**

| Entry point | Who may call it | Rule | Checked |
|---|---|---|---|
| `pkexec delay-sys-helper <cmd>` (27 polkit actions, `auth_admin_keep`) | admin password, kept ~5 min per action | fixed commands, validated arguments, arrays only, no shell; pkexec resets the environment (PATH, LD_*, PYTHON*) | read in full; D-2 holds. Within the 5 minutes a session program can repeat the same action (e.g. `install` of another signed repository package) without a prompt: accepted, same as every polkit desktop |
| `pkexec delay-winboot-helper` (`allow_active: yes`) | anybody at the PC | fixed commands, ids by regex, every field of a request normalised, no command started on the Linux side | **D2-1, D2-2 fixed** |
| `pkexec delay-recovery-info` (`yes`) | anybody at the PC | no arguments used, read-only, own PATH | ok |
| `pkexec delay-android-helper init/uninit` (`auth_admin_keep`), `migrate` from a pacman hook | admin / pacman | fixed words; `migrate` reads users' files | **D2-3 fixed** |
| `pkexec delay-eac` (`auth_admin_keep`, any arguments) | admin | argparse, no path arguments from the caller | ok |
| `sudo -n delay-gamemode-root on/off/game-start/game-end` (wheel, NOPASSWD) | attacker A | fixed words; `secure_path` (checked in the VM: `/usr/local/sbin:/usr/local/bin:/usr/bin`, all root-owned, so `#!/usr/bin/env bash` and the unqualified commands inside cannot be redirected); `env_reset`; state only under root-owned `/run/delay-gamemode` | ok; **D2-4 fixed** (not a privilege issue) |
| polkit rule: start/stop `waydroid-container.service` | active local user | one unit, two verbs | ok |
| systemd units (hwtier, render-detect, firstboot, greeter-watch, boot-ok, snapshot-*, flatpak-prune, cups drop-in, grub-btrfs) | boot | read only root-owned files, write only root-owned directories | **D2-5** (firstboot wrote into `/var/lib/sddm` through whatever was there) fixed |
| udev `RUN` (audio-pm, wifi-pm, zram, usb-hid, writeback, hdparm) | kernel events | kernel-provided names only (`%k`, `%p`) | ok |
| pacman hooks (os-release, plymouth, grub-ko, lockscreen, pycache, wine-fonts, android, sb-kernel, locale-gen) | pacman | system paths only | ok except D2-3 |
| root tools run by an admin (`delay-deploy`, `delay-sysfiles`, `delay-snapshot`, `delay-edition`, `delay-kprofile`) | admin | no predictable names in world-writable directories | **D2-6, D2-7 fixed** (first pass D-3 fixed three others) |
| network | attacker E | nothing listens by default; inbound filter | **firewall added** (below) |

No DelayOS system D-Bus service exists (nothing to check for caller identity); no setuid file is shipped.

**Residual risks, accepted or for a decision.**
- The first user is in group `docker`. Docker is not running by default; once the owner enables it
  (`enable-service docker.service`, admin password), every program of that user is root-equivalent. This is
  Docker's own model; a note in the Store's Docker entry would be honest.
- `allow_active: yes` for `delay-winboot-helper arm` means any local account can make the next start go to
  Windows once and start a curated or Windows-reported game there. Kept (it is the feature); custom entries
  now need an administrator (D2-1).
- `org.delayos.syshelper.recovery` (the generic `recovery SUB` form) shares one action for harmless and
  destructive subcommands; the apps use the flat names (`recovery-reset`, …), each with its own action. The
  generic action could be removed.
- Secure Boot off in the default install; the recovery loader `recovery.efi` is unsigned (docs/ko/recovery.md).

## Bugs (2nd pass)

| # | Sev. | Bug | Root cause | Fix | Retest |
|---|---|---|---|---|---|
| D2-1 | medium, **security** | Any local account (no password, also one without admin rights) could run a command of its choice in the owner's Windows: an entry in its own `~/.config/delayos/winboot-games.json` (`type: exe`, `C:\Windows\System32\cmd.exe`, free arguments), then `pkexec delay-winboot-helper arm <id>`; the Windows helper starts it at the next start, which `arm` also redirects to Windows | the helper treats the caller's own list like the curated one; the polkit action is `yes` for every active user | `arm` of a game with source `custom` needs root or membership of `wheel` (`PKEXEC_UID`); curated and Windows-reported games unchanged; message `custom_admin` | unit level in the VM: `caller_is_admin` root/wheel true, non-wheel false, no `PKEXEC_UID` false. Not end to end: the VM has no Windows (`arm` stops at `no_windows` before the check) |
| D2-2 | low, **security** | The helper wrote as root through links on the Windows drive: `C:\DelayOS-연동`, `ProgramData\DelayOS\winboot` or `request.json.tmp` as an NTFS link/junction (ntfs-3g shows them as symbolic links, also ones leading out of the volume) sent the installer files or the request to any directory | `os.makedirs` + `shutil.copyfile` + `open()` follow links (the first pass's `lstat` fix covered the icon copy only) | directories made component by component, a link on the way is refused (`link`); link files at the target names are removed, not written through | VM: link at `ProgramData` and at the folder → refused, nothing created in `/etc`; `request.json.tmp` → `/etc/passwd`: file intact, request written |
| D2-3 | low, **security** (denial of service) | A user could stop every package update: a FIFO at `~/.config/delayos/android.json` made `delay-android-helper migrate` (pacman hook, root) wait in `grep` for ever | root read a user-owned path without checking what it is | regular file only, no link, `timeout 5` | VM: FIFO in place → migrate returns at once (was: hangs) |
| D2-4 | medium | Two people logged in (user switching): the second person's login ended the first one's gaming mode (CPU boost off, paused timers and irqbalance started again) while their pill still said 켜짐; the first one's "off" did the same to the second; one user's game ending ended the boost under the other user's running game | one `toggle` and one `game` flag for the whole PC in `/run/delay-gamemode`; the status check at login takes a toggle without an own state file for a leftover and sends `off` | flags per user (`toggle.UID`, `game.UID`); a toggle counts while its owner's session has gaming mode on; the boost goes when the last one is gone | VM, two users: old → `boost: off` after the second user's status call; new → on until both are off, and off when the remaining one switches off after the other session vanished |
| D2-5 | low, **security** (hardening) | `delay-firstboot` (root, every boot) appended to and rewrote `/var/lib/sddm/state.conf`, a directory owned by the login screen's user: a link there made root append to another file | `>>` follows links | a link is removed first | code path exercised in the session tests below |
| D2-6 | medium, **security** | `delay-deploy` (recovery create/install, `delay-deploy boot`) built the recovery loader from `/tmp/delay-re-grub.cfg`: a file planted there by a user is not overwritten by root (`fs.protected_regular`), the failed write went unnoticed, and `grub-mkstandalone` built the planted GRUB configuration into `EFI/DelayOS/recovery.efi` (kernel and command line of the attacker's choice at the next start of the recovery loader) | fixed name in a world-writable directory (same class as D-3) | `mktemp` | `bash -n`; not run (the VM has no recovery partition) |
| D2-7 | low, **security** | `delay-sysfiles` (repair) used `/var/tmp/delay-sysfiles-db.<pid>` as the database directory of a root pacman; `mkdir -p` accepts a directory somebody else made. The directory was also left behind whenever the sync failed | predictable name; no clean-up on failure | `mktemp -d` (mode 755: pacman downloads as its own user — a first version with 700 failed with "permission denied", caught in the retest), removed on failure | VM: `delay-sysfiles repair` reinstalled 3 packages, no directory left in `/var/tmp` |
| D2-8 | low | A PC that lost RAM kept Plasma, one that got more RAM kept the Lite session for good; the first boot also wrote `zram-size = ram * 2` into `/etc`, which stayed after a RAM upgrade (32 GB of zram on a 16 GB PC) | decided once, under the first-boot stamp | every boot (below); the zram file is no longer written (the packaged default already gives 2× below 1.5 GB) and an old one with exactly that content is removed | see "Lite session" |
| D2-9 | low | Clock epoch in the future (first pass, D16) | `mkarchiso` sets `/usr/lib/clock-epoch` to `SOURCE_DATE_EPOCH` | see "Clock epoch" | order checked in the mkarchiso of the current archiso package; no ISO build in this round |
| D2-10 | low | A boot whose login screen never appeared counted as a good start (first pass, open item) | `delay-boot-ok` only asked whether `sddm.service` is active | see "delay-boot-ok" | VM, see below |

## Decisions and measurements

**Clock epoch.** `build.sh` adds one line to the `customize_airootfs.sh` step (it runs after mkarchiso's
`_make_version`, which is where the file is touched; checked in mkarchiso's source): the mtime becomes the
real time of the build. `SOURCE_DATE_EPOCH` still names the ISO and dates everything else, so the rest is
as reproducible as before; `DELAYOS_CLOCK_EPOCH=<seconds>` reproduces the file too (never later than now).
After mkarchiso, `build.sh` stops if the image's epoch is in the future. The recovery image gets the same
(it has no time synchronisation at all). Installed 2026.12.01 systems heal by themselves once real time
passes 2026-12-01 00:00 UTC. Clock jumps and snapshots: clock +3 days, snapshot, −3 days, snapshot, −2 days,
snapshot: all three listed by `delay-snapshot` and snapper with their (odd) dates, `daily` and
snapper-cleanup run without errors, nothing lost; a forward jump fires the daily snapshot timer once.

**Firewall: on by default, nftables, no daemon** (`delay-firewall.service`, `/usr/lib/delayos/firewall.nft`).
Not firewalld: it is a resident Python service (memory, start time) for a rule set that never changes.
One table of its own (`inet delay_fw`), inbound only, pulled in by a NetworkManager drop-in (installed
systems get it with the package update; no enable link needed).
- In: loopback, answers (conntrack), ICMP/ICMPv6, DHCP, the PC's own virtual networks (`waydroid0`,
  `docker0`, `br-*`, `podman*`, `virbr*`, LXC bridges), broadcast/multicast discovery (mDNS, SSDP, LAN game
  announcements), and TCP/UDP ports ≥ 1024 **when the packet was sent to a private address** (the PC is
  behind a router, so only the home network or a port the owner forwarded can arrive): LAN games, Steam
  Remote Play / in-home streaming (27031–27037), Steam LAN transfers (27040), KDE Connect (1714–1764),
  Sunshine. IPv6: the same ports from link-local and ULA sources.
- Dropped: every port below 1024 (SSH, SMB, CUPS, web servers) from anywhere; everything sent to a public
  address of the PC (direct modem, campus network, IPv6 without a router firewall).
- Open something: `/etc/delay/firewall.d/NAME.nft` (`add rule inet delay_fw input tcp dport 22 accept`),
  `systemctl reload delay-firewall`. Off: `systemctl mask --now delay-firewall` or `delay.firewall=off`.
  It does not start when firewalld, ufw or nftables.service is enabled.
- Not affected: outgoing traffic, UPnP/hole-punched game hosting (answers and private-address ports),
  Docker's published ports (forwarded, not input), Distrobox (host network).

| Test (VM, network namespace as the peer) | Expected | Result |
|---|---|---|
| private destination, tcp 8022 / 27036 / 1716 | open | open |
| private destination, tcp 22 / 631 | blocked | blocked |
| public destination (203.0.113.1), tcp 8022 / 22 | blocked | blocked |
| IPv6 global source, tcp 8022 | blocked | blocked |
| IPv6 link-local source, tcp 8022 / 22 | open / blocked | open / blocked |
| bridge named `waydroid0`, tcp 53 and 22 (container → host) | open | open |
| UDP broadcast to 27036 (Steam discovery) | received | received |
| outbound HTTPS, DNS | work | work |
| own rule file for port 22, reload, remove, reload | rule there / gone | 1 / 0 |
| firewall stopped (control), public destination tcp 22 | open | open |

Cost, interleaved A/B (off, on) ×3: ping to the gateway avg 0.067/0.045/0.048 ms off, 0.057/0.041/0.050 ms on
(noise); UDP round trip over loopback (2 packets, Python ping-pong, best of 5×60 000) 5.72/5.80/5.69 µs off,
6.26/6.46/6.41 µs on: **+0.3 µs of CPU per packet**, which is the netfilter hook plus connection tracking
(at 128 packets/s of a game: 40 µs per second). "notrack" for loopback was measured too and is no cheaper
(6.69/6.48/6.51 µs), so it is not used. Once at boot: 139 ms for the unit (1 GB, 2 vCPU; loads nf_tables
and nf_conntrack, in parallel with the rest; active 1.1 s before NetworkManager). Memory: no process.
Not zero on loopback, so this is the owner's call if every 0.3 µs counts: `delay.firewall=off`.

**delay-boot-ok.** Minimal change in `cmd_boot_ok` (`delay-recovery-ctl`) only; GRUB side untouched.
`delay-greeter-watch` writes `/run/delay/login-watch` (this boot is watched) and `/run/delay/login-seen`
(a login screen or a session is up; removed when it has to restart SDDM or gives up). `boot-ok` (the 90 s
timer and the shutdown hook) skips the boot when the watch is there and saw neither. Without the watch
(masked, another display manager) nothing changes. VM, with a stand-in recovery partition (loop device):
greeter up → `delay_boot_ok=1 tries=0`; greeter killed until the watch gives up → both calls print
"로그인 화면이 뜨지 않아…" and the counter stays `0 / 2`; SDDM restarted by hand → counted again.

**Lite session.** `delay-firstboot` decides at every boot from the same RAM figure as the tier: below
1.5 GB the Lite session is preselected (SDDM state file + `20-lite.conf`), otherwise Plasma. The person's
choice wins: SDDM writes the session of every login to its state file, so a session there that is not the
one the script chose last (`/var/lib/delay/session-auto`) was picked by hand and is kept until they pick
the automatic one again. Real boots: 951 MB → "preselected session: lite", 1957 MB → "plasma". Cases run by
hand: user picks Lite on 2 GB → kept; RAM 900 MB → lite; user picks Plasma there → kept (twice); picks Lite
again, RAM back → plasma; an installation from before (no `session-auto`, old `20-lite.conf`) with 2 GB →
plasma; the old zram file → removed.

## Robustness (2nd pass)

| Test | Result |
|---|---|
| 3 KB of random bytes in `kwinrc`, `kdeglobals`, `plasma-org.kde.plasma.desktop-appletsrc`, `plasmashellrc`, `delayosrc`, `kwinoutputconfig.json`, every file under `~/.config/delayos` and `~/.local/state/delayos`, then a new login | ✅ KWin and plasmashell start, top bar, dock and wallpaper as on a fresh account (screenshot); the Welcome app opens again (its "done" flag was in `delayosrc`). `delay-perfmode get/set saver/minimal/normal`, `delay-gamemode on/off/status`, Settings, Store, Task Manager, Files, Android, Windows 전환, game controls, Drivers: all rc 0, no traceback. Cosmetic: `delay-perfmode set` prints awk "invalid multibyte data" warnings on stderr for the binary `kwinrc` |
| `/tmp` full (tmpfs at 4 MB, 100 %), new login | ✅ login works, same tool and app list all rc 0; `tools-mirrors` stops with "No space left on device", `tools-verify` and a snapshot work |
| `/home` on a full disk at login | covered by the first pass (D10/D11: same btrfs) |
| Locale `en_US.UTF-8` (system + user), new login | ✅ session up with `LANG=en_US.UTF-8`, same tool and app list all rc 0; root tools under `LANG=en_US`/`C` fine (they set `LC_ALL=C` where they parse). The DelayOS UI and the login screen stay Korean (no English strings shipped): by design, not a failure |
| Two users | D2-4 (fixed). Performance mode is per user (own config and state files); the power profile itself is one for the PC, as on every desktop |
| Snapshot description with `' " $( ) } < > &` and Hangul | ✅ `info.xml` valid, `grub-btrfs.cfg` passes `grub-script-check`; the GRUB submenu shows `&lt;`/`&amp;` literally (grub-btrfs does not unescape XML; cosmetic) |

One unexplained event: after 1 of 6 `systemctl restart sddm` with a session open (right after `/tmp` had
been full and was enlarged again), the autologin session ended within one second ("sddm-helper exited
with 4") and SDDM showed the login screen instead; the next restart logged in normally. Probably the
restart racing the old user manager's shutdown (a test artefact); not reproduced. The host's RAM settings
changed recently, so it is noted here.

## Not verified (2nd pass)

- An ISO build with the new clock epoch (no ISO builds in this round); the order in mkarchiso was read, and
  `build.sh` now fails loudly if the result is wrong.
- D2-1 end to end and D2-6 (no Windows and no recovery partition in the VM).
- The firewall on real hardware and with real Steam Remote Play, KDE Connect, a running Waydroid and Docker
  (tested at the rule level with listeners, a namespace peer and bridges of the same names); IPv6 on a real
  dual-stack LAN; boot-time effect on a hard disk.
- Two users with two real graphical sessions (the second user was a lingering session without a
  compositor; the root helper's state is what was tested).
- A settings switch for the firewall (설정 › 시스템 › 도구) does not exist yet: `tools-service` knows no
  firewall entry. Handed to the Settings owner.
- VM `aread` is left soft-stopped with the firewall files installed by hand, the other changed helpers back
  at their packaged versions (`delay-sysfiles repair`), and a leftover account `test2`.
