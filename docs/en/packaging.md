# DelayOS package repository

DelayOS runs its own pacman repository. It distributes the kernel, DelayOS-specific components (shell, apps, settings, branding), Proton, and core packages rebuilt per CPU level. An installed PC receives DelayOS's own updates with just `pacman -Syu`.

The build machine is a single VM (8 vCPUs, 10 GB RAM). It is not a build farm, so it does not rebuild all of Arch (over 1000 packages). The only things built directly are those listed under "What is built" below; everything else uses the packages from the Arch repositories as they are.

## Repository layout

| Repository | GitHub release tag | Package architecture | Compile target | Contents |
|---|---|---|---|---|
| `[delayos]` | `repo-delayos` | `x86_64`, `any` | `-march=x86-64` | `linux-delayos`, `pahole`, `delayos-*`, `proton-delayos`, `delayos-sb-general` |
| `[delayos-v3]` | `repo-delayos-v3` | `x86_64_v3` | `-march=x86-64-v3` | selected rebuilds, `linux-delayos-v3` |
| `[delayos-v4]` | `repo-delayos-v4` | `x86_64_v4` | `-march=x86-64-v4` | selected rebuilds, `linux-delayos-v4` |
| `[delayos-znver4]` | `repo-delayos-znver4` | `x86_64_v4` | `-march=znver4` | selected rebuilds, `linux-delayos-znver4` |

The order in `/etc/pacman.conf` is the level repository, `[delayos]`, `[core]`, `[extra]`, `[multilib]`. pacman takes a package from the first repository in which it finds it, so the repository listed higher wins.

```ini
# >>> DelayOS CPU-optimized repositories (managed by delay-cpu-opt, do not edit) >>>
[delayos-v3]
Include = /etc/pacman.d/delayos-mirrorlist
# <<< DelayOS CPU-optimized repositories <<<

# >>> DelayOS repository (managed by delay-cpu-opt, do not edit) >>>
[delayos]
Include = /etc/pacman.d/delayos-mirrorlist
# <<< DelayOS repository <<<
```

`/etc/pacman.d/delayos-mirrorlist` (package `delayos-mirrorlist`) is a single line.

```
Server = https://github.com/delayoslinux/delayos/releases/download/repo-$repo
```

### Hosting: GitHub Releases

One repository is one release. The release attachments are `*.pkg.tar.zst`, `*.pkg.tar.zst.sig`, `<repository>.db`, `<repository>.db.sig`, `<repository>.files`, and `<repository>.files.sig`. pacman appends the file name to the `Server` address to download it, and follows the redirect GitHub issues to its storage server.

GitHub Pages was not used because of its size limits. Pages allows 1 GB for the whole site and 100 MB per file, and a single kernel package already exceeds 100 MB. The Releases limits are as follows, and `tools/repo-publish.sh` checks them before uploading.

- 2 GiB per attachment. The largest package right now is `proton-delayos` (about 400 MB).
- 1000 attachments per release. Each package has 2 files, so a repository holds up to about 490.
- Only `A-Za-z0-9._-` remain in file names. GitHub replaces other characters with `.` (`pahole-1:1.32-2` → `pahole-1.1.32-2`). So when adding to the pool, the file name is first converted by the same rule and that name is recorded in the DB. If the name GitHub stored after the upload differs, publishing stops.

Releases are created with `make_latest: false` so that the ISO release stays "Latest".

### Signing

The repository key is a third key, separate from the two sets of Secure Boot keys.

- `tools/make-delayos-repo-key.sh [OUTDIR]` creates it: a certify-only primary key (ed25519, no expiry) and a signing subkey (3 years). What users' PCs trust is the primary key's fingerprint, so the subkey can be replaced without touching trust.
- The private keys exist only outside the repository (`OUTDIR`). `delayos-repo-master.asc` is moved offline, and the build VM holds `delayos-repo-signing.asc` (subkey only).
- Only the public key goes into the repository: `packages/delayos-keyring/delayos.gpg`, `delayos-trusted`, `delayos-revoked`. The `delayos-keyring` package installs these files into `/usr/share/pacman/keyrings/` and runs `pacman-key --populate delayos`.
- `tools/repo-publish.sh` receives the key file path (`DELAYOS_REPO_KEY`) and the token (`GITHUB_TOKEN`) through environment variables at run time. The key is put in a temporary GnuPG home on tmpfs and deleted when done. If the fingerprint of the imported key differs from `delayos-trusted`, it does not sign.
- A detached signature (`.sig`) is made for each package, and the DB and files DB are signed too. Clients verify with the pacman default `SigLevel = Required DatabaseOptional`.

## What is built

### 1. DelayOS itself (`[delayos]`, architecture `any`)

Previously all DelayOS-specific files were baked into the ISO's `airootfs` and did not change after installation. Now they are packages.

