# Gaming performance: CPU-optimized packages, Proton, X3D, GPU drivers, gaming mode

This is the configuration for getting the same or higher frame rates than Windows on the same PC. The measurement method is in [benchmark.md](benchmark.md).

| Feature | Files | When it runs |
|---|---|---|
| CPU-optimized packages and kernel | `/usr/local/bin/delay-cpu-opt`, `delay-cpu-opt.service` | At install time (if a network is available), otherwise at first boot, and from the Drivers app |
| Proton default tool | `/usr/bin/delay-steam-compat`, `/etc/xdg/autostart/org.delayos.Session.desktop` | The shell decides at every login (`delay-steam-compat-session`; Python runs only when the Proton/Steam packages, tool folders, or `config.vdf` changed, 14.6 of system-optimization.md) |
| Ryzen X3D | `/usr/lib/udev/rules.d/62-delay-x3d.rules`, `delay-gamemode-root` | At boot, gaming mode |
| GPU drivers | `/usr/local/bin/delay-gpu-setup`, Drivers app | At install time, after turning on the CPU-optimized packages, Drivers app |
| Game mode | `/usr/local/bin/delay-gamemode`, `delay-gamemode-root`, `/usr/bin/delay-game` | Control Center switch (Win+G), GameMode hook |
| Benchmark | `/usr/bin/delay-bench` | Run manually |

## 1. CPU-optimized packages (`delay-cpu-opt`)

**There are two sources.** The default is DelayOS's own repository, and the CachyOS repository is an option chosen with `--source cachyos`.

| | `--source delayos` (default) | `--source cachyos` |
|---|---|---|
| Repositories | `[delayos-v3]` / `[delayos-v4]` / `[delayos-znver4]` | CachyOS repositories such as `[cachyos-v3]` |
| Scope | Selected core packages (Mesa, Qt, KWin, PipeWire, FFmpeg, zstd, Python, etc.) and `linux-delayos-<level>` | Most Arch packages |
| Download size | Hundreds of MB | About 2GB |
| Signing | DelayOS repository key (`delayos-keyring`) | CachyOS key |
| Proton | `proton-delayos` (when it is in the repository) | `proton-cachyos-slr` |
| Kernel | `linux-delayos-v3` / `-v4` / `-znver4` | `linux-cachyos` |

With the DelayOS source, it first checks whether a repository for the level the CPU supports is published, and if not, steps down one level at a time (znver4 → v4 → v3). If no level is published, nothing is changed (exit code 3). How to build and publish the repositories, the rebuild list, and the update policy are in [packaging.md](packaging.md). To use the CachyOS source in the installer, boot with the `delayos.cpuopt.source=cachyos` kernel option.

The steps below describe `--source cachyos`. The DelayOS source has no steps 2–3 (the key and mirror list are already installed as the `delayos-keyring` and `delayos-mirrorlist` packages), and the block in step 4 is the single `[delayos-<level>]`.

Arch packages are built to run on every x86-64 CPU. CachyOS rebuilds the same packages for x86-64-v3 (AVX2), x86-64-v4 (AVX-512), and Zen 4/5 (znver4) and provides them as repositories. `delay-cpu-opt` enables these repositories in the same order as CachyOS's `cachyos-repo.sh`.

1. Check the CPU level: only the level for which `/lib/ld-linux-x86-64.so.2 --help` answers `x86-64-v3 (supported, searched)` is used. AMD family 25·26 that supports v4 is znver4. On a CPU that does not support v3, nothing is changed (exit code 3).
2. Register the CachyOS signing key (`882DCFE48E2051D48E2562ABF3B607488DB35A47`) with `pacman-key` and sign it locally. The key is read from `/usr/share/delayos/trust/cachyos.asc` included in the image; if absent, it is fetched from a key server and the fingerprint is verified to match exactly.
3. Install `cachyos-keyring`, `cachyos-mirrorlist`, `cachyos-v3-mirrorlist`, and `cachyos-v4-mirrorlist` from the `[cachyos]` repository.
4. Insert a block above the first repository in `/etc/pacman.conf` (between marker lines; the original is `/etc/pacman.conf.delay-bak`).
   - v3: `[cachyos-v3] [cachyos-core-v3] [cachyos-extra-v3] [cachyos]`
   - v4: `[cachyos-v4] [cachyos-core-v4] [cachyos-extra-v4] [cachyos]`
   - znver4: `[cachyos-znver4] [cachyos-core-znver4] [cachyos-extra-znver4] [cachyos]`
   - `Architecture = x86_64 x86_64_v3 [x86_64_v4]`: Arch's pacman resolves `auto` only to x86_64, so it is written explicitly. After the upgrade, CachyOS's pacman is installed and understands this line as is.
   - If `[multilib]` is disabled, enable it.
5. Run `pacman -Syuw` (download) and `pacman -Su` (install) separately. During installation, shutdown and suspend are blocked and SIGTERM is ignored.
6. Install `proton-cachyos-slr` and run `delay-gpu-setup` again.

If it fails midway, `pacman.conf` is reverted to the original. If it stopped before pacman started a transaction, the system is unchanged.

**At install time:** `delay-postinstall` calls `delay-cpu-opt enable --install-time`. If there is no network or it fails, only `/var/lib/delay/cpu-opt/pending` is left and the installation ends normally. On the first boot after that with a network, `delay-cpu-opt.service` applies it and shows a notification. If one attempt fails, it does not try again (it can be turned on from the Drivers app). Booting the installer with the `delayos.cpuopt=off` kernel option skips this step. With `delayos.cpuopt=kernel`, the kernel is installed too.

**Turning on and off manually:** Drivers app > Performance optimization > CPU-optimized packages, or

```bash
sudo delay-cpu-opt status
sudo delay-cpu-opt enable
sudo delay-cpu-opt disable      # revert
```

**What revert (`disable`) does:**

1. Removes `linux-cachyos` and returns the GRUB default to `linux-delayos`.
2. Deletes the repository block, restores `Architecture = auto`, then `pacman -Sy`.
3. Reinstalls Arch's pacman first. CachyOS's pacman leaves `%INSTALLED_DB%` entries in the local DB, and Arch's pacman warns for every such package.
4. Among the packages CachyOS built (architecture `x86_64_v3/v4` or Packager CachyOS), those that exist in the Arch repositories are reinstalled as the Arch build in a single transaction. This downloads about 2GB. `pacman -Syuu` is not used, because it would also downgrade packages DelayOS built itself (such as `pahole`).
5. Removes the keyring and mirror lists, and deletes the remaining `%INSTALLED_DB%` entries.

Packages that are not in Arch (for example `proton-cachyos-slr`) are left in place and their names are reported. If it is interrupted midway, running `disable` again continues from where it stopped.

When you have to revert manually: delete the part between `# >>> DelayOS CPU-optimized repositories` and `# <<<` in `/etc/pacman.conf`, change it to `Architecture = auto`, and run `sudo delay-cpu-opt disable`.

### CPU-optimized kernel

With the default source (DelayOS), `delay-cpu-opt kernel install` installs `linux-delayos-v3` / `-v4` / `-znver4` for the enabled level from that level's repository. It is the same PKGBUILD as `linux-delayos` compiled per level and is updated through the repository ([packaging.md](packaging.md)). The table below covers `--source cachyos` and the offline path (`linux-delayos-v3` carried on the ISO). Since `linux-delayos` is now updated through the `[delayos]` repository, the reason written in the table, "`linux-delayos` is not updated after installation", applies only to ISOs built without `delayos-keyring`.

There are two routes, and both leave `linux-delayos` (for all x86-64) and `linux-lts` in the GRUB advanced options.

| | `linux-cachyos` (default choice) | `linux-delayos-v3` |
|---|---|---|
| Origin | CachyOS optimized repositories | Package put on the ISO with `DELAYOS_KERNEL_V3=1 sudo ./build.sh` |
| CPU level | Per-level builds in v3 / v4 / znver4 repositories | x86-64-v3 |
| Updates | Keeps receiving them with `pacman -Syu` | Cannot receive them (stays at the version on the ISO) |
| Build cost | None | One more kernel compile (about the same time as the first kernel) |
| Used when | PCs with CPU-optimized packages turned on | PCs that do not use the repository or are offline |

Why `linux-cachyos` is the default choice: `linux-delayos` is installed from a local repository and is not updated after installation, whereas `linux-cachyos` keeps getting per-level builds and security updates from the same source (the basis of our kernel). `linux-delayos-v3` is made from the same PKGBUILD by changing only two values, `_pkgsuffix` and `_processor_opt`.

```bash
sudo delay-cpu-opt kernel install    # linux-cachyos if the repository is on, otherwise linux-delayos-v3 from the ISO
sudo delay-cpu-opt kernel remove
```

In the hidden Secure Boot configuration for Windows (`SB='1'` in `/etc/delayos/winsetup.conf`), unsigned kernels are not installed. Even when the kernel is matched to the CPU level, the game frame difference is usually around 1%. The userspace packages have the larger effect.

## 2. Proton