| Package | Contents |
|---|---|
| `delayos-settings-base` | sysctl, udev, zram, systemd limits, modprobe, `delay-cpu-opt`, `delay-gamemode`, `delay-gpu-setup`, `delay-steam-compat`, `delay-eac` |
| `delayos-branding` | logo, `os-release`, Plymouth, SDDM theme, wallpapers, `delayfetch` |
| `delayos-shell` | Plasmoids, `DelayShell`/`DelayUI` QML, look-and-feel, window decorations, color schemes, the `DelayOS` icon theme, KDE defaults (`/etc/xdg`, `/etc/skel/.config`) |
| `delayos-apps` | PySide6 apps (Settings, Store, Task Manager, File Explorer, Notepad, Calculator, etc.) and `delay-sys-helper` |
| `delayos-delaystrap` | DelayStrap (Roblox launcher). Not in the image and not a dependency of `delayos-desktop`: the Delay Store installs and removes it |
| `delayos-winsetup` | Secure Boot chain (`delay-winsetup`, kernel hook), upkeep of an older hidden Windows; replaces `delayos-winboot` and cleans up after the removed "Windows switch" (round 17) |
| `delayos-keyring` | The repository's public key |
| `delayos-mirrorlist` | `/etc/pacman.d/delayos-mirrorlist` |
| `delayos-desktop` | Meta package that depends on all of the above |

**No files were moved.** All work streams keep editing in `profile/airootfs/<final path>` as before. Each package's `packages/delayos-<name>/files.list` lists its own files, and the PKGBUILD copies from the tree according to that list (`tools/content-pkgs.sh`). The same file does not exist in two places.

- List format: one airootfs-relative path per line. A path ending in `/` includes everything below it, globs are allowed, and a leading `!` excludes.
- `packages/delayos-live-only.list`: files used only by the live ISO and the installer (Calamares configuration, live auto-login, `delay-postinstall`, etc.). They are not put into a package.
- `tools/content-pkgs.sh check`: verifies that every file belongs to exactly one package or to live-only. **When you add a file to `airootfs`, use this command to check that it is covered by the right `files.list`.** If it is in none, the build stops (to prevent files that never get updated).
- Execute permissions are read from `file_permissions` in `profile/profiledef.sh`, as before. `/usr/bin` and `/usr/local/bin` are always 755.
- User-editable `/etc` files automatically go into `backup=()` (edited files are kept and new ones come as `.pacnew`). pacman hooks, systemd units, sudoers, autostart entries, and `/etc/skel` are excluded.
- The version is the build time (`2026.11.26.0909`). A package whose content hash is unchanged is not rebuilt, so users receive only the packages that changed.
- Python bytecode is included in the packages (checked-hash).

**ISO build:** `build.sh` builds the same packages with `tools/repo-build.sh --no-chroot content` **in the publishing pool (`$DELAYOS_REPO_STATE`, default `/var/lib/delayos-repo`)** and puts them in the local repository (a package whose content is unchanged uses the version already in the repository. When each build used its own separate pool, only the ISO got the new version and `pacman -Syu` on installed PCs warned "local is newer". A changed package is newer than the repository until `repo-publish.sh` is run, so publish right after building the ISO), then removes the files the packages own, and their `file_permissions` entries, from the assembled profile's `airootfs` (`content-pkgs.sh strip`). The package names are in `packages.x86_64`, so pacstrap installs them. If the repository key is missing, `delayos-keyring` and `delayos-desktop` are left out with a warning. In that case the installed system does not use `[delayos]`.

**Installed system:** Calamares copies the live image, so the pacman DB is carried over too and the files become owned by packages. `delay-postinstall` calls `delay-cpu-opt repo-setup` to put the `[delayos]` block above `[core]` (only when the keyring and mirror list are present).

**PCs installed from an older ISO:** the files are not owned by packages, so overwriting must be allowed the first time.

```bash
sudo pacman -U delayos-keyring-*.pkg.tar.zst delayos-mirrorlist-*.pkg.tar.zst   # files downloaded from the repo-delayos release
sudo delay-cpu-opt repo-setup
sudo pacman -Sy --overwrite '*' delayos-desktop
```

### 2. Kernel

Four packages are built from the single `kernel/linux-delayos/PKGBUILD`. Only two values change: `_pkgsuffix` and `_processor_opt`.

| Package | Repository | `_processor_opt` |
|---|---|---|
| `linux-delayos` | `[delayos]` | `generic_v1` |
| `linux-delayos-v3` | `[delayos-v3]` | `generic_v3` |
| `linux-delayos-v4` | `[delayos-v4]` | `generic_v4` |
| `linux-delayos-znver4` | `[delayos-znver4]` | `zen4` |

Because the names differ, `linux-delayos` (for all x86-64) always stays installed as a fallback entry in GRUB. The per-level kernel is selected with `delay-cpu-opt kernel install`. Matching the kernel to the CPU level typically gains only about 1% in frame rate, so the v4 and znver4 kernels may be built only when build time is to spare.

**Source and patches (from 7.3.6-3):** The DelayOS kernel downloads the official stable release from kernel.org (`linux-7.3.6.tar.xz`), verifies it with the kernel.org PGP signature (`.tar.sign`, keys of Linus Torvalds and Greg Kroah-Hartman, `kernel/pgp-keys/`), and then applies only the patches below. The build options and the PKGBUILD structure are DelayOS's own. All patches keep the original authors' headers (author, sign-off) unchanged.

| Patch | Source (pinned) | What it does |
|---|---|---|
| `0001-more-ISA-levels-and-uarches-for-kernel-7.3.patch` | graysky2/kernel_compiler_patch `a814e64f` (the 6.16+ patch ported to 7.3. Five options used only on 32-bit are left as in 7.3 to avoid a Kconfig circular dependency) | Selection of the x86-64-v2/v3 levels and CPU families such as Zen 4 (`X86_64_VERSION`, `MZEN4`) |
| `0002-x86-Kconfig.cpu-allow-x86-64-v4.patch` | DelayOS | Allows `X86_64_VERSION=4` (for `linux-delayos-v4`) |
| BORE `0001-linux7.3-rc2-bore-7.0.0.patch` | firelzrd/bore-scheduler `575c13bd`, stable | BORE scheduler 7.0.0 (`CONFIG_SCHED_BORE`, `/proc/sys/kernel/sched_bore`) |
| `0003-tcp-bbr3-google-bbr-v3-2026-09-16-01.patch` | google/bbr branch `bbr-v3-2026-09-16-01` (14 commits, `git format-patch`) | TCP BBRv3 (`tcp_bbr3`, named `bbr3`) |
| `0004-tcp-DEFAULT_BBR3-sets-DEFAULT_TCP_CONG.patch` | DelayOS | Makes `CONFIG_DEFAULT_BBR3` set the default to `"bbr3"` (one line missing from Google's patch) |
| `0005-drm-gud-build-gud_connector-with-O2.patch` | DelayOS | Under -O3 a false-positive FORTIFY check in `gud_connector.c` stops the link, so only this file is built with -O2 |
| `0006-rust-Allow-BTF-generation-with-Rust-LTO.patch` | DelayOS (its own; keeps RUST with Clang LTO + BTF) | Allows `CONFIG_RUST` to be enabled on a ThinLTO + BTF kernel (needs DelayOS's pahole build in `packages/pahole`, which is Arch's pahole plus Alan Derk's upstream dwarf_loader patches). Without it, the Rust drivers (the binder for Waydroid, nova-core) and the DRM panic QR code are missing |
| `0007-kbuild-rust-support-stabilized-Cprofile-sample-use.patch` | mainline `1178120c3bed` (Miguel Ojeda, targeted at 7.3.x stable, not yet in 7.3.6) | Fixes the AutoFDO profile build stopping at the Rust stage because `-Zprofile-sample-use` became `-Cprofile-sample-use` starting with rustc 1.100 |

-O3 is passed without a patch, as `KCFLAGS=-O3 KRUSTFLAGS=-Copt-level=3` (appended after the kernel's -O2). sched-ext, ntsync, futex2 (Wine/Proton), MGLRU, and amd-pstate are in the 7.3 mainline, so no patch is needed. After rewriting the configuration, `prepare()` checks the options DelayOS expects (BORE, sched-ext, 1000 Hz, full preemption, full LTO, BBRv3 as default, zstd modules, module signing, lockdown not enforced, `-delayos` at the end of `uname -r`, default host name `delayos`) and stops the build if any one is missing.

The kernel headers package `linux-delayos-headers` handles DKMS on the Clang kernel (nvidia-open and others): it turns four kbuild `-Werror` flags (unknown-warning-option, unused-command-line-argument, strict-prototypes, incompatible-pointer-types) into warnings for external modules, so no kernel patch is needed for this.

DelayOS's choices for other options and patches:

| Option or patch | Choice | Reason |
|---|---|---|
| BORE | Kept (original: firelzrd) | DelayOS's default scheduler |
| BBRv3 (`7.3/bbr3` port) | Kept (original: google/bbr) | Default congestion control. BBRv3 is a separate module named `bbr3`, so the earlier setting `DEFAULT_TCP_CONG="bbr"` was actually BBRv1. Now `bbr3` is the default and the sysctl is also `bbr3` |
| x86-64 ISA/Zen 4 options (`arch/x86: Add x86_64 ISA and Zen4…`) | Kept (original: graysky) | v3/v4/znver4 packages |
| `-O3` Kconfig (`Restore CONFIG_OPTIMIZE_FOR_PERFORMANCE_O3`) | Replaced | Same result with `KCFLAGS`/`KRUSTFLAGS` |
| Extra kernel tuning bundle (EEVDF tuning, swappiness 100, readahead 256K, compaction/watermark boost off, THP background reclaim, lru-gen working-set protection, split-lock mitigation off, BFQ/mq-deadline default) | Excluded | BORE replaces the EEVDF tuning, and for most of the rest DelayOS's sysctl, tmpfiles, and udev rules already provide the same values (`vm.swappiness`, `vm.compaction_proactiveness=0`, `vm.watermark_boost_factor=0`, `lru_gen/min_ttl_ms=1000`, `kernel.split_lock_mitigate=0`, `60-ioschedulers.rules`). The readahead size and THP background reclaim are the mainline defaults |
| ADIOS I/O scheduler | Excluded | DelayOS's udev rules use only bfq/mq-deadline/kyber |
| ACS override | Excluded | VFIO passthrough is not used, and the EAC kernel has it off anyway |
| v4l2loopback, VHBA built in | Replaced / excluded | v4l2loopback is in the image as `linux-delayos-v4l2loopback` (OBS virtual camera, built with the kernel like `-nvidia-open` and `-xpadneo`). For VHBA use `vhba-module-dkms` if needed |
| Unprivileged user namespace sysctl, removal of the PREEMPT_RT EXPERT dependency, extra Kconfig.hz frequencies, GCC SMS, LLVM machine pipeliner, branch hints, `list` always_inline, evdev call_rcu, TSC directsync, AMD bus master check, Intel remapped NVMe, swap readahead off | Excluded | The mainline default behavior is sufficient, or they are options DelayOS does not use |
| NVIDIA open-module fixes | Kept as local files with their original authors (both kernels) | For the nvidia-open modules built inside the package. There is no r8125 module any more: mainline r8169 drives RTL8125/8126 |
| `misc/nvidia/*`, `misc/r8125/0001-Remove-rtltool.patch` | Kept (`misc/nvidia` in both kernels, r8125 in `linux-delayos-eac` only) | For the nvidia-open and r8125 modules built inside the package |

**Kernel profiles (AutoFDO / Propeller):** A profile-guided build in which Clang lays out and inlines kernel code according to the paths actually executed (see https://docs.kernel.org/dev-tools/autofdo.html).

1. **Collecting the profile (real PC):** `sudo tools/profile/delay-kprofile [-m 10..20]`. It first checks that branch recording works (AMD Zen 4/5 LBRv2, Zen 3 BRS, Intel LBR) (`--check`), then records only kernel samples (`:k`) system-wide during normal use and gaming. The result folder (`~/delay-kprofile-<date>`; on a live USB, an attached writable USB) contains `perf.data.zst`, the kernel version (`kernel-release.txt`), the build ID, and the events used. It cannot be used in a virtual machine because there is no branch recording (checked on VMware vPMU: cycle sampling works, but `perf record -b` fails).
2. **Keeping vmlinux:** A profile can be converted only with **the vmlinux, with debug info, of the very kernel that PC ran**. `build.sh` and `repo-build.sh kernel` build every kernel (regular, per-level, EAC) with `_build_debug=yes` and keep `linux-delayos-dbg` (`/usr/src/debug/linux-delayos/vmlinux`) separately, not putting it in the ISO/repository: `build.sh` keeps it in `$WORK/../kernel-dbg/` (on the build VM, `/mnt/work/kernel-dbg/`), and `repo-build.sh` in `$DELAYOS_REPO_STATE/kernel-dbg/`. Do not delete these files. 7.3.6-3 was not kept (the vmlinux in the headers package is stripped and `src/` was deleted after the build). To use a 7.3.6-3 profile, do one more `_build_debug=yes` build with the same PKGBUILD and the same toolchain (clang 23.1.5, rust 1.100, pahole 1:1.32-2) to recreate the vmlinux (the code addresses must be identical, so verify by address rather than by the build ID from `perf buildid-list`).
3. **Creating the AutoFDO profile (build machine):**
   ```
   zstd -d perf.data.zst
   llvm-profgen --kernel --binary=vmlinux --perfdata=perf.data -o kernel.afdo
   ```
   `llvm-profgen` (llvm package) accepts only perf.data that has branch recording (`-b`). Samples without branch recording (virtual machine) are rejected with "Invalid perf script input".
   `--perfdata` needs `perf` on the build machine ("Perf not found" without it). Without it, unpack the recording on the PC that made it, `perf script --show-mmap-events -F ip,brstack -i perf.data > perf.script`, and convert with `--perfscript=perf.script` (done this way on 12-25: 1,666 functions from a 10-minute recording, 1.16 MB).
4. **AutoFDO kernel build:** put `kernel.afdo` in `kernel/linux-delayos/` and run `_autofdo=yes _autofdo_profile_name=kernel.afdo makepkg -s` (`CONFIG_AUTOFDO_CLANG`, `CLANG_AUTOFDO_PROFILE`). Collecting the next profile from this AutoFDO kernel is more accurate. The option entered the PKGBUILD on 12-25 (before that it existed only in this document). That day's test build (znver4 + profile) was made by calling `make` directly; the `_autofdo=yes makepkg` path itself has not been run to the end yet. With a profile the `max96717` driver fails a compile-time check (`field_prep`), so the PKGBUILD builds that one file without the profile.
   **Measured (12-25, 7800X3D / RTX 4060, Cyberpunk 2077 built-in benchmark at 1080p, three runs each right after boot):** regular kernel 94.21 / 93.42 / 93.74 fps, znver4 + AutoFDO 94.35 / 94.60 / 93.19 fps. The means differ by 0.26 fps, less than the run-to-run spread (1.4 fps): no gain confirmed. The benchmark runs at 99% GPU load; a CPU-bound case was not measured.
5. **Propeller (optional, the step after AutoFDO; not in the PKGBUILD yet: the `_propeller` options below are a plan):** build the AutoFDO kernel with `_propeller=yes`, boot it, and convert the collected perf.data with Google's `create_llvm_prof` (https://github.com/google/autofdo, no official Arch package: build from source).
   ```
   create_llvm_prof --binary=vmlinux --profile=perf.data --format=propeller \
     --propeller_output_module_name --out=propeller_cc_profile.txt --propeller_symorder=propeller_ld_profile.txt
   ```
   Put the two files next to the PKGBUILD and run `_autofdo=yes _autofdo_profile_name=kernel.afdo _propeller=yes _propeller_profiles=yes makepkg -s`.
6. Confirm the gain by measuring the before/after-profile kernels A/B on the same PC (adopt only if it exceeds the measurement error), and rebuild all levels (v3/v4/znver4) and `delayos-sb-general` together.

**Secure Boot:** `delayos-sb-general` contains an image that signs a specific `linux-delayos` build. Therefore this package depends on `linux-delayos=<that version>`, and `repo-build.sh kernel` builds the two together if the general Secure Boot key (`$DELAYOS_KEYS`) is present. `repo-publish.sh` does not publish if the two versions in the pool do not match. If only the kernel is published without the key, pacman refuses the kernel upgrade on PCs with `delayos-sb-general` installed (the safer side compared with being unbootable).

Do not recompile already-built kernel packages (`DelayOS-vm/out/kernels/`); put them into the pool with `repo-build.sh import`. It finds the repository by name. The regular `linux-delayos` and `pahole` are put in the same way from the files the ISO build produced (`/home/delaybuilder/linux-delayos/`, `/home/delaybuilder/pahole/`). To build directly on the host without a chroot (the same way as the former `kbuild.sh`), use `repo-build.sh --no-chroot --level v3,v4,znver4 kernel`.

**Rebuilding the ISO on a new build machine:** On a machine without kernel packages (a new VM, a deleted work disk), `build.sh` does not recompile the kernel but downloads and uses `linux-delayos`, `linux-delayos-headers`, its ready-built modules (`-nvidia-open`, `-xpadneo`, `-v4l2loopback`) and `pahole` from the published `[delayos]` repository (`tools/repo-fetch.sh`: verifies the SHA-256 in the repository DB and the repository key signature). If the published `delayos-sb-general` was made from exactly that kernel image (same version and same SHA-256 of the unsigned image), it is used as it is, so an ISO that boots under Secure Boot can be rebuilt **without the Secure Boot signing key**. The default (`DELAYOS_KERNEL_FROM_REPO=auto`) downloads only when the repository version equals `kernel/linux-delayos/PKGBUILD`; `=1` uses the published version even if the PKGBUILD is ahead; `=0` always compiles. `DELAYOS_SBG_FROM_REPO=0` always re-signs with this machine's key.

**Modules built with the kernel (round 18):** `linux-delayos` (and each CPU-level build) also produces `<kernel>-nvidia-open`, `<kernel>-xpadneo` and `<kernel>-v4l2loopback`, signed with the module key of that build. The image therefore needs no DKMS, kernel headers or compilers, and the NVIDIA driver is not in it at all: `delay-gpu-setup` installs it from `[delayos]` on PCs with an NVIDIA GPU. `tools/repo-build.sh kernel` fixes the NVIDIA version of a kernel version once (Arch's `extra/nvidia-utils` when the generic kernel is built; every level of the same kernel version takes the same one) and puts Arch's signed `nvidia-utils`, `opencl-nvidia`, `nvidia-settings`, `lib32-nvidia-utils` and `lib32-opencl-nvidia` of that version into `[delayos]`. `[delayos]` is above the Arch repositories, so users get exactly the user space the module was built for until the next kernel build moves both. `build.sh` builds `linux-delayos-eac` for the same version.

`linux-delayos-eac` and `delayos-sb-signed` are not yet in the repository (still carried on the ISO as they are now). They must be signed with the anti-cheat key and are tied to the NVIDIA driver version, so that is separate work.

### 3. Proton (`proton-delayos`)

The source is Valve's Proton (github.com/ValveSoftware/Proton, tag `proton-11.0-3`), built with DelayOS flags. As in the upstream document (`BUILDING.md`), it is built with podman inside Valve's Proton SDK container (Steam Linux Runtime): `packages/proton-delayos/build-proton.sh`. makepkg only packages the result (`redist`) into `/usr/share/steam/compatibilitytools.d/proton-delayos`. The repack mode is gone; the FSR4/XeSS "upgrade" variables are only honoured by GE-Proton.

- Requirements: about 15 GB of source, about 40 GB of build tree, about 6 GB of SDK image, over 60 GB of free disk in total. It compiles Wine twice (64-bit and 32-bit), DXVK, vkd3d-proton, GStreamer, and FFmpeg.
- Expectation on our VM: 4 to 6 hours for the first build. 10 GB of RAM is the minimum, so the script limits the job count to RAM/1.5 GB (6 of the 8 cores). Swap is required. Measured on the 24-vCPU, 24 GB build VM (15 jobs): 60 minutes for the first build, 25 to 50 minutes with ccache.
- A source build is the default (measured 2026-12-01). The source is Valve's `ValveSoftware/Proton` tag `proton-11.0-3`, and the build information is kept in the installed `delayos-build.txt`. `proton-delayos` in `[delayos]` is built with `-O3 -march=nocona -mtune=core-avx2` (every 64-bit CPU; the A/B numbers against x86-64-v3, znver5 and LTO are in [gaming-performance.md](gaming-performance.md), "Proton build flags"). Two per-level variants can be built with `--level` but are not built or published by default (heap −2% against generic on Zen 5, the rest equal): `proton-delayos-znver4` (`-march=znver4 -mtune=znver4`, `[delayos-znver4]`, Zen 4/5) and `proton-delayos-znver5` (`-march=znver5 -mtune=znver5`, `[delayos-znver5]`, Zen 5 only). All of them install to the same path with the same tool name `proton-delayos` and conflict with each other, so `delay-steam-compat` and Steam work unchanged. `delay-cpu-opt` switches to `proton-delayos-znver5` on CPU level znver5 (falling back to `proton-delayos-znver4` when the enabled repository has no Zen 5 build) and to `proton-delayos-znver4` on znver4. When the compiler is GCC, the upstream Makefile appends `-mno-avx -mno-avx2 -mno-avx512f`, so the gain comes from BMI/BMI2 and the scheduling model, not from 256-bit vector code. The SDK's rustc crashes with `-Ctarget-cpu=znver4`, so Rust code is compiled for x86-64-v3 even on znver4.
- Text-to-speech (OpenFST, VOSK, Kaldi, Piper) was left out (`--without-tts`, enable with `PROTON_TTS=1`): the onnxruntime 1.14.1 address that Piper downloads (github.com/microsoft/onnxruntime) returned 404 on 2026-12-01. The installed size dropped from 1.69 GB for the repacked build to 1.59 GB, and the package from 545 MB to 504 MB.
- (Round 18) Package diet, measured on the 11.0-20261015 tree (1612 MiB): `package()` deletes wine-mono's `lib/mono/*-api` folders (98 MiB). These are reference assemblies, which compilers use to target a .NET version and the runtime refuses to execute; programs run from `gac/` and `4.5/`. It then turns identical files into hard links (`hardlink --ignore-time`): `default_pfx/` copies DLLs from `lib/`, gecko repeats files, and `vrclient.so` equals `vrclient_x64.so`. Together that is 113 MiB less, 1499 MiB, on top of the text-to-speech files above. `rsync -aH` keeps the links. Proton copies or links these files into each prefix, and pacman installs them read-only, so a shared file is never changed through another name.
- (Round 18) Build time: `PROTON_CCACHE=1` (default) uses upstream's `--enable-ccache` with the cache in `$PROTON_WORK/ccache` (12 GB cap, compressed). A retried or re-run build of the same flavour and level then recompiles only what changed, instead of starting from zero for 4 to 6 hours. It is skipped when less than 75 GB is free.
- Kept on purpose: the extras (`dxvk-sarek` is picked automatically on GPUs without Vulkan 1.3 with descriptor indexing, so old GPUs keep working; d7vk, the low-latency DXVK/vkd3d builds, vkBasalt, pyroveil and the Discord bridge are per-game options), wine-gecko and wine-mono themselves (launchers and .NET games), the fonts, and the 32-bit Unix side (`--enable-wow64` would drop it but moves every 32-bit game onto the WoW64 thunks, which is untested here).
- Measured (Ryzen 9 9950X3D, VMware, plink.exe -V cold start, 16 interleaved A/B runs): repack median 1143 ms, v3 1144 ms, znver4 1148 ms. There is no difference in start time (within the error margin).
- Priority in `delay-steam-compat`: `proton-delayos` → latest GE-Proton.

### 4. Selected per-level rebuilds (`packages/repo/curated.list`)

| Package | Reason |
|---|---|
| `zstd`, `lz4` | Package installation, btrfs/zram compression, game asset loading |
| `mesa`, `lib32-mesa` | RADV, ANV, radeonsi, iris, llvmpipe. `vulkan-radeon` etc. are split packages of mesa, so they come along |
| `qt6-base`, `qt6-declarative`, `kwin` | Every frame of the desktop |
| `pipewire`, `ffmpeg` | Audio mixing, software decoding |
| `sdl2-compat`, `sdl3`, `gamemode`, `mangohud` | Game libraries and tools |
| `python` | DelayOS app start-up time |

What is not included:

- `glibc`, `gcc`, `llvm`: if wrong, the whole system breaks, and glibc already picks CPU-specific implementations at run time (IFUNC).
- `wine`, `dxvk`, `vkd3d`: games use the ones inside Proton.
- `plasma-workspace`: it has fewer hot paths than Qt and KWin, and would have to be rebuilt for every KDE release.

How it is built:

- Arch's PKGBUILDs are used as they are. From `gitlab.archlinux.org/archlinux/packaging/packages/<name>`, the tag of the version currently in the Arch repositories is checked out.
- Packages are built in devtools' clean chroot (`makechrootpkg -c`). In the chroot's `pacman.conf` our pool is at the very top, so `qt6-declarative` is built against our `qt6-base`. The order in `curated.list` is the build order.
- `makepkg.conf` is generated per level (`gen_makepkg_conf` in `tools/repo-common.sh`). The values are: `-O3`, Arch's security flags, `-flto=auto`, no frame pointers, no debug packages, `-mpclmul` and `GOAMD64` for v3 and above, and the Rust `target-cpu`.
- `CARCH` stays `x86_64`, and only the architecture stamped into the package is changed. Here the generated `makepkg.conf` redefines makepkg's `get_pkg_arch` function. If makepkg changes and this approach stops working, `repo-build.sh` stops when it checks the architecture of the build result.
- The PGP signature check of sources is skipped (`--skippgpcheck`). Checksums are verified against the values pinned in Arch's PKGBUILD.

**Version rule:** `.1` is appended to `pkgrel` (`1.5.7-2` → `1.5.7-2.1`; rebuilding the same version gives `.2`). In pacman's comparison it is greater than Arch's same release and less than the next release. A letter suffix like `.delayos1` cannot be used. pacman treats a version ending in letters as **lower** (`2.delayos1` < `2`), so right after enabling the repository the Arch build would remain "newer". DelayOS builds are distinguished by the architecture (`x86_64_v3`) and the Packager (`DelayOS Build`).

**Update policy:** Because the level repositories are above `[core]`, as long as a package is in one of them pacman uses ours even when Arch publishes a new release. A stale rebuild holds users back. Therefore:

1. `tools/repo-update.sh` compares the Arch version with the pool version and rebuilds only what changed.
2. If a rebuild **fails**, that stale package is dropped from the level repository. The affected PCs receive Arch's new build at the next `pacman -Syu`.
3. So `repo-update.sh` must be run periodically (recommended: once a day, and at least before recommending `pacman -Syu`).

## Build and publish

Everything is run as root on the build VM (Arch). The state is in `/var/lib/delayos-repo` (`DELAYOS_REPO_STATE`): `pool/<repository>/` (files to publish and the DB), `chroot/<level>/`, `work/`, `conf/`.

```bash
# Once only: the repository key (in Git Bash on the Windows host)
tools/make-delayos-repo-key.sh "C:\Users\<user>\Documents\delayos-keys\repo"
#   -> commit the 3 public keys in packages/delayos-keyring/
#   -> copy delayos-repo-signing.asc to /root/delayos-keys/repo/ on the build VM

# Build
sudo tools/repo-build.sh content                      # delayos-* (1 minute)
sudo tools/repo-build.sh pahole kernel                # linux-delayos (+ delayos-sb-general)
sudo tools/repo-build.sh --level v3 kernel curated    # linux-delayos-v3 + selected rebuilds
sudo tools/repo-build.sh --level v3 pkg:zstd          # a single package
sudo tools/repo-build.sh proton                       # several hours
sudo tools/repo-build.sh import /path/linux-delayos-v3-*.pkg.tar.zst   # put a package already built elsewhere into the pool
sudo tools/repo-build.sh list                         # what is in the pool

# Publish (key and token only as environment variables at run time)
sudo DELAYOS_REPO_KEY=/root/delayos-keys/repo/delayos-repo-signing.asc tools/repo-publish.sh --dry-run
sudo DELAYOS_REPO_KEY=/root/delayos-keys/repo/delayos-repo-signing.asc GITHUB_TOKEN=... tools/repo-publish.sh

# Maintenance
sudo tools/repo-update.sh --check                     # only what is out of date
sudo DELAYOS_REPO_KEY=... GITHUB_TOKEN=... tools/repo-update.sh --publish
```

The token only needs to be a fine-grained token with Contents read/write permission on `delayoslinux/delayos`. The publishing order is packages and signatures, then the DB, and finally deleting files the DB no longer points to. A client never receives a DB that points to a missing file.

### Estimated build times (build VM: 8 vCPUs, 10 GB RAM)

| Target | Time | Basis |
|---|---|---|
| 8 `delayos-*` packages | about 1 minute | Measured on the test VM (4 vCPUs): 20 seconds |
| One `linux-delayos` | 40 to 45 minutes | Previous build records on the build VM (clang ThinLTO, full configuration) |
| 4 kernels | about 3 hours | 4x the above |
| `zstd` (v3) | 38 seconds (tests excluded, chroot already present). Add 3 minutes the first time the chroot is created. With tests, 15 minutes or more | Measured on the test VM (4 vCPUs) |
| `mesa` + `lib32-mesa` | 30 to 45 minutes per level | Estimate |
| `qt6-base` + `qt6-declarative` | 50 to 70 minutes per level | Estimate |
| `kwin`, `pipewire`, `ffmpeg`, the rest | 40 to 60 minutes per level | Estimate |
| `python` (PGO+LTO, tests excluded) | 20 to 30 minutes per level | Estimate |
| The whole curated list | 2.5 to 3.5 hours per level, 8 to 10 hours for 3 levels | Estimate |
| `proton-delayos` | 60 minutes (24 vCPUs, 24 GB), 60 GB disk | Measured 2026-12-06 |

"Estimate" means a value that was not actually run. Plan 15 to 20 hours for the first full build (4 kernels + curated list at 3 levels + Proton). After that, only the packages that changed in Arch are rebuilt. Mesa, Qt, and KWin are updated several times a month.

### GitHub Actions

`.github/workflows/packages.yml` builds the `delayos-*` packages in an Arch container on every push that changes `profile/airootfs` or `packages/delayos-*`. If the repository secret `DELAYOS_REPO_SIGNING_KEY` (the contents of the signing subkey) exists, it publishes to `[delayos]`; otherwise it only keeps the build result as an artifact. The kernel, Mesa, Qt, and Proton are not built on the free runners (4 vCPUs, 14 GB disk, 6-hour limit).

Putting the signing key in a secret lets any workflow with write access to that repository sign packages. If you do not want that, do not create the secret and publish only from the build VM.

## Client side (`delay-cpu-opt`)

- `delay-cpu-opt repo-setup`: adds the `[delayos]` block and verifies the key. It runs once at install time.
- `delay-cpu-opt enable`: the default source is `delayos`. It checks whether a repository for the level the CPU supports has been published (searching downward in the order znver4 → v4 → v3), adds the level block, and runs `pacman -Syu`. If no level is published, it changes nothing and ends with exit code 3.
- `delay-cpu-opt enable --source delayos`: still accepted (it is the default). Only DelayOS's own level repositories (`[delayos-v3]`, `[delayos-v4]`, `[delayos-znver4]`, `[delayos-znver5]`) are used; no third-party repository, key or keyring is handled.
- `delay-cpu-opt disable`: removes the level block and reverts packages whose architecture is `x86_64_v3/v4` to Arch builds. `[delayos]` is left as it is.

## Risks and limits

- **If the key is lost,** users' PCs cannot receive updates. An offline backup of the primary key is mandatory. If the signing subkey leaks, revoke it with the primary key, create a new subkey, and publish `delayos-keyring`.
- **One person, one VM:** if rebuilds fall behind, level-repository users get Mesa or Qt security fixes late. The "drop it if it fails" rule above prevents the worst case, but it does not help if `repo-update.sh` is not run at all.
- **Partial upgrade risk:** if Arch has bumped `qt6-base` but our rebuild is still the previous version, level-repository users end up with Arch's new remaining `qt6-*` together with our old `qt6-base`. Qt checks the private API version, so Plasma may not start in this state. Qt and KWin should be rebuilt on the day they land in Arch, or removed from the list if that is not possible.
- **GitHub dependency:** if release downloads are blocked or something goes wrong with the account, the whole repository stops. Adding a `Server` line to the mirror list package lets another host be used alongside.
- **The `get_pkg_arch` redefinition** relies on a makepkg internal function. After a large pacman update, check first with `repo-build.sh --level v3 pkg:zstd`.
- **v4/znver4 builds need a build host with AVX-512** (because of tools that run during tests and the build). The current host (Zen 5) works.
- **There are package files in `/usr/local/bin`, `/etc/systemd/system`, and `/etc/pacman.d/hooks`.** This differs from the Arch packaging guidelines, but other scripts and units reference these paths, so they were not moved.