- The Full edition installs `proton-delayos` (11.0.20261015-2 in release 2026.12.06.1) from `[delayos]`. With `--source cachyos`, `proton-cachyos-slr` is installed instead. It is the Steam Linux Runtime build recommended by the CachyOS wiki and is not affected by system library updates. PCs that have not turned it on install GE-Proton with ProtonUp-Qt (included in the ISO).
- At login, `delay-steam-compat` writes `name` (the tool name), `config ""`, and `priority "75"` to `InstallConfigStore > Software > Valve > Steam > CompatToolMapping > "0"` in `~/.local/share/Steam/config/config.vdf`. `"0"` is the default tool for "all other titles". Priority: `proton-delayos` (DelayOS build, [packaging.md](packaging.md)) → `proton-cachyos-slr` → `proton-cachyos` → the newest GE-Proton. The tool name is read from each tool's `compatibilitytool.vdf`.
- Steam language: Steam for Linux does not look at the system locale and looks only at `Registry > HKCU > Software > Valve > Steam > language` in `~/.steam/registry.vdf` (English if absent). When that file does not exist yet (= this user has never run Steam), `delay-steam-compat` writes once a value matching the desktop language (`ko` → `koreana`, etc., 21 locales). If the file already exists, it is never touched. Verified in a VM with a new home folder: Korean from the login window of the first run, and `koreana` is kept even after Steam rewrites the file.
- Rules to avoid breaking Steam: not written while Steam is running, not touched if a `"0"` entry already exists (the user's choice), the rest of the file is left as is and only the needed lines are inserted, and the original is `config.vdf.delay-bak`. To revert, choose another tool in Steam Settings > Compatibility.
- If `steam_dev.cfg` does not exist, `unShaderBackgroundProcessingThreads` is written as 3/4 of the core count to speed up shader pre-processing. Steam's shader pre-caching setting itself is not changed (default on). The CachyOS wiki recommends turning pre-caching off with Proton-CachyOS, so if "Processing Vulkan shaders" ("Vulkan 셰이더 처리") before game start takes long, it can be turned off in Steam Settings > Downloads.
- ntsync: the kernel module is loaded at boot (`modules-load.d/delayos-ntsync.conf`) and `/dev/ntsync` is usable by anyone. Proton-CachyOS and Proton 11 use it by default, and `PROTON_USE_NTSYNC=1` is set for GE-Proton 10.
- Not turned on: `PROTON_ENABLE_WAYLAND` (experimental: the Steam overlay and some input do not work), the DXVK async family (not in official DXVK and risky with anti-cheat games; RADV already gets the same effect through GPL). They can be turned on per game in the launch options.
- Opt-in, not measured yet (round 2 audit, 2026-12-11): `/etc/delayos/steam-cef-flags` (Steam's web views without GPU compositing: `-cef-disable-gpu-compositing`, or the flags on the file's first line; a copy of Steam's launcher entry in `~/.local/share/applications`, made at login; for a Steam window that stutters when dragged on NVIDIA); `/etc/delayos/engine-delay-game` (programs opened by the Delay Engine through Proton/umu also run through `delay-game`); `steam_overlay=0` and `steam_fossilize=0` in `gaming.conf` (the game without Steam's overlay hook / its Fossilize pipeline recorder). `DXVK_LOG_LEVEL`, `VKD3D_DEBUG` and `VKD3D_SHADER_DEBUG` are `none` for every user session (no log files and no logging from hot paths outside Steam's own Proton).

### Proton build flags (measured 2026-12-06 and 2026-12-07)

`proton-delayos` is built from source with `-O3 -march=nocona -mtune=core-avx2` (`PROTON_FLAVOR=generic`, `PROTON_OPT=O3` in `packages/proton-delayos/build-proton.sh`). It runs on every 64-bit CPU.

How it was measured:

- Test VM g2: VMware, 4 vCPUs, 8 GB, host Ryzen 9 9950X3D, kernel 7.3.7-4. Each build has its own prefix and starts through `umu-run` in the Steam Linux Runtime.
- Three runs of 5, 10 and 10 rounds. In every round each build runs once, and the order rotates.
- The table gives medians of the last run (10 rounds) against our first build (`-O2 -march=x86-64-v3 -mtune=generic`). Lower is better.
- The programs are in `packages/proton-delayos/tests` (`run-smoke.sh bench`).
- Vulkan is lavapipe (the VM has no GPU), so the D3D rows measure only the CPU side of DXVK and VKD3D-Proton.

| Test | `-O3` v3, `-mtune=generic` | `-O3` v3, `-mtune=core-avx2` | **`-O3` generic (shipped)** | CachyOS release |
|---|---|---|---|---|
| Strings (UTF-8/UTF-16, compare, upper case) | −15.4% | −12.2% | **−13.2%** | −13.5% |
| Heap (alloc, realloc, free) | −4.0% | −10.4% | **−6.6%** | −6.9% |
| C runtime (qsort, printf, strtod, memcpy) | +0.7% | +0.6% | **−1.5%** | −1.1% |
| C runtime, 32-bit | −0.7% | −0.4% | **−2.9%** | −2.7% |
| Mutex, uncontended | −1.5% | −3.2% | **−2.3%** | −2.9% |
| WaitForMultipleObjects | −2.0% | −3.5% | **−3.3%** | −3.0% |
| D3D11, 3000 draws per frame (noise: 2.1–2.9 ms) | +2.6% | +3.7% | **+1.4%** | −0.4% |

Process start, registry, GDI, .NET and D3D11 frames are within ±2% for every build, which is noise. The D3D12 draw test is not usable on lavapipe: 6 to 30 ms from round to round for every build.

What was decided, and why:

- **`-O3` instead of `-O2`: kept.** It is the gain in strings, heap and the sync calls. DXVK, dxvk-nvapi, vkd3d and VKD3D-Proton were `-O3` already (upstream sets it per component).
- **`-march=x86-64-v3`: dropped.** The upstream Makefile turns AVX off for Wine (`-mno-avx -mno-avx2 -mno-avx512f`, for Wine's stack alignment), so v3 adds little, and the C runtime tests are slower with it. The generic build also starts on CPUs without AVX2. A v3 build in `[delayos]`, which is an x86-64 repository, would not.
- **Zen 5 build (`-O3 -march=znver5 -mtune=znver5`): not built by default.** Measured on the Zen 5 host: heap −8.6%, the rest equal to the generic build. That is too little for a second 290 MB package per CPU level. `repo-build.sh --level znver4 proton` (or `znver5`) still builds one.
- **Link-time optimisation for DXVK, dxvk-nvapi and VKD3D-Proton (`PROTON_LTO=1`): not used.** `d3d12core.dll` shrinks from 6.3 to 3.0 MB and D3D12 device creation crashes. DXVK with LTO was no faster in the D3D11 tests.
- **Profile-guided optimisation: not used.** The profile would have to come from real games on a real GPU. A profile from these synthetic tests on lavapipe would tune for the wrong code paths, and the build would no longer be reproducible from the sources alone.
- **Package compression: `zstd -19 --long=27`** for `[delayos]` packages (`tools/repo-common.sh`). Proton has several near-identical DXVK trees far apart in the archive, and the 128 MiB window finds them: 347 → 288 MB, and the tree unpacks in 2.5 s instead of 3.7 s. `--ultra -22` saves 5 MB more and takes three times as long to unpack, so it is not used. The repackaged CachyOS release was 413 MB.

Every build passes `run-smoke.sh smoke`: console programs (64-bit and 32-bit), D3D11 and D3D12 pictures (identical between the builds, checksum `32bb031a`), .NET on wine-mono, and winecfg.

### Proton: ntsync or fsync (measured 2026-12-07)

ntsync stays the default. Proton-CachyOS 11 uses it whenever `/dev/ntsync` opens. `PROTON_NO_NTSYNC=1 %command%` in a game's launch options switches that game to fsync.

Same VM and method, 10 rounds, `-O3` build, milliseconds for the whole test:

| Test | ntsync | fsync |
|---|---|---|
| 4 threads take one mutex, 100 000 times in all | 1230 | 23 |
| Two threads wake each other through events, 100 000 round trips | 2148 | 101 |
| Wait on a set event, reset and set it, poll another: 200 000 times | 410 | 121 |
| WaitForMultipleObjects on 4 set events, 100 000 times | 150 | 21 |
| Uncontended mutex, 200 000 lock/unlock pairs | 192 | 95 |

D3D11, D3D12, .NET, heap, files and process start show no difference.

Why the default did not change:

- fsync does uncontended operations in user space and spins before it sleeps, and these loops measure exactly that. In a VM a thread wake-up costs far more than on a real PC, so the first two rows are exaggerated.
- A game spends a small part of a frame in these calls, and the VM has no GPU to measure a frame rate with.
- ntsync implements the Windows behaviour exactly. fsync approximates parts of it, and games that hang with it are known. That is why Valve's Proton 11 moved to ntsync.

It is worth trying `PROTON_NO_NTSYNC=1` for a game that is limited by one busy thread and many locks.

## 3. Ryzen X3D and CPU power

- On dual-CCD X3D parts (7900X3D, 7950X3D, 9900X3D, 9950X3D), the `amd_x3d_vcache` driver provides `/sys/bus/platform/drivers/amd_x3d_vcache/*/amd_x3d_mode`. A udev rule sets it to `cache` at boot so that the V-Cache cores come first in amd-pstate's preferred core ranking. The file exists only if CPPC Dynamic Preferred Cores in the BIOS is "Driver". Single-CCD X3D parts (7800X3D, 9800X3D) do not need it.
- Gaming mode sets this value to `cache` again, and when turned off returns it to the value from before it was turned on.
- **Game-only CCD (2026-12-01):** On dual-CCD X3D, while gaming mode is on (button or a GameMode game), the V-Cache CCD is
  used only by the game. The V-Cache CCD is not assumed to be "CCD0"; it is found from the sysfs cache topology (`size` and
  `shared_cpu_list` of `cpu*/cache/index3`) as the domain with the largest L3. On CPUs with a single L3 domain or all domains of equal size (7800X3D, 9950X, Intel),
  nothing is done. What it does (`delay-gamemode-root`, all recorded together with the previous values in `/run/delay-gamemode/ccd`, and restored exactly when turned off and
  when the game/GameMode dies):
  - `AllowedCPUs=<the other CCD>` (cgroup cpuset, already delegated to the systemd user manager) on `system.slice`, the user's `background.slice`, and non-game app units (scopes/services in `app.slice`: browsers, messengers, etc.).
  - `AllowedCPUs=<V-Cache CCD>` on the game's unit (the unit containing a game pid registered with GameMode, or a unit containing Steam, Lutris, Heroic, gamescope, wineserver, or Sober).
    It is the same set as the cores GameMode's `pin_cores` picks (the same sysfs values).
  - GPU and network card interrupts (`msi_irqs`) to the other CCD (irqbalance is stopped during games). Kernel-managed interrupts
    (such as NVMe queues) refuse the write and so stay as they are.
  - `session.slice` (KWin, plasmashell, PipeWire) is not touched: it is the path the game's picture and sound travel through, so it is not crowded onto the same
    CCD as background work.
  - Apps newly started after the button is turned on are split again at the next game start (GameMode hook).
- Intel (round 18): `intel_pstate` has no cpufreq `boost` file, so gaming mode also sets `intel_pstate/no_turbo=0` (Turbo Boost on) and
  `hwp_dynamic_boost=1` (after an I/O wait, such as a game thread woken by its GPU fence, the CPU's minimum performance is raised at once
  instead of HWP ramping up from idle). Both are put back when the game ends. On hybrid CPUs (P- and E-cores, at least 4 E-cores)
  the game-only split above works the same way: the game on the P-cores, system, background apps and GPU/NIC interrupts on the E-cores.
- Zen 5 kernel (round 18): `linux-delayos-znver5` (from `delay-cpu-opt`, level znver5 on Ryzen 9000) now gets its NVIDIA module, headers for
  DKMS and the Drivers app's kernel list like the other levels; before, only `-v3`, `-v4` and `-znver4` were looked for.
- Result of checking `scx_lavd --help`: `--cpu-pref-order` is used only for core compaction (balanced/powersave), and `--performance` keeps all cores active. So pinning to the V-Cache cores is done not by a scheduler option but by (1) the kernel preferred core ranking (`amd_x3d_mode=cache`) and (2) GameMode's `pin_cores=yes` (pins the game to the cores with larger cache / P-cores, `/etc/gamemode.ini`). (2) applies to games run with `delay-game %command%` or `gamemoderun`.
- AMD: the kernel default is `amd_pstate=active` (EPP). Normally it is power-profiles-daemon's balanced profile (powersave governor + balance_performance); in gaming mode, the performance profile + performance governor + EPP performance.
- Intel: the same EPP path (`intel_pstate`). LAVD handles the P/E core distinction through core capacity, and GameMode `pin_cores` keeps the game on P-cores.

## 4. GPU drivers (`delay-gpu-setup`)

The ISO contains drivers for every vendor, and the installed system trims them to fit the actual GPU.

| GPU | Result |
|---|---|
| AMD | `mesa`, `vulkan-radeon`, 32-bit |
| Intel | `mesa`, `vulkan-intel`, 32-bit, `intel-media-driver` |
| NVIDIA Turing or newer (GTX 16xx, RTX) | `linux-delayos-nvidia-open` (built with the kernel), `nvidia-utils`, `lib32-nvidia-utils`, `libva-nvidia-driver`, power-saving services |
| NVIDIA Maxwell/Pascal/Volta | `nvidia-580xx-dkms` and utils (when in the CachyOS repository). If it cannot be installed, the NVIDIA packages are removed and nouveau is used |
| NVIDIA Kepler or older | nouveau (the 470xx/390xx drivers do not support Wayland) |
| No NVIDIA | NVIDIA packages removed |

- Like CachyOS (`linux-cachyos-nvidia-open`), the NVIDIA module comes ready-built with the kernel (round 18): every DelayOS kernel
  (`linux-delayos` and its CPU-level builds) has its `<kernel>-nvidia-open` package, signed with the DelayOS module key. No DKMS, no kernel headers,
  no compilers, so the ISO carries none of them and a kernel update never waits for a module build. The driver is not on the ISO either:
  `delay-gpu-setup` installs it from `[delayos]` while DelayOS installs on a PC with an NVIDIA GPU; offline, nouveau drives the screen until
  the first start with a network (`delay-online-setup`). `[delayos]` carries `nvidia-utils`, `lib32-nvidia-utils`, `opencl-nvidia` and `nvidia-settings`
  of exactly the module's version (`tools/repo-build.sh` pins them when it builds the kernel), so an Arch update of the user space can never get ahead of
  the module. The fallback kernel `linux-lts` stays on nouveau. xpadneo and v4l2loopback ship the same way (`linux-delayos-xpadneo`, `linux-delayos-v4l2loopback`).
- A DKMS driver that is still needed (580xx legacy, broadcom-wl, AUR) brings the kernel headers and `base-devel` from the network with it.
  DKMS modules load with Secure Boot on (`linux-delayos` does not enforce module signing; the kernel only keeps an "unsigned module" taint marker). The anti-cheat mode kernel uses its own prebuilt signed modules.
- For NVIDIA Turing laptop GPUs (GTX 16xx and RTX 20xx mobile), `delay-gpu-setup` adds a setting that powers off the GPU when not in use (`NVreg_DynamicPowerManagement=0x02` and a udev rule). From Ampere on, the driver does this by default.
- When the CPU-optimized packages are turned on, the Mesa and NVIDIA packages are also replaced with those from the CachyOS repository (the repository order is above Arch).
- NVIDIA settings (re-reviewed 2026-12-01, NVIDIA's recommended values per GPU generation):

  | Generation | Driver | GSP firmware | `nvidia_drm` | Shader cache |
  |---|---|---|---|---|
  | Turing or newer (GTX 16xx, RTX 20xx–50xx) | open module, `linux-delayos-nvidia-open` (recommended by NVIDIA; Blackwell supports only this) | Always on: the open module works only on top of GSP, and `NVreg_EnableGpuFirmware=0` is for the closed module only | `modeset=1 fbdev=1` | 10 GiB, cleaned up if exceeded |
  | Maxwell/Pascal/Volta | `nvidia-580xx-dkms` | Not applicable (GPUs without GSP) | `modeset=1 fbdev=1` | Same |
  | Kepler or older | nouveau | - | - | Mesa 10 GB |

  The advice that "turning GSP off reduces stutter" applies to using the closed module on Turing/Ampere. DelayOS does not
  install the closed module for those GPUs, so there is nothing to choose, and therefore `NVreg_EnableGpuFirmware` was not added (a comment in `/etc/modprobe.d/delay.conf`).
  `fbdev=1` has been NVIDIA's default since the 570 driver (a console without flicker on screen switches, VT after suspend), and 580xx supports it too.
  Shader cache: `__GL_SHADER_DISK_CACHE_SIZE=10737418240` stays, and `__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1` was removed. That value
  turns off the size check itself, so the cache grew without limit. Other `__GL_*` tweaks give different results per game and were not added.

### Round 17: GPU defaults checked (2026-12-04)

| Item | Result |
|---|---|
| `MESA_SHADER_CACHE_MAX_SIZE=10G`, `__GL_SHADER_DISK_CACHE_SIZE` 10 GiB | Already set (`etc/environment.d/90-delayos.conf`) |
| `__GL_THREADED_OPTIMIZATIONS` | Not set globally: it breaks or slows some OpenGL games and does nothing for Vulkan/DXVK. Per game only: `__GL_THREADED_OPTIMIZATIONS=1 delay-game %command%` (DelayStrap offers it for Roblox) |
| DXVK / VKD3D-Proton in Proton | Default: graphics pipeline libraries (GPL) where the driver supports them, so fewer compile stutters without the unofficial "async" fork (not added: anti-cheat risk). Nothing to set |
| `RADV_PERFTEST` | Not set: its options are experiments whose effect could not be measured here (`gpl` is gone, GPL is RADV's default) |
| AMD `pp_power_profile_mode` = `3D_FULL_SCREEN` | New in game mode (chapter 5). Real hardware check needed |
| gamescope | Opt-in only: `DELAY_GAMESCOPE=1 delay-game %command%` or `delay-gamemode gamescope on` (chapter 5) |

### Round 21: GPU selection and Vulkan loader

| Item | Result |
|---|---|
| Hybrid graphics (iGPU + discrete): `delay-game` asks switcheroo-control for the discrete GPU's environment (`DRI_PRIME` / NVIDIA offload variables) | On by default, only with two GPU cards and only when the game has no GPU choice yet; `dgpu=0` in `gaming.conf` or `DELAY_DGPU=0` turns it off. Before, only games started through KDE's launcher (Steam's desktop entry) ran on the discrete GPU |
| Vulkan loader skips ICDs of GPUs that are not there (`/etc/delayos/vk-icd-trim`, user environment generator `60-delay-vk-icds`) | Opt-in, unmeasured: radeon/intel/nouveau ICD when that driver is not bound, lavapipe and virtio when a real GPU driver is bound. Check: `VK_LOADER_DEBUG=driver vulkaninfo --summary` |

## 5. Gaming mode

The Control Center switch (Win+G) or `delay-gamemode on|off`. When a game that uses GameMode starts, the hardware part and the pausing of background work are applied even without the switch (hooks in `gamemode.ini`; pausing background work used to happen only from the button). The hook hands the work off to the background and finishes immediately, so it does not make the game start wait.

| When turned on | When turned off |
|---|---|
| Power profile performance | Profile from before it was turned on |
| All-core governor performance, EPP performance | Per-core values from before it was turned on |
| (round 17: the CPU scheduler stays the kernel's BORE; earlier versions switched to `scx_lavd --performance`, which is undone at turn-off) | Scheduler and mode from before it was turned on |
| X3D `amd_x3d_mode=cache` | Value from before it was turned on |
| AMD GPU `power_dpm_force_performance_level=high` (a sleeping discrete GPU is not woken) | Value from before it was turned on (usually auto) |
| AMD GPU workload `pp_power_profile_mode` = `3D_FULL_SCREEN` (round 17; a CUSTOM profile is left alone) | Profile index from before it was turned on |
| packagekit, fwupd, irqbalance, and maintenance timers stopped: snapper, daily snapshot, fstrim, updatedb/plocate, man-db, pkgfile, logrotate, shadow, paccache, keyring refresh ([system-optimization.md](system-optimization.md)) | Only the timers that were running are restarted (when the button and the last game end) |
| KWin effects such as blur disabled, Baloo paused, Discover notifications stopped | Only the effects that were loaded are reloaded, resumed |
| Dual-CCD X3D: game on the V-Cache CCD, system, background, other apps and GPU/NIC interrupts on the other CCD (chapter 3) | Previous `AllowedCPUs` per unit and previous affinity per interrupt |
| Steam shader pre-processing (`fossilize_replay`) paused (SIGSTOP): those already running when turned on, and all of them when a game starts | Only the same processes (pid + start time verified) get SIGCONT |
| (round 18, every CPU) the app unit that holds the game gets `CPUWeight=400` (100 for every other unit): under contention a browser or a compile gets a quarter of what it took before; with idle cores nothing changes | The unit's weight from before (`/run/delay-gamemode/weight`) |
| (round 18) the Store's popular-package prefetch and the anti-cheat facts refresh are paused as well | Their timers are restarted |
| (round 18) notification banners are held back while a game runs (`delay-notify-inhibit`: the notification server's own inhibition; critical ones such as a low battery still show, the rest waits in the list). `MuteNotifications=false` under `[Gaming]` in `~/.config/delayosrc` turns it off | Ends by itself with the last game (GameMode's client count, every 5 s) |

`fossilize_replay` normally runs at the lowest priority anyway (ananicy `BG_CPUIO`: nice 16, SCHED_IDLE, idle I/O, confirmed in a VM).
Ones that Steam newly starts after the button is turned on (the "Processing Vulkan shaders" just before launching a game) are not stopped. Stopping them would make game
launch hang until a person presses "Skip". When a game actually starts (GameMode hook), all that are running at that time are stopped.

Notifications: only one notification is shown when turning on and off, and the next toggle replaces it (`notify-send -r`, one notification even if pressed quickly 15 times).

Values from before the change are recorded in `/run/delay-gamemode/saved` (check with `sudo delay-gamemode-root status`). If the button and the game hook overlap, everything is restored when the last one ends. Everything returns to defaults after a reboot. Only values actually changed are recorded and restored. GameMode changes the governor (performance) before the hook and restores it before the hook, so items that are already at the target value are not touched (previously that value was saved as the "original value" and the CPU stayed at performance even after the game ended). The AMD GPU power level is handled by this hook, not by GameMode (the GPU setting in `gamemode.ini` is left off: two pkexec calls at every game start).

Blocking deep CPU sleep states (C-states) was not added. It can hurt heat and boost clocks, and the effect differs per game.

### Per-game options (`delay-game`)

Not forced. Put `delay-game %command%` in the Steam launch options of the game you want.

- Always: GameMode (`gamemoderun`: performance power profile, governor, LAVD gaming mode (hook), screen-off prevention, X3D/P-core pinning). With `DELAY_GAMEMODE=0`, `delay-game-power` instead (keeps the performance power profile + screen-off prevention)
- `delay-gamemode mangohud on|off|toggle`: show MangoHud from the next game launched
- `delay-gamemode gamescope on|off|toggle`: run inside gamescope (monitor native resolution, full screen). Extra arguments go in `gamescope_args=-w 1920 -h 1080 -F fsr` in `~/.config/delayos/gaming.conf` or in `DELAY_GAMESCOPE_ARGS`
- AMD Anti-Lag: RADV in Mesa 26.3 provides `VK_AMD_anti_lag` by itself (confirmed in DelayOS's Mesa 26.3.1 `libvulkan_radeon.so`;
  there is no environment variable or driconf option to turn it on), and VKD3D-Proton 3.0 or later (Proton's D3D12 games) uses it automatically if the driver
  provides it. So there is nothing to turn on. External layers (such as low_latency_layer) were not added. For a game whose frame intervals get worse,
  turn it off with `amd_anti_lag=0` in `gaming.conf` (all games) or `DELAY_AMD_ANTI_LAG=0 delay-game %command%` (that game only):
  `VKD3D_DISABLE_EXTENSIONS=VK_AMD_anti_lag` (VKD3D-Proton's official switch). VKD3D-Proton states that it does not yet
  take into account use together with frame generation. DXVK (D3D9–11) does not use this extension. This VM has no AMD GPU, so the latency reduction itself could not
  be measured.
- Newest upscaler of the GPU's maker (round 18; off by default since 2026-12-11 to match Windows, where the game's own upscaler runs: `upscaler_latest=1` in `gaming.conf` or `DELAY_UPSCALER_LATEST=1` turns it on):
  - NVIDIA RTX: Proton's NGX updater (`PROTON_ENABLE_NGX_UPDATER=1`) fetches NVIDIA's newest DLSS files, and dxvk-nvapi's driver-settings
    overrides choose the latest preset for Super Resolution and Ray Reconstruction (the DLSS 4 transformer model on RTX 40/50) and upgrade
    the game's Frame Generation (multi frame generation on RTX 50): what the NVIDIA app's "DLSS override" does on Windows. `dlss_latest=0` /
    `DELAY_DLSS_LATEST=0` for DLSS alone.
  - AMD RX 9000 (RDNA 4: graphics IP 12 in `ip_discovery`, Navi 48/44 PCI ids as a fallback): `PROTON_FSR4_UPGRADE=1`. Protons built from
    the Proton-CachyOS sources (proton-delayos, GE) run FSR 4 in games that ship FSR 3.1; others ignore it. Not on RDNA 3 and older (FSR 4 runs
    emulated there and costs more than it gives).
  - Intel GPU: `PROTON_XESS_UPGRADE=1` (the latest XeSS library, same Protons).
- NVIDIA Smooth Motion (driver 590+, RTX 40/50): driver frame generation for games without DLSS Frame Generation. Off by default because it adds
  input latency: `smooth_motion=1` in `gaming.conf` or `DELAY_SMOOTH_MOTION=1 delay-game %command%` (`NVPRESENT_ENABLE_SMOOTH_MOTION=1`).
- Resizable BAR is a firmware setting ("Re-Size BAR Support" + "Above 4G Decoding"). `sudo delay-diag` shows the window of each GPU
  (`resizable bar ...: 16384 MB window, on`; 256 MB means off). `NVreg_EnableResizableBar=1` (the driver resizing the BAR itself) is not set:
  it cannot be tested here and the firmware setting is the supported way.
- Turning off per game: `DELAY_MANGOHUD=0 DELAY_GAMESCOPE=0 DELAY_GAMEMODE=0 DELAY_AMD_ANTI_LAG=0 DELAY_UPSCALER_LATEST=0 delay-game %command%`
- Game priority: GameMode sets only games at the default nice (0) to nice -5 (`gamemode.ini` `renice=5`, previously -10), and I/O to the best-effort
  top level (`ioprio=0`). Games started through Steam already get that value from Steam's `reaper` (ananicy: -4), and the 10,000-odd games ananicy knows get it from
  "Game" (-5) (GameMode does not touch games that are not at the default). Real-time threads only through rtkit
  (which PipeWire receives). There is no `rtprio` limit for user programs. Wine 11.23's wineserver does not use rtkit and moves Windows
  thread priorities (including TIME_CRITICAL for audio) to values within the nice limit (down to -15). For measurements see chapter 13 of system-optimization.md.

## Risks and limits

- **Trusting an external repository:** With the CPU-optimized packages on, most system packages come built and signed by CachyOS. If the CachyOS repository stalls or its key changes, updates are blocked. In that case return to Arch with `delay-cpu-opt disable`.
- **Breakage from updates:** The CachyOS repositories can be a few days ahead of or behind Arch. Packages DelayOS builds itself (such as `kwin-effect-rounded-corners-git`) must be rebuilt when KWin is upgraded. This is a general `pacman -Syu` issue and is the same with the optimized repositories.
- **When changing CPUs:** A disk that used v4/znver4 packages will not boot if moved to a PC without AVX-512. Run `delay-cpu-opt disable` before moving it.
- **Virtual machines:** If the host CPU is visible as is, it is installed for that level. The same applies as above when moving a VM to another host.
