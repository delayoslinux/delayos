#!/usr/bin/env bash
# 하는 일: DelayOS ISO를 만들어요 (패키지 빌드, 프로필 조립, mkarchiso, Secure Boot 서명까지).
# 부르는 곳: 개발자가 Arch Linux에서 sudo ./build.sh로 직접 실행해요. 빌드 VM에서는 tools/vm/seed/iso-build.sh가 불러요.
# DelayOS ISO builder. Run as root on Arch Linux (real install, VM or WSL2).
#   sudo ./build.sh            -> out/delayos-YYYY.MM.DD-x86_64.iso
#   sudo ./build.sh --clean    -> wipe work dir first
#   sudo ./build.sh --variant net  (or DELAYOS_VARIANT=net) -> out/delayos-YYYY.MM.DD-x86_64-net.iso, the
#                              small net install ISO (tools/net-variant.sh; the full ISO is unchanged)
#   sudo ./build.sh --flavor ko    (or DELAYOS_FLAVOR=ko) -> out/delayos-YYYY.MM.DD-ko-x86_64.iso: the same packages
#                              and image, Korean by default (live session, installer, Asia/Seoul, Korean input;
#                              GRUB menu in Korean). Default --flavor global -> out/delayos-YYYY.MM.DD-global-x86_64.iso
#                              (English, UTC). Each ISO keeps the other language as the second boot entry.
#   Every ISO is signed for Secure Boot (shim -> GRUB -> linux-delayos, DelayOS general key in
#   $DELAYOS_KEYS, default /root/delayos-keys): without the keys the build stops before anything else.
#   sudo ./build.sh --unsigned  (or DELAYOS_UNSIGNED=1) -> a test ISO without Secure Boot, named and labelled
#                              UNSIGNED (delayos-...-UNSIGNED-x86_64.iso, DELAYOS_YYYYMM_UNSIGNED): never for publishing.
#   DELAYOS_ISO_VERSION=2026.12.06.1 sudo ./build.sh -> that version instead of the build date (a second release
#                              of one day: its own file name and download folder).
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK="${WORK:-/var/tmp/delayos-build}"
OUT="${OUT:-$HERE/out}"
PROFILE="$WORK/profile"
LOCALREPO="$WORK/localrepo"
BUILDER=delaybuilder

log()  { printf '\e[1;36m==>\e[0m %s\n' "$*"; }
warn() { printf '\e[1;33m==> WARNING:\e[0m %s\n' "$*"; }
die()  { printf '\e[1;31m==> ERROR:\e[0m %s\n' "$*"; exit 1; }

[[ $EUID -eq 0 ]] || die "Run as root: sudo $0"
[[ -f /etc/arch-release ]] || die "This must run on Arch Linux (or Arch in WSL2/VM)."
CLEAN=0; UNSIGNED="${DELAYOS_UNSIGNED:-0}"; VARIANT="${DELAYOS_VARIANT:-full}"; FLAVOR="${DELAYOS_FLAVOR:-global}"
while (( $# )); do
  case $1 in
    --clean) CLEAN=1; shift ;;
    --unsigned) UNSIGNED=1; shift ;;
    --variant) VARIANT=${2:-}; shift 2 || shift ;;
    --variant=*) VARIANT=${1#--variant=}; shift ;;
    --flavor) FLAVOR=${2:-}; shift 2 || shift ;;
    --flavor=*) FLAVOR=${1#--flavor=}; shift ;;
    *) shift ;;   # other arguments were always ignored
  esac
done
[[ $VARIANT == full || $VARIANT == net ]] || die "--variant must be full or net (got '$VARIANT')"
[[ $FLAVOR == global || $FLAVOR == ko ]] || die "--flavor must be global or ko (got '$FLAVOR')"
[[ $UNSIGNED == 0 || $UNSIGNED == 1 ]] || die "DELAYOS_UNSIGNED must be 0 or 1 (got '$UNSIGNED')"
case ${DELAYOS_RECOVERY:-1} in
  1) ;;
  0) (( UNSIGNED )) || die "Release images require the recovery environment" ;;
  *) die "DELAYOS_RECOVERY must be 0 or 1" ;;
esac
# DELAYOS_ISO_VERSION=YYYY.MM.DD.N: a second release of one day (profile/profiledef.sh); default the build date
if [[ -n ${DELAYOS_ISO_VERSION:-} ]]; then
  [[ $DELAYOS_ISO_VERSION =~ ^20[0-9]{2}\.[01][0-9]\.[0-3][0-9](\.[1-9][0-9]*)?$ ]] \
    || die "DELAYOS_ISO_VERSION must be YYYY.MM.DD or YYYY.MM.DD.N (got '$DELAYOS_ISO_VERSION')"
  export DELAYOS_ISO_VERSION; log "ISO version: $DELAYOS_ISO_VERSION"
fi
# Release builds are signed. Checked first, before hours of package builds: an ISO built without the keys
# starts with Secure Boot off only and must not be published (2026.12.05: both ISOs were first built unsigned).
KEYS="${DELAYOS_KEYS:-/root/delayos-keys}"
if (( UNSIGNED )); then
  warn "--unsigned: this ISO is NOT signed for Secure Boot and is named UNSIGNED. Test use only, never publish it."
else
  miss=(); for k in delayos-general-signing.key delayos-general-signing.crt delayos-general-ca.crt; do [[ -s $KEYS/$k ]] || miss+=("$k"); done
  (( ${#miss[@]} == 0 )) || die "No Secure Boot signing keys: $KEYS lacks ${miss[*]}. Copy the DelayOS general key files there (docs/ko/secure-boot.md) and build again, or build a test ISO with --unsigned."
  log "Secure Boot keys found in $KEYS: this ISO will be signed"
fi
if (( CLEAN )); then
  log "Cleaning $WORK"
  # An interrupted mkarchiso/pacstrap leaves /proc, /sys (efivarfs!), /dev and /run of this machine
  # mounted inside the work directory; rm -rf through them wipes device nodes and UEFI boot entries.
  findmnt -rno TARGET | awk -v p="$WORK/" 'index($0, p) == 1' | sort -r | while read -r m; do umount -R "$m" 2>/dev/null || umount -R -l "$m" || true; done
  findmnt -rno TARGET | awk -v p="$WORK/" 'index($0, p) == 1 { f = 1 } END { exit !f }' \
    && die "$WORK still has mounted file systems inside (findmnt -R). Unmount them or reboot, then run again."
  rm -rf --one-file-system "$WORK"
fi

# ---------------------------------------------------------------- host setup
log "Preparing build host"
grep -q '^\[multilib\]' /etc/pacman.conf || printf '\n[multilib]\nInclude = /etc/pacman.d/mirrorlist\n' >> /etc/pacman.conf
pacman -Syu --noconfirm --needed archiso git base-devel sudo python freetype2 noto-fonts-cjk libdrm
mkdir -p "$WORK" "$OUT" "$LOCALREPO"
# Build AUR packages with the same flags the ISO ships for users
install -Dm644 "$HERE/profile/airootfs/etc/makepkg.conf.d/delayos.conf" /etc/makepkg.conf.d/delayos.conf

# ------------------------- packages that ride on the medium, not in the live image
# profile/packages-medium.x86_64: "name [tag]" per line (tag: ondemand). They are put on the ISO as a pacman
# repository in /delayos/pkgs after mkarchiso (below) and installed by the installer.
MEDIUM_PKGS=(); MEDIUM_LIST=""
if [[ -f $HERE/profile/packages-medium.x86_64 ]]; then
  while read -r n tag _; do
    [[ -z $n ]] && continue
    MEDIUM_PKGS+=("$n"); MEDIUM_LIST+="$n${tag:+ $tag}"$'\n'
  done < <(sed -e 's/\r$//' -e 's/#.*//' "$HERE/profile/packages-medium.x86_64")
fi
in_medium() { local x; for x in "${MEDIUM_PKGS[@]}"; do [[ $x == "$1" ]] && return 0; done; return 1; }

# --------------------------------------------------------- AUR -> local repo
id "$BUILDER" >/dev/null 2>&1 || useradd -m "$BUILDER"
echo "$BUILDER ALL=(ALL) NOPASSWD: /usr/bin/pacman" > /etc/sudoers.d/90-delaybuilder
chmod 440 /etc/sudoers.d/90-delaybuilder

as_builder() { sudo -u "$BUILDER" -H bash -c "$*"; }

# yay compiled from its Go source (AUR "yay"), not the prebuilt release binary of "yay-bin" (round 18: everything
# DelayOS ships is built here). A build machine that still has yay-bin gets the source build in its place.
if [[ $(pacman -Qq yay 2>/dev/null) != yay ]]; then
  log "Building yay (AUR helper) from source"
  pacman -Qq yay-bin >/dev/null 2>&1 && pacman -Rdd --noconfirm yay-bin >/dev/null
  as_builder "rm -rf ~/yay-bin ~/yay && git clone -q https://aur.archlinux.org/yay.git ~/yay && cd ~/yay && makepkg -si --noconfirm"
fi

BUILT=()
# AUR versions can stay unchanged across a kpmcore SONAME bump. Use a fresh
# build directory and a versioned runtime dependency, even on a warm builder.
installer_pkg=
build_installer() {
  local dir packages
  dir=$(mktemp -d /var/tmp/delayos-calamares.XXXXXXXX)
  install -m644 "$HERE/tools/installer/PKGBUILD" "$dir/PKGBUILD"
  chown "$BUILDER" "$dir"
  sudo -u "$BUILDER" -H bash -ec '
    cd "$1"
    PKGDEST="$PWD" PKGEXT=.pkg.tar.zst makepkg --syncdeps --noconfirm --nosign --clean
  ' -- "$dir"
  packages=("$dir"/calamares-[0-9]*-x86_64.pkg.tar.zst)
  [[ ${#packages[@]} == 1 && -f ${packages[0]} && ! -L ${packages[0]} ]] || die "Expected one Calamares package"
  installer_pkg="$LOCALREPO/${packages[0]##*/}"
  install -m644 "${packages[0]}" "$installer_pkg"
  sudo -u "$BUILDER" rm -rf -- "$dir"
}

# First ELF file of installed package $1 that needs a library no package provides any more. yay reuses the
# package it built earlier (~/.cache/yay) as long as the AUR version is the same, even after an Arch library it
# links got a new soname: 2026.12.12, kpmcore 26.12 has libkpmcore.so.14, the calamares 3.4.2-2 built on 12-03
# still wanted .13 and the installer of the ISO did not start.
aur_missing_lib() {
  local f
  while read -r f; do
    [[ -f $f && ! -L $f && $(head -c4 "$f" 2>/dev/null) == $'\x7fELF' ]] || continue
    [[ $(ldd "$f" 2>/dev/null) == *'not found'* ]] && { echo "$f"; return 0; }
  done < <(pacman -Qlq "$1" 2>/dev/null)
  return 1
}
# "name@pool" (round 18 diet): built for the [delayos] pool only (installed on demand, e.g. the Android
# helpers with the first Android app), not put into the image
POOLONLY=()
while read -r line; do
  line="${line%%#*}"; line="${line// /}"
  [[ -z $line ]] && continue
  optional=0; [[ $line == \?* ]] && { optional=1; line="${line#\?}"; }
  [[ $line == *@pool ]] && { line="${line%@pool}"; POOLONLY+=("$line"); }
  if [[ $line == calamares ]]; then
    log "Building Calamares against the current kpmcore"
    build_installer
    BUILT+=("$line")
    continue
  fi
  log "AUR: $line"
  if as_builder "yay -S --noconfirm --needed --answerdiff None --answerclean None --removemake=false $line"; then
    if bad=$(aur_missing_lib "$line"); then
      log "$line was built against libraries that are gone ($bad): building it again"
      as_builder "yay -S --noconfirm --rebuild --answerdiff None --answerclean None --removemake=false $line" \
        && ! aur_missing_lib "$line" >/dev/null || die "$line still needs a library that is gone after building it again"
    fi
    BUILT+=("$line")
  elif (( optional )); then
    warn "$line failed to build - skipping (optional)"
  else
    die "Required AUR package $line failed to build"
  fi
done < "$HERE/aur-packages.txt"

# ------------------------------------------- DelayOS kernel (kernel.org Linux + BORE etc.)
KDIR="/home/$BUILDER/linux-delayos"
# Copies the kernel PKGBUILD, config and local patches into $1 (the EAC kernel shares the patches
# of kernel/linux-delayos) and imports the kernel.org signing keys, so makepkg checks the PGP
# signature of the kernel tarball (validpgpkeys) instead of skipping it.
# The -dbg package (unstripped vmlinux) of every kernel build is archived next to the work dir and
# taken out of the build dir, so it never reaches the local repository or the ISO.
KDBG="${DELAYOS_KERNEL_DBG:-$(dirname "$WORK")/kernel-dbg}"
kept_dbg() { # $1 = build dir
  local f
  for f in "$1"/*-dbg-[0-9]*.pkg.tar.zst; do
    [[ -e $f ]] || continue
    mkdir -p "$KDBG"; mv -f "$f" "$KDBG/"; log "Kept $(basename "$f") in $KDBG (vmlinux for AutoFDO profiles)"
  done
}
kernel_srcdir() { # $1 = build dir, $2 = kernel/<name> with PKGBUILD + config
  mkdir -p "$1"; cp "$HERE/kernel/$2/"{PKGBUILD,config} "$1/"
  cp "$HERE/kernel/linux-delayos/"*.patch "$1/"
  mkdir -p "$1/keys/pgp"; cp "$HERE/kernel/pgp-keys/"*.asc "$1/keys/pgp/"
  sed -i 's/\r$//' "$1/PKGBUILD"
  chown -R "$BUILDER:$BUILDER" "$1"
  as_builder "gpg --batch --quiet --import '$1'/keys/pgp/*.asc" || die "cannot import the kernel.org PGP keys"
}
# A build machine without a kernel package (new VM, wiped work disk) takes linux-delayos and its
# headers from the published [delayos] repository instead of compiling for an hour: sha256 and the
# signature of the DelayOS repository key are checked (tools/repo-fetch.sh).
#   DELAYOS_KERNEL_FROM_REPO=auto (default)  only when the repository has the version of kernel/linux-delayos/PKGBUILD
#   DELAYOS_KERNEL_FROM_REPO=1               whatever version is published (the PKGBUILD may be ahead of it)
#   DELAYOS_KERNEL_FROM_REPO=0               never: always compile
KERNEL_FETCHED=0
kwant=$( _major=; _minor=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/kernel/linux-delayos/PKGBUILD" | grep -E '^(_major|_minor|pkgrel)=')"; echo "$_major.$_minor-$pkgrel" )
# A kernel package left from an earlier build of another version (e.g. the PKGBUILD's pkgrel went up
# for a config change) is not reused: the build dir is cleared so the kernel is fetched or compiled
# again. Not with DELAYOS_KERNEL_FROM_REPO=1, which takes whatever version is published on purpose.
if ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst >/dev/null 2>&1 && ! ls "$KDIR/linux-delayos-$kwant"-*.pkg.tar.zst >/dev/null 2>&1 \
   && [[ ${DELAYOS_KERNEL_FROM_REPO:-auto} != 1 ]]; then
  log "The linux-delayos package in $KDIR is not $kwant: building it again"
  rm -rf "$KDIR"
fi
if ! ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst >/dev/null 2>&1 && [[ ${DELAYOS_KERNEL_FROM_REPO:-auto} != 0 ]]; then
  khave=$(bash "$HERE/tools/repo-fetch.sh" --version linux-delayos 2>/dev/null || true)
  if [[ -n $khave && ( $khave == "$kwant" || ${DELAYOS_KERNEL_FROM_REPO:-auto} == 1 ) ]]; then
    [[ $khave == "$kwant" ]] || warn "kernel/linux-delayos/PKGBUILD is $kwant, the repository has $khave: this ISO gets $khave (DELAYOS_KERNEL_FROM_REPO=1)"
    log "Taking linux-delayos $khave from the published [delayos] repository"
    mkdir -p "$KDIR.fetch"
    # with the modules built with it (round 18: NVIDIA, xpadneo, v4l2loopback ship ready-built, no DKMS)
    if bash "$HERE/tools/repo-fetch.sh" --dest "$KDIR.fetch" linux-delayos linux-delayos-headers \
         linux-delayos-nvidia-open linux-delayos-xpadneo linux-delayos-v4l2loopback >/dev/null; then
      mkdir -p "$KDIR"; mv -f "$KDIR.fetch"/linux-delayos-*.pkg.tar.zst "$KDIR/"; rm -rf "$KDIR.fetch"
      chown -R "$BUILDER:$BUILDER" "$KDIR"
      KERNEL_FETCHED=1
    else
      rm -rf "$KDIR.fetch"
      warn "The published kernel could not be downloaded or verified: compiling it here"
    fi
  elif [[ -n $khave ]]; then
    log "The repository has linux-delayos $khave, the PKGBUILD is $kwant: compiling (DELAYOS_KERNEL_FROM_REPO=1 takes the published one)"
  fi
fi

# DelayOS pahole (packages/pahole: BTF fix for Rust modules in Clang-LTO kernels): the kernel is compiled
# with it and linux-delayos-headers depends on it, so it is installed in the image as well. Taken
# from the published repository like the kernel (there the file is called pahole-1.1.32-3: GitHub
# has no ":" in names), otherwise built here.
PDIR="/home/$BUILDER/pahole"
# the version of packages/pahole/PKGBUILD: an older file left in $PDIR by an earlier build (12-14: 1:1.32-2) was
# installed and the EAC kernel then stopped on "pahole>=1:1.32-3 not found"
pwant=$( pkgver=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/packages/pahole/PKGBUILD" | grep -E '^(pkgver|pkgrel)=' | sed 's/ *#.*//')"; echo "$pkgver-$pkgrel" )
have_pahole() { ls "$PDIR"/pahole-1[:.]"$pwant"-*.pkg.tar.zst >/dev/null 2>&1; }
have_pahole || rm -f "$PDIR"/pahole-*.pkg.tar.zst
if ! have_pahole && [[ ${DELAYOS_KERNEL_FROM_REPO:-auto} != 0 ]]; then
  rm -rf "$PDIR.fetch"; mkdir -p "$PDIR.fetch"
  if bash "$HERE/tools/repo-fetch.sh" --dest "$PDIR.fetch" pahole >/dev/null; then
    log "Taking pahole from the published [delayos] repository"
    mkdir -p "$PDIR"; mv -f "$PDIR.fetch"/pahole-*.pkg.tar.zst "$PDIR/"; chown -R "$BUILDER:$BUILDER" "$PDIR"
  fi
  rm -rf "$PDIR.fetch"
fi
if ! have_pahole; then
  log "Building pahole (packages/pahole)"
  pacman -S --noconfirm --needed cmake git ninja python python-matplotlib
  rm -rf "$PDIR"; cp -r "$HERE/packages/pahole" "$PDIR"
  sed -i 's/\r$//' "$PDIR/PKGBUILD"
  chown -R "$BUILDER:$BUILDER" "$PDIR"
  as_builder "cd ~/pahole && makepkg --noconfirm --skippgpcheck --nocheck" || die "pahole failed to build"
fi
pacman -U --noconfirm --needed "$PDIR"/pahole-1[:.]*.pkg.tar.zst
cp -u "$PDIR"/pahole-1[:.]*.pkg.tar.zst "$LOCALREPO/"

if ! ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst >/dev/null 2>&1; then
  log "Building linux-delayos kernel (kernel.org Linux + BORE, full LTO, -O3) - this takes a while"
  pacman -S --noconfirm --needed clang llvm lld rust rust-bindgen rust-src bc cpio xmlto   # pahole: built above
  if ls -d "$KDIR"/src/linux-[0-9]*/version >/dev/null 2>&1 \
     && ls -d "$KDIR"/src/linux-[0-9]*/.config >/dev/null 2>&1; then
    # An earlier run already extracted + configured the tree: continue the compile where it stopped
    log "Resuming the interrupted linux-delayos compile"
    KFLAGS="-e"
  else
    rm -rf "$KDIR"; KFLAGS=""
  fi
  kernel_srcdir "$KDIR" linux-delayos
  # _build_debug=yes: linux-delayos-dbg keeps the unstripped vmlinux of exactly this build, which
  # AutoFDO/Propeller profiles from users' PCs (tools/profile/delay-kprofile) need. It never goes
  # into the ISO or the repository: kept_dbg() moves it to $WORK/../kernel-dbg (docs/ko/packaging.md).
  as_builder "cd ~/linux-delayos && _build_debug=yes MAKEFLAGS=-j$(nproc) makepkg -s $KFLAGS --noconfirm" \
    || die "linux-delayos kernel failed to build"
fi
kept_dbg "$KDIR"
# only this build's kernel in the local repository (an older pkgrel would otherwise stay next to it)
rm -f "$LOCALREPO"/linux-delayos-{,headers-,nvidia-open-,nvidia-580xx-,xpadneo-,v4l2loopback-}[0-9]*.pkg.tar.zst
cp -u "$KDIR"/linux-delayos-*.pkg.tar.zst "$LOCALREPO/"

# ------------------- linux-delayos-v3: the same kernel built for x86-64-v3 (optional)
# Opt-in with DELAYOS_KERNEL_V3=1: a second full kernel compile (about as long as the first).
# It is the same PKGBUILD with two values changed, so the two can never drift apart. The packages
# ride along on the ISO in /var/cache/delayos/kernel-v3; `delay-cpu-opt kernel install` installs
# them on CPUs with x86-64-v3 (when no level repository has a newer one).
# linux-delayos (generic x86-64) always stays installed as the GRUB fallback.
V3_FILES=()
if [[ ${DELAYOS_KERNEL_V3:-0} == 1 ]]; then
  K3DIR="/home/$BUILDER/linux-delayos-v3"
  if ! ls "$K3DIR"/linux-delayos-v3-[0-9]*.pkg.tar.zst >/dev/null 2>&1; then
    log "Building linux-delayos-v3 kernel (x86-64-v3) - this takes a while"
    rm -rf "$K3DIR"; kernel_srcdir "$K3DIR" linux-delayos
    sed -i -e 's/^_pkgsuffix=delayos$/_pkgsuffix=delayos-v3/' \
           -e 's/^: "${_processor_opt:=generic_v1}"/: "${_processor_opt:=generic_v3}"/' "$K3DIR/PKGBUILD"
    grep -q '^_pkgsuffix=delayos-v3$' "$K3DIR/PKGBUILD" && grep -q '_processor_opt:=generic_v3' "$K3DIR/PKGBUILD" \
      || die "linux-delayos-v3: could not derive the PKGBUILD from kernel/linux-delayos/PKGBUILD"
    chown -R "$BUILDER:$BUILDER" "$K3DIR"
    as_builder "cd ~/linux-delayos-v3 && _build_debug=yes MAKEFLAGS=-j$(nproc) makepkg -s --noconfirm" \
      || die "linux-delayos-v3 kernel failed to build"
    kept_dbg "$K3DIR"
  fi
  V3_FILES=("$K3DIR"/linux-delayos-v3-*.pkg.tar.zst)
fi

# ------------------- EAC Linux v2: DelayOS-signed boot loaders + linux-delayos-eac (optional)
# Needs the DelayOS Secure Boot keys (tools/make-delayos-sb-key.sh). Skipped without them.
KEYS="${DELAYOS_KEYS:-/root/delayos-keys}"
EAC_FILES=()
EDIR="/home/$BUILDER/linux-delayos-eac"
SDIR="/home/$BUILDER/delayos-sb-signed"
# version of kernel/linux-delayos-eac/PKGBUILD, and the version of the package built in $EDIR (if any)
eac_want=$( _major=; _minor=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/kernel/linux-delayos-eac/PKGBUILD" | grep -E '^(_major|_minor|pkgrel)=')"; echo "$_major.$_minor-$pkgrel" )
eac_have() { local f; f=$(ls "$EDIR"/linux-delayos-eac-[0-9]*.pkg.tar.zst 2>/dev/null | head -n1); [[ -n $f ]] && bsdtar -xOf "$f" .PKGINFO | sed -n 's/^pkgver = //p'; }
# The NVIDIA version both kernels build for: the one linux-delayos-nvidia-open was built with ([delayos] carries
# the nvidia-utils of exactly that version, tools/repo-build.sh), else what the Arch repositories have now.
nv_ver_of() { bsdtar -xOf "$1" .PKGINFO 2>/dev/null | sed -n 's/^depend = nvidia-utils=//p' | head -n1; }
NVV=$(f=$(ls "$KDIR"/linux-delayos-nvidia-open-[0-9]*.pkg.tar.zst 2>/dev/null | head -n1); [[ -n $f ]] && nv_ver_of "$f" || true)
[[ -n $NVV ]] || { NVV=$(LC_ALL=C pacman -Si nvidia-utils | sed -n 's/^Version *: *//p' | head -n1); NVV=${NVV#*:}; NVV=${NVV%-*}; }
eac_nv_ok() { local f; f=$(ls "$EDIR"/linux-delayos-eac-nvidia-open-*.pkg.tar.zst 2>/dev/null | head -1); [[ -n $f && $(nv_ver_of "$f") == "$NVV" ]]; }
if [[ -f $KEYS/delayos-sb-signing.key && -f $KEYS/delayos-sb-signing.crt && -f $KEYS/delayos-sb-ca.crt ]]; then
  BKEYS=$(mktemp -d /dev/shm/delayos-sb.XXXXXXXX)
  # the builder user cannot read /root: give it a private copy, always removed again
  cleanup_keys() { rm -rf "${BKEYS:?}"; }
  trap cleanup_keys EXIT
  install -d -m700 -o "$BUILDER" -g "$BUILDER" "$BKEYS"
  install -m600 -o "$BUILDER" -g "$BUILDER" "$KEYS"/delayos-sb-signing.{key,crt} "$KEYS"/delayos-sb-ca.crt "$BKEYS/"
  SBENV="DELAYOS_SIGN_TMP=$BKEYS DELAYOS_SB_KEY=$BKEYS/delayos-sb-signing.key DELAYOS_SB_CERT=$BKEYS/delayos-sb-signing.crt DELAYOS_SB_CA=$BKEYS/delayos-sb-ca.crt"
  pacman -S --noconfirm --needed sbsigntools grub systemd openssl

  log "Building delayos-sb-signed (DelayOS-signed GRUB + systemd-boot)"
  rm -rf "$SDIR"; cp -r "$HERE/packages/delayos-sb-signed" "$SDIR"
  sed -i 's/\r$//' "$SDIR/PKGBUILD"; chown -R "$BUILDER:$BUILDER" "$SDIR"
  as_builder "cd ~/delayos-sb-signed && $SBENV makepkg -f --noconfirm" || die "delayos-sb-signed failed to build"
  cp -u "$SDIR"/delayos-sb-signed-*.pkg.tar.zst "$LOCALREPO/"

  if ls "$EDIR"/linux-delayos-eac-[0-9]*.pkg.tar.zst >/dev/null 2>&1 && ! eac_nv_ok; then
    log "linux-delayos-nvidia-open is NVIDIA $NVV: rebuilding linux-delayos-eac for it"
    rm -rf "$EDIR"
  fi
  if [[ -n $(eac_have) && $(eac_have) != "$eac_want" ]]; then
    log "linux-delayos-eac $(eac_have) is older than kernel/linux-delayos-eac/PKGBUILD ($eac_want): rebuilding"
    rm -rf "$EDIR"
  fi
  if ! ls "$EDIR"/linux-delayos-eac-[0-9]*.pkg.tar.zst >/dev/null 2>&1; then
    log "Building linux-delayos-eac (anti-cheat kernel, NVIDIA $NVV) - this takes a while"
    rm -rf "$EDIR"; kernel_srcdir "$EDIR" linux-delayos-eac
    as_builder "cd ~/linux-delayos-eac && $SBENV DELAYOS_NV_VER=$NVV _build_debug=yes MAKEFLAGS=-j$(nproc) makepkg -s --noconfirm" \
      || die "linux-delayos-eac kernel failed to build"
    kept_dbg "$EDIR"
  fi
  cleanup_keys
  # not on the ISO: the headers, and the 580 legacy NVIDIA module (about as big as the kernel; it needs
  # nvidia-580xx-utils from the network anyway, so delay-eac takes it from [delayos])
  for p in "$EDIR"/linux-delayos-eac-*.pkg.tar.zst; do
    case "$p" in *-headers-*|*-nvidia-580xx-*) continue ;; esac
    EAC_FILES+=("$p")
  done
elif [[ $(eac_have) == "$eac_want" ]] && ls "$SDIR"/delayos-sb-signed-*.pkg.tar.zst >/dev/null 2>&1 && eac_nv_ok; then
  # Signed earlier on this machine with the same commands as above, the keys were removed again
  # afterwards (the keys only need to be here for the signing step itself)
  log "Using linux-delayos-eac $eac_want and delayos-sb-signed built earlier on this machine (no keys in $KEYS)"
  cp -u "$SDIR"/delayos-sb-signed-*.pkg.tar.zst "$LOCALREPO/"
  for p in "$EDIR"/linux-delayos-eac-*.pkg.tar.zst; do
    case "$p" in *-headers-*|*-nvidia-580xx-*) continue ;; esac
    EAC_FILES+=("$p")
  done
else
  warn "No Secure Boot keys in $KEYS: skipping linux-delayos-eac / delayos-sb-signed (anti-cheat mode unavailable)"
fi

# ------------------- Secure Boot for the normal DelayOS (hidden Windows / Vanguard, optional)
# docs/ko/secure-boot.md: GRUB + linux-delayos signed with the DelayOS GENERAL key
# (tools/make-delayos-general-key.sh), never with the anti-cheat key above. Skipped without the keys:
# the installer then says "Secure Boot 미지원 빌드".
SBG_BUILT=0
# The published delayos-sb-general is used as it is when it was made from exactly the kernel image
# of this build (same linux-delayos version AND same SHA-256 of the unsigned image, e.g. the kernel
# came out of the repository above): the ISO then carries the very files installed PCs get from
# the repository, and this machine does not need the private signing key at all.
# DELAYOS_SBG_FROM_REPO=0 always signs here (new GRUB modules in packages/delayos-sb-general, ...).
if [[ ${DELAYOS_SBG_FROM_REPO:-auto} != 0 ]]; then
  KPKG=$(ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst | head -n1)
  kv=$(bsdtar -xOf "$KPKG" .PKGINFO | sed -n 's/^pkgver = //p')
  if bash "$HERE/tools/repo-fetch.sh" --depends delayos-sb-general 2>/dev/null | grep -qx "linux-delayos=$kv"; then
    rm -rf "$WORK/sbg-fetch"
    if f=$(bash "$HERE/tools/repo-fetch.sh" --dest "$WORK/sbg-fetch" delayos-sb-general); then
      want=$(bsdtar -xOf "$f" usr/share/delayos/secureboot/general/vmlinuz-linux-delayos.sha256 | awk '{print $1; exit}')
      have=$(bsdtar -xOf "$KPKG" 'usr/lib/modules/*/vmlinuz' | sha256sum | cut -d' ' -f1)
      if [[ -n $want && $want == "$have" ]]; then
        log "Secure Boot: using the published $(basename "$f") (signed for this very kernel image)"
        rm -f "$LOCALREPO"/delayos-sb-general-*.pkg.tar.zst
        cp "$f" "$LOCALREPO/"
        # tools/iso-secureboot.sh checks the signatures of what it puts on the ISO with sbverify
        pacman -S --noconfirm --needed sbsigntools >/dev/null
        SBG_BUILT=1
      else
        log "The published delayos-sb-general was made from another build of linux-delayos $kv: not used"
      fi
    fi
    rm -rf "$WORK/sbg-fetch"
  fi
fi
# The same check for a delayos-sb-general signed earlier on this machine (keys removed afterwards)
if (( ! SBG_BUILT )) && [[ ${DELAYOS_SBG_FROM_REPO:-auto} != 0 ]]; then
  KPKG=$(ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst | head -n1)
  # || true: on a machine that never built it, ls fails (2) and set -e + pipefail ended the build silently here
  f=$(ls -t "/home/$BUILDER/delayos-sb-general"/delayos-sb-general-*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  if [[ -n $f ]]; then
    want=$(bsdtar -xOf "$f" usr/share/delayos/secureboot/general/vmlinuz-linux-delayos.sha256 | awk '{print $1; exit}')
    have=$(bsdtar -xOf "$KPKG" 'usr/lib/modules/*/vmlinuz' | sha256sum | cut -d' ' -f1)
    if [[ -n $want && $want == "$have" ]]; then
      log "Secure Boot: using $(basename "$f") built earlier on this machine (signed for this very kernel image)"
      rm -f "$LOCALREPO"/delayos-sb-general-*.pkg.tar.zst
      cp "$f" "$LOCALREPO/"
      pacman -S --noconfirm --needed sbsigntools >/dev/null
      SBG_BUILT=1
    fi
  fi
fi
if (( SBG_BUILT )); then
  :
elif [[ -f $KEYS/delayos-general-signing.key && -f $KEYS/delayos-general-signing.crt && -f $KEYS/delayos-general-ca.crt ]]; then
  GKEYS=$(mktemp -d /dev/shm/delayos-general.XXXXXXXX)
  GDIR="/home/$BUILDER/delayos-sb-general"
  cleanup_gkeys() { rm -rf "$GKEYS"; }
  trap 'cleanup_gkeys; declare -F cleanup_keys >/dev/null && cleanup_keys' EXIT
  install -d -m700 -o "$BUILDER" -g "$BUILDER" "$GKEYS"
  install -m600 -o "$BUILDER" -g "$BUILDER" "$KEYS"/delayos-general-signing.{key,crt} "$KEYS"/delayos-general-ca.crt "$GKEYS/"
  KPKG=$(ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst | head -n1)
  pacman -S --noconfirm --needed sbsigntools grub openssl
  log "Building delayos-sb-general (GRUB + $(basename "$KPKG") signed with the DelayOS general key)"
  rm -rf "$GDIR"; cp -r "$HERE/packages/delayos-sb-general" "$GDIR"
  sed -i 's/\r$//' "$GDIR/PKGBUILD"; chown -R "$BUILDER:$BUILDER" "$GDIR"
  as_builder "cd ~/delayos-sb-general && DELAYOS_SBG_KEY=$GKEYS/delayos-general-signing.key DELAYOS_SBG_CERT=$GKEYS/delayos-general-signing.crt DELAYOS_SBG_CA=$GKEYS/delayos-general-ca.crt DELAYOS_KERNEL_PKG=$KPKG makepkg -f --noconfirm" \
    || die "delayos-sb-general failed to build"
  cleanup_gkeys
  rm -f "$LOCALREPO"/delayos-sb-general-*.pkg.tar.zst
  cp "$GDIR"/delayos-sb-general-*.pkg.tar.zst "$LOCALREPO/"
  SBG_BUILT=1
else
  warn "No general Secure Boot keys in $KEYS (delayos-general-*): DelayOS will not boot with Secure Boot on (Vanguard on the hidden Windows needs it)"
fi

# ------------------- DelayOS's own system as packages (docs/ko/packaging.md)
# delayos-settings-base, -branding, -shell, -apps, -winsetup take their files out of profile/airootfs
# (packages/delayos-*/files.list). The ISO installs them like any other package, so an installed
# system owns these files through pacman and receives updates from the [delayos] repository.
# The same script builds them for the repository (tools/repo-build.sh content).
log "Building the DelayOS content packages (delayos-shell, delayos-apps, ...)"
# They are built in the pool that tools/repo-publish.sh uploads ($DELAYOS_REPO_STATE, default
# /var/lib/delayos-repo), not in a pool of this build: a package whose content did not change keeps
# the version that is already in the repository. With its own pool (wiped by --clean) the ISO carried
# new build-time versions of unchanged packages, and every installed system then printed
# "local (2026.11.26.2255-1) is newer than delayos (2026.11.26.1907-1)" on pacman -Syu.
# Packages that did change are newer than the published ones until tools/repo-publish.sh has run:
# publish after every ISO build (the last lines of this script say so).
REPO_STATE="${DELAYOS_REPO_STATE:-/var/lib/delayos-repo}"
CPOOL="$REPO_STATE/pool/delayos"
# A machine without a pool (new build VM, wiped work disk) starts from what is published: the
# databases and the content hash list (tools/repo-publish.sh --pull, no key or token needed).
# Without this every content package would get a new version although nothing changed, and a later
# tools/repo-publish.sh from this pool would drop the kernel from the repository.
if [[ ! -s $CPOOL/delayos.db.tar.gz || -z "$(bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | head -n1)" ]]; then
  log "Empty package pool: starting from the published repositories (repo-publish.sh --pull)"
  rm -f "$CPOOL"/delayos.db* "$CPOOL"/delayos.files*
  DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-publish.sh" --pull \
    || warn "The published repositories could not be read: every DelayOS content package gets a new version"
fi
# Generated content (UI translation tables from i18n/*.json, the Delay Cursor pointers from their SVG sources):
# into profile/airootfs before the content packages are built and before the overlay goes into the image.
# tools/content-generate.sh is the one place these steps live; repo-build.sh runs it too when it is used alone.
bash "$HERE/tools/content-generate.sh" "$HERE" || die "tools/content-generate.sh failed"
DELAYOS_CONTENT_GENERATED=1 DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" --no-chroot content \
  || die "The DelayOS content packages failed to build"
# The desktop right-click menu plugin (C++, packages/delayos-desktopmenu) is compiled from its source in the
# build chroot of tools/repo-build.sh whenever the pool has no build for Arch's current libplasma: its version
# carries the libplasma it was built against (1.1.<libplasma version>).
dmv="1.1.$(LC_ALL=C pacman -Si extra/libplasma | sed -n 's/^Version *: *//p' | head -n1 | sed 's/^[0-9]*://; s/-[^-]*$//')"
[[ $dmv =~ ^1\.1\.[0-9]+(\.[0-9]+)*$ ]] || die "cannot read Arch's libplasma version (got '$dmv')"
if ! ls "$CPOOL"/delayos-desktopmenu-"$dmv"-[0-9]*.pkg.tar.zst >/dev/null 2>&1 \
   && ! bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -q "^delayos-desktopmenu-$dmv-[0-9]*/\$"; then
  log "delayos-desktopmenu $dmv: building the desktop menu plugin from source"
  DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" local:delayos-desktopmenu \
    || die "delayos-desktopmenu (the desktop menu plugin) failed to build"
fi
# The native shell (C++, packages/delayos-shell-native: libdelayui + delayos-shell-native, the default shell of new
# users through /etc/skel) is built from its source when the pool lacks the PKGBUILD version. Outside the chroot:
# its meson project reads glyph and icon tables from profile/airootfs (../../profile).
nv=$( pkgver=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/packages/delayos-shell-native/PKGBUILD" | grep -E '^(pkgver|pkgrel)=')"; echo "$pkgver-$pkgrel" )
if ! ls "$CPOOL"/delayos-shell-native-"$nv"-*.pkg.tar.zst >/dev/null 2>&1 \
   && ! bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -q "^delayos-shell-native-$nv/\$"; then
  log "delayos-shell-native $nv: building the native shell and libdelayui from source"
  DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" --no-chroot local:delayos-shell-native \
    || die "delayos-shell-native (the native shell) failed to build"
fi
# The apps in C++ (packages/delayos-apps-native: Settings, Store, Files, Notepad, Calculator, Task Manager, Drivers,
# Welcome, Mac/Android apps, NoBrowser ...; the /usr/bin launchers of delayos-apps start them when they are installed):
# built when the pool lacks the PKGBUILD version (after libdelayui above, which it links against). 2026.12.12 and
# earlier ISOs did not carry it: the apps ran as their Python/QML versions.
av=$( pkgver=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/packages/delayos-apps-native/PKGBUILD" | grep -E '^(pkgver|pkgrel)=')"; echo "$pkgver-$pkgrel" )
if ! ls "$CPOOL"/delayos-apps-native-"$av"-*.pkg.tar.zst >/dev/null 2>&1 \
   && ! bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -q "^delayos-apps-native-$av/\$"; then
  log "delayos-apps-native $av: building the C++ apps from source"
  DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" --no-chroot local:delayos-apps-native \
    || die "delayos-apps-native (the C++ apps) failed to build"
fi
CONTENT_NAMES=(delayos-settings-base delayos-branding delayos-shell delayos-desktopmenu delayos-apps delayos-winsetup delayos-mirrorlist libdelayui delayos-shell-native delayos-apps-native)
HAVE_KEYRING=0
# (in the pool as a file, or only in its database when the pool was pulled from the published repository)
if ls "$CPOOL"/delayos-keyring-[0-9]*.pkg.tar.zst >/dev/null 2>&1 \
   || bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -q '^delayos-keyring-[0-9]'; then
  HAVE_KEYRING=1; CONTENT_NAMES+=(delayos-keyring delayos-desktop)
else
  warn "No DelayOS repository key (tools/make-delayos-repo-key.sh): the ISO is built without delayos-keyring,"
  warn "installed systems will NOT use the [delayos] repository and will not receive DelayOS updates."
fi
CONTENT_FILES=()
for n in "${CONTENT_NAMES[@]}"; do
  rm -f "$LOCALREPO/$n"-[0-9]*.pkg.tar.zst
  f=$(ls "$CPOOL/$n"-[0-9]*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  if [[ ! -f $f ]]; then
    # unchanged since it was published and this pool only has the database (pulled above): the file
    # comes from the repository (sha256 + repository key checked)
    f=$(bash "$HERE/tools/repo-fetch.sh" --dest "$CPOOL" "$n" | tail -n1) || f=""
  fi
  [[ -f $f ]] || die "$n was not built"
  cp "$f" "$LOCALREPO/"; CONTENT_FILES+=("$f")
done
# Content packages the Delay Store installs on demand (DelayStrap): built and published with the others, but not
# in packages.x86_64, so they stay off the image. Their files leave the overlay like the rest (strip below).
STORE_ONLY_FILES=()
for n in delayos-delaystrap; do
  f=$(ls "$CPOOL/$n"-[0-9]*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  if [[ ! -f $f ]]; then f=$(bash "$HERE/tools/repo-fetch.sh" --dest "$CPOOL" "$n" | tail -n1) || f=""; fi
  [[ -f $f ]] || die "$n was not built"
  STORE_ONLY_FILES+=("$f")
done

# Arch packages DelayOS rebuilds from Arch's PKGBUILD with a change of its own (packages/<name>, pkgrel <arch>.1,
# e.g. mangohud without the mangoplot-only python-matplotlib/python-numpy dependencies, round 18 diet; polkit
# with the fix for English prompts after the first authentication, 12-14): built
# into the pool in the clean chroot when the pool lacks that version, then put into the local repository,
# which is listed before Arch's repositories.
for n in mangohud lib32-mangohud polkit; do
  want=$( pkgver=; pkgrel=; eval "$(sed 's/\r$//' "$HERE/packages/$n/PKGBUILD" | grep -E '^(pkgver|pkgrel)=')"; echo "$pkgver-$pkgrel" )
  archv=$(LC_ALL=C pacman -Si "$n" 2>/dev/null | sed -n 's/^Version *: *//p' | head -n1)
  [[ ${archv%-*} == "${want%-*}" ]] || warn "$n: Arch has $archv, packages/$n is $want: update packages/$n/PKGBUILD to Arch's release"
  rm -f "$LOCALREPO/$n"-[0-9]*.pkg.tar.zst
  f=$(ls "$CPOOL/$n-$want"-*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  if [[ ! -f $f ]] && bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -qx "$n-$want/"; then
    f=$(bash "$HERE/tools/repo-fetch.sh" --dest "$CPOOL" "$n" | tail -n1) || f=""
  fi
  if [[ ! -f $f ]]; then
    log "$n $want: building from packages/$n"
    DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" "local:$n" || die "$n failed to build"
    f=$(ls "$CPOOL/$n-$want"-*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  fi
  [[ -f $f ]] || die "$n $want was not built"
  cp "$f" "$LOCALREPO/"
done

# Delay Engine's Proton (proton-delayos, packages-medium.x86_64): not in the Arch repositories and too
# long to build here, so it is taken from the published [delayos] repository (sha256 + repository key
# checked). In the local repository the medium step below resolves its dependencies against the Arch
# repositories like any other medium package; it is not in packages.x86_64, so it stays off the image.
# Without it the ISO is built anyway: delay-open falls back to umu/Wine.
if in_medium proton-delayos; then
  rm -rf "$WORK/proton-fetch"; mkdir -p "$WORK/proton-fetch"
  if bash "$HERE/tools/repo-fetch.sh" --dest "$WORK/proton-fetch" proton-delayos >/dev/null; then
    rm -f "$LOCALREPO"/proton-delayos-[0-9]*.pkg.tar.{zst,xz}{,.sig}
    pf=$(ls "$WORK/proton-fetch"/proton-delayos-[0-9]*.pkg.tar.zst | head -n1)
    log "Taking $(basename "$pf") from the published [delayos] repository"
    # Diet for the medium: what Proton does not need at run time goes (debug symbols, import/static
    # libraries, headers, pkg-config files). files/share/wine/{mono,gecko} stay: their versions must match
    # Proton's own Wine (the Arch wine-mono/wine-gecko are versioned for wine-staging). The package is
    # written again under the same file name with a new .MTREE and size; its repository signature no longer
    # fits, which is fine: the local repository (SigLevel Optional TrustAll) and the medium repository
    # (delay-medium: SigLevel Never) do not check it.
    px="$WORK/proton-repack"; rm -rf "$px"; mkdir -p "$px"
    psz0=$(stat -c %s "$pf")
    if bsdtar -xpf "$pf" -C "$px" && [[ -f $px/.PKGINFO ]]; then
      pt="$px/usr/share/steam/compatibilitytools.d/proton-delayos"
      if [[ -d $pt/files ]]; then
        find "$pt" -type f \( -name '*.debug' -o -name '*.pdb' -o -name '*.a' -o -name '*.la' \) \
          ! -path "$pt/files/share/wine/*" -delete || true
        find "$pt/files" -depth -type d \( -name debug -o -name .debug -o -name include -o -name pkgconfig \) \
          ! -path "$pt/files/share/wine/*" -exec rm -rf {} + || true
      fi
      isz=$(cd "$px" && du -sk --apparent-size --exclude=.PKGINFO --exclude=.MTREE --exclude=.BUILDINFO --exclude=.INSTALL . | cut -f1)
      sed -i "s/^size = .*/size = $(( isz * 1024 ))/" "$px/.PKGINFO"
      meta=(.PKGINFO); for m in .BUILDINFO .INSTALL .CHANGELOG; do [[ -f $px/$m ]] && meta+=("$m"); done
      if (cd "$px" && rm -f .MTREE \
            && LANG=C bsdtar -czf .MTREE --format=mtree --options='!all,use-set,type,uid,gid,mode,time,size,md5,sha256,link' "${meta[@]}" * \
            && LANG=C bsdtar -cf - .MTREE "${meta[@]}" * | zstd -q -T0 -19 --long=27 -o "$pf.new"); then
        # Our own build is already stripped: the repack then removes nothing and can come out larger than the
        # published file (2026.12.06.1: 296.6 MB -> 301.7 MB). The smaller one goes on the medium.
        if (( $(stat -c %s "$pf.new") < psz0 )); then
          mv -f "$pf.new" "$pf"
          log "proton-delayos for the medium: $(( psz0 / 1048576 )) MB -> $(( $(stat -c %s "$pf") / 1048576 )) MB (debug files, static libraries, headers removed)"
        else
          log "proton-delayos for the medium: the repack is not smaller ($(( $(stat -c %s "$pf.new") / 1048576 )) MB, published $(( psz0 / 1048576 )) MB): kept as published"
          rm -f "$pf.new"
        fi
        # xz for the medium: done for every medium package in the medium step (medium_xz). The xz -9e -T0
        # that stood here split the stream into blocks and lost to zstd: 2026.12.12 carried Proton as zstd.
      else
        rm -f "$pf.new"; warn "proton-delayos could not be repacked: the package goes on the medium as published"
      fi
    else
      warn "proton-delayos could not be unpacked: the package goes on the medium as published"
    fi
    rm -rf "$px"
    cp "$pf" "$LOCALREPO/"
  else
    warn "proton-delayos could not be downloaded or verified: the ISO is built without it (delay-open uses umu/Wine)"
  fi
  rm -rf "$WORK/proton-fetch"
fi

log "Collecting built packages into $LOCALREPO"
find "/home/$BUILDER/.cache/yay" "/home/$BUILDER/yay" -name '*.pkg.tar.zst' ! -name '*-debug-*' ! -name 'calamares-[0-9]*' -exec cp -u -t "$LOCALREPO/" {} + 2>/dev/null || true
rm -f "$LOCALREPO"/delayos-local.db* "$LOCALREPO"/delayos-local.files*
# The cache can hold several releases. A lexical glob puts r8 after r14.
# Let pacman's version comparison decide, independent of the file order.
# A previously used work directory may still contain an older installer.
[[ -n $installer_pkg && -s $installer_pkg ]] || die "Calamares was not built"
local_pkgs=("$installer_pkg")
for f in "$LOCALREPO"/*.pkg.tar.{zst,xz}; do
  [[ -f $f && ${f##*/} != calamares-[0-9]* ]] || continue
  local_pkgs+=("$f")
done
repo-add -q --prevent-downgrade "$LOCALREPO/delayos-local.db.tar.gz" "${local_pkgs[@]}"
# The local repo is unsigned (SigLevel Optional TrustAll). A signature left in the host package cache for the
# same file name (someone installed that package from [delayos] on this machine) makes pacman check it and
# stop: "key F407A5C43C12D54C could not be looked up remotely" (12-14 rebuild, libdelayui).
while read -r cdir; do
  for f in "$LOCALREPO"/*.pkg.tar.*; do
    [[ $f == *.sig || -e $f.sig ]] || rm -f "$cdir/${f##*/}.sig"
  done
done < <(pacman-conf CacheDir 2>/dev/null)

# AUR packages that Lite removes (minimal-remove.list) come back on "switch to Full" (delay-edition restore)
# only from a repository: the Arch repositories do not have them, so they go into the [delayos] pool
# (published with tools/repo-publish.sh after the build, like the content packages). A version the pool
# already has is left alone.
AURLITE=()
while read -r n _; do
  n=${n%%@*}; [[ -z $n || $n == \#* || $n == !* ]] && continue
  grep -qxE "\??$n(@pool)?" <(sed 's/#.*//; s/ //g' "$HERE/aur-packages.txt") || continue
  f=""
  for c in "$LOCALREPO/$n"-*.pkg.tar.zst; do
    [[ -f $c && $(bsdtar -xOf "$c" .PKGINFO 2>/dev/null | sed -n 's/^pkgname = //p') == "$n" ]] && f=$c
  done
  if [[ -z $f ]]; then
    # moved to the Arch repositories (umu-launcher: multilib, python-pyclip: extra): the AUR step installed it
    # from there and the switch to Full gets it from there as well
    pacman -Si "$n" >/dev/null 2>&1 && continue
    warn "$n (removed by Lite) was not built: switching Lite to Full cannot bring it back"; continue
  fi
  v=$(bsdtar -xOf "$f" .PKGINFO | sed -n 's/^pkgver = //p')
  bsdtar -tf "$CPOOL/delayos.db.tar.gz" 2>/dev/null | grep -qx "$n-$v/" || AURLITE+=("$f")
done < "$HERE/profile/airootfs/usr/share/delayos/minimal-remove.list"
if (( ${#AURLITE[@]} )); then
  DELAYOS_REPO_STATE="$REPO_STATE" bash "$HERE/tools/repo-build.sh" import "${AURLITE[@]}" \
    || warn "the AUR packages Lite removes could not be put into the [delayos] pool"
fi

# ------------------------------------------------------- assemble the profile
log "Assembling profile (Arch releng + DelayOS overlay)"
rm -rf "$PROFILE"
cp -a /usr/share/archiso/configs/releng "$PROFILE"
rm -f "$PROFILE/packages.x86_64" "$PROFILE/airootfs/etc/mkinitcpio.d/linux.preset"
cp -a "$HERE/profile/." "$PROFILE/"
# Keep the recovery menu, but only Plymouth should draw a loading logo.
# In legacy BIOS mode the graphical menu also forced two extra mode changes.
sed -i -e 's/^UI vesamenu\.c32$/UI menu.c32/' -e '/^MENU BACKGROUND /d' \
  -e 's/^MENU VSHIFT .*/MENU VSHIFT 2/' -e 's/^MENU TABMSGROW .*/MENU TABMSGROW 16/' \
  -e 's/^MENU CMDLINEROW .*/MENU CMDLINEROW 16/' -e 's/^MENU HELPMSGROW .*/MENU HELPMSGROW 18/' \
  -e 's/^MENU HELPMSGENDROW .*/MENU HELPMSGENDROW 22/' "$PROFILE/syslinux/archiso_head.cfg"

sed -i "s|@LOCALREPO@|$LOCALREPO|" "$PROFILE/pacman.conf"

# What the content packages ship leaves the overlay (pacstrap would stop on a file that exists
# already) together with its file_permissions entry. What stays in airootfs is live-ISO-only:
# installer configuration, live autologin (packages/delayos-live-only.list).
bash "$HERE/tools/content-pkgs.sh" strip "$PROFILE/airootfs" "$PROFILE/profiledef.sh" "${CONTENT_FILES[@]}" "${STORE_ONLY_FILES[@]}"
# packages.x86_64 lists the content packages; the keyring and the meta package need the repository key
(( HAVE_KEYRING )) && printf '%s\n' delayos-keyring delayos-desktop >> "$PROFILE/packages.x86_64"

# Anti-cheat kernel packages ride along on the ISO; `delay-eac setup` installs them on demand
if (( ${#EAC_FILES[@]} )); then
  install -d "$PROFILE/airootfs/var/cache/delayos/eac-pkgs"
  cp "${EAC_FILES[@]}" "$LOCALREPO"/delayos-sb-signed-*.pkg.tar.zst "$PROFILE/airootfs/var/cache/delayos/eac-pkgs/"
  echo delayos-sb-signed >> "$PROFILE/packages.x86_64"
fi
# x86-64-v3 build of the kernel (DELAYOS_KERNEL_V3=1): installed on demand by `delay-cpu-opt kernel install`
if (( ${#V3_FILES[@]} )); then
  install -d "$PROFILE/airootfs/var/cache/delayos/kernel-v3"
  cp "${V3_FILES[@]}" "$PROFILE/airootfs/var/cache/delayos/kernel-v3/"
fi
# Signed GRUB + kernel image for Secure Boot next to the hidden Windows (delay-winsetup)
(( SBG_BUILT )) && echo delayos-sb-general >> "$PROFILE/packages.x86_64"

# Recovery environment "DelayOS 복구" (docs/ko/recovery.md): a second, small archiso system (kernel +
# initramfs + squashfs, about 400 MB) built in netboot mode from recovery/profile with the same
# linux-delayos package. It rides in the image under /usr/share/delayos/recovery/image; the
# installer copies it to the hidden recovery partition. Rebuilt only when recovery/, the three
# tools it carries or the kernel package changed (a few minutes). Only unsigned test builds may opt out with DELAYOS_RECOVERY=0.
RECOVERY_BUILT=0
if [[ ${DELAYOS_RECOVERY:-1} == 1 ]]; then
  log "Building the recovery environment (DelayOS 복구)"
  sed "s|@LOCALREPO@|$LOCALREPO|" "$HERE/profile/pacman.conf" > "$WORK/recovery-pacman.conf"
  if RE_WORK="$WORK/recovery" RE_PACMAN_CONF="$WORK/recovery-pacman.conf" \
     bash "$HERE/recovery/build-recovery.sh" "$WORK/recovery/image"; then
    # The recovery partition boots under Secure Boot only with the signed copy of THIS build's
    # kernel image: delay-deploy takes vmlinuz-linux-delayos.signed when the SHA-256 of the
    # recovery kernel matches, else it installs the unsigned one ("잘못된 shim 로더 서명").
    re_k=$(ls "$WORK/recovery/image/delayos-re/boot/x86_64"/vmlinuz-* 2>/dev/null | head -n1 || true)
    KPKG=$(ls "$KDIR"/linux-delayos-[0-9]*.pkg.tar.zst | head -n1)
    k_sum=$(bsdtar -xOf "$KPKG" 'usr/lib/modules/*/vmlinuz' | sha256sum | cut -d' ' -f1)
    if [[ -z $re_k || $(sha256sum "$re_k" | cut -d' ' -f1) != "$k_sum" ]]; then
      log "The recovery kernel is not the kernel of this build: rebuilding the recovery environment"
      RE_WORK="$WORK/recovery" RE_PACMAN_CONF="$WORK/recovery-pacman.conf" DELAYOS_RE_REBUILD=1 \
        bash "$HERE/recovery/build-recovery.sh" "$WORK/recovery/image" || die "the recovery environment failed to build"
      re_k=$(ls "$WORK/recovery/image/delayos-re/boot/x86_64"/vmlinuz-* 2>/dev/null | head -n1 || true)
      [[ -n $re_k && $(sha256sum "$re_k" | cut -d' ' -f1) == "$k_sum" ]] \
        || die "the recovery environment does not carry $(basename "$KPKG") (it would not boot with Secure Boot)"
    fi
    # About 400 MB that do not compress: on the medium next to the live image (/delayos/recovery,
    # put there after mkarchiso), not inside airootfs.sfs, which must stay under 4 GiB. The live
    # system reaches it through this link; the installer replaces the link in the new system with
    # the files themselves (/usr/lib/delayos/delay-medium stage).
    install -d "$PROFILE/airootfs/usr/share/delayos/recovery"
    ln -sfn /run/archiso/bootmnt/delayos/recovery "$PROFILE/airootfs/usr/share/delayos/recovery/image"
    RECOVERY_BUILT=1
  else
    die "Recovery build failed. Refusing to silently omit the recovery partition."
  fi
fi

# Boot splash: plymouth hook in the live initramfs, theme selected inside the image
sed -i 's/\(HOOKS=([^)]*\bkms\b\)/\1 plymouth/' "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf"
grep -q plymouth "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf" || \
  sed -i 's/\(HOOKS=(base udev\)/\1 plymouth/' "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf"
# Round 15 (docs/reports/round15-iso.md): no kms hook and no PXE hooks in the LIVE initramfs (the installed
# system has its own mkinitcpio configuration). kms copied every GPU driver (amdgpu, radeon, nouveau, i915,
# xe) with all their firmware into both live initramfs images; the live session draws the splash on the
# firmware framebuffer (plymouth.use-simpledrm) and udev loads the GPU driver from the image a moment later
# anyway. The PXE hooks are for network boot, which this ISO does not offer (buildmodes=iso).
sed -i -E -e '/^HOOKS=/ s/ kms\b//' -e '/^HOOKS=/ s/ archiso_pxe_[a-z]+//g' \
  "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf"
grep -E '^HOOKS=.*\barchiso\b.*\bblock\b' "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf" >/dev/null \
  || die "live initramfs HOOKS lost archiso/block after the diet edit"
# The live 7.4 kernel decodes x86 BCJ and CRC32. Keep precompressed modules
# intact so first boot does not have to expand every driver on low-memory PCs.
live_xz=(-T1 --check=crc32)
if grep -qx 'CONFIG_XZ_DEC_X86=y' "$HERE/kernel/linux-delayos/config"; then
  live_xz+=(--x86 --lzma2=preset=9e)
else
  live_xz+=(-9e)
fi
live_conf="$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf"
# Standard VGA exposes a firmware mode with the wrong pitch on some UEFI
# virtual machines. Include its small DRM module for early PCI matching.
# Leave other GPUs to their native drivers and keep nomodeset available.
printf '\nMODULES+=(bochs)\n' >> "$live_conf"
sed -i -E '/^[[:space:]]*COMPRESSION(_OPTIONS)?=/d' "$live_conf"
printf '\nCOMPRESSION="xz"\nCOMPRESSION_OPTIONS=(%s)\n' "${live_xz[*]}" >> "$live_conf"

# DelayOS apps: ship Python bytecode, so no app compiles its sources at start (/usr is not writable
# for users, they could never cache it themselves). checked-hash stays valid whatever happens to
# file times in the image; a Python upgrade re-runs this through 70-delay-pycache.hook.
# The content packages ship their own bytecode (tools/content-pkgs.sh install); this covers
# anything under /usr/share/delayos that is still in the overlay.
if [[ -d $PROFILE/airootfs/usr/share/delayos ]]; then
  log "Precompiling DelayOS app bytecode"
  python3 -X no_debug_ranges -m compileall -q -s "$PROFILE/airootfs" -p / --invalidation-mode checked-hash \
    "$PROFILE/airootfs/usr/share/delayos" || warn "bytecode precompile failed - apps will compile at start"
fi

for p in "${BUILT[@]}"; do
  [[ " ${POOLONLY[*]} " == *" $p "* ]] && continue
  in_medium "$p" || printf '%s\n' "$p" >> "$PROFILE/packages.x86_64"
done
# the image's package names, read once for the two checks below
IMG_PKGS=$(sed -e 's/\r$//' -e 's/#.*//' -e 's/[[:space:]]//g' "$PROFILE/packages.x86_64")
# a package of packages-medium.x86_64 must not be in the image as well
for p in "${MEDIUM_PKGS[@]}"; do
  grep -qxF "$p" <<<"$IMG_PKGS" \
    && die "$p is in profile/packages.x86_64 and in profile/packages-medium.x86_64: take it out of one"
done
# linux-lts is not in the live image (delay-postinstall installs it from the network): its live preset
# (profile/airootfs/etc/mkinitcpio.d/linux-lts.preset, kept for an image that has it again) would make
# mkinitcpio -P of mkarchiso fail on a missing /boot/vmlinuz-linux-lts
if ! grep -qx 'linux-lts' <<<"$IMG_PKGS"; then
  rm -f "$PROFILE/airootfs/etc/mkinitcpio.d/linux-lts.preset"
fi
# what the installer installs from the medium; also the fallback list when the medium cannot be read
# (delay-medium install then queues them for the first start with a network)
if (( ${#MEDIUM_PKGS[@]} )); then
  install -d "$PROFILE/airootfs/usr/share/delayos"
  printf '%s' "$MEDIUM_LIST" > "$PROFILE/airootfs/usr/share/delayos/medium-packages.list"
fi
rm -f "$PROFILE/packages-medium.x86_64"
# Net install ISO: smaller live package set, the installer downloads the rest (tools/net-variant.sh)
if [[ $VARIANT == net ]]; then
  bash "$HERE/tools/net-variant.sh" profile "$HERE" "$PROFILE" "$LOCALREPO/delayos-local.db.tar.gz" "$WORK/net-medium.list" \
    || die "the net install profile could not be made"
fi

# Boot entries: releng boots "linux"; we boot linux-delayos (the only kernel of the live image: linux-lts is
# installed from the network by delay-postinstall; safe graphics = linux-delayos + nomodeset)
log "Patching boot loaders for linux-delayos"
for f in $(grep -rl 'vmlinuz-linux\b\|initramfs-linux\.img' "$PROFILE/efiboot" "$PROFILE/syslinux" "$PROFILE/grub" 2>/dev/null); do
  sed -i -e 's/vmlinuz-linux\b/vmlinuz-linux-delayos/g' \
         -e 's/initramfs-linux\.img/initramfs-linux-delayos.img/g' \
         -e 's/Arch Linux/DelayOS/g' "$f"
done
# Live kernel options: quiet, fast, no mitigations-induced FPS loss on the live USB
# plymouth.use-simpledrm: the live initramfs has no GPU drivers (they load from the squashfs), and
# Plymouth otherwise waits for one before it shows anything: splash on the firmware framebuffer
# at once. show_status=false: no "[ OK ] ..." console lines flashing between splash and desktop.
# The same options go into the GRUB entry of the Secure Boot path (tools/iso-secureboot.sh below).
# copytoram=n: archiso's default (auto) copies an image under 4 GiB into RAM on PCs with enough
# memory and then unmounts the medium. That costs minutes on a USB 2 stick, and the installer needs
# the medium: the image itself (unpackfs), the kernels and /delayos (packages, recovery environment).
# Round 18: the latency options of the installed system (delay-postinstall GRUB_CMDLINE_LINUX_DEFAULT) are on the
# live system too, so it behaves the same before installing: 1 ms USB polling for mice, keyboards and pads, no
# NVMe power-state exits, per-CPU workqueues.
# systemd.condition_needs_update=0 (2026-12-11): the live system has no /etc/.updated, so every live start ran the
# ConditionNeedsUpdate= units before sysinit.target (systemd-journal-catalog-update, systemd-sysusers; ldconfig is
# masked below for the same reason), each reading its program and data from the xz image only to redo what
# pacman's hooks did when the image was built. The option answers that condition with "no" for this boot.
# cgroup.memory=nokmem,nosocket (kopt 2026-12-12): kernel slab and socket buffers are not charged to memory cgroups;
# nothing here sets per-cgroup memory limits that need them, and the charging cost every allocation: VM cyclictest avg
# -6%, hackbench -11%, idle RAM -10 MB. Installed systems: delay-postinstall (asked of its owner).
LIVE_OPTS='quiet splash plymouth.use-simpledrm systemd.show_status=false rd.systemd.show_status=false loglevel=3 rd.udev.log_level=3 vt.global_cursor_default=0 nowatchdog split_lock_detect=off module_blacklist=pcspkr i915.modeset=1 amdgpu.modeset=1 nvme_load=yes copytoram=n cow_spacesize=10G nvme_core.default_ps_max_latency_us=0 workqueue.power_efficient=false usbhid.mousepoll=1 usbhid.kbpoll=1 usbhid.jspoll=1 skew_tick=1 cgroup.memory=nokmem,nosocket systemd.condition_needs_update=0'
# Flavor (the user's decision, 2026-12-05): two ISOs with the same packages and image, only the default
# language differs. global: English live session (the image as it is), second entry Korean (delay.lang=ko).
# ko: every live entry carries delay.lang=ko (Korean session, installer, Asia/Seoul, Korean input from the
# first start: /usr/lib/delayos/delay-livelang), second entry English (delay.lang=en; delay-livelang reads
# the last delay.lang= of the command line). delay.flavor=ko: defaults of the Korean ISO that do not follow the
# language (Start 모든 앱 as the full-screen grid: delay-livelang for the live session, delay-postinstall for the
# installed system). The file name says which one it is (iso_version below).
if [[ $FLAVOR == ko ]]; then
  LIVE_OPTS="$LIVE_OPTS delay.lang=ko delay.flavor=ko"; ALT_LANG=en; ALT_TITLE='Start DelayOS in English'; ALT_HELP='DelayOS in English.'
else
  ALT_LANG=ko; ALT_TITLE='Start DelayOS in Korean'; ALT_HELP='DelayOS in Korean.'
fi
VTAG=$FLAVOR; (( UNSIGNED )) && VTAG+=-UNSIGNED
sed -i "s/^iso_version=\"\(.*\)\"\$/iso_version=\"\1-$VTAG\"/" "$PROFILE/profiledef.sh"
grep -q "^iso_version=.*-$VTAG\"\$" "$PROFILE/profiledef.sh" || die "profiledef.sh: could not put the flavor ($VTAG) into iso_version"
# The ISO's version goes into the image (and from there into the installed system): Settings › 정보 shows it
# next to the version of the DelayOS packages (os-release only says "rolling").
install -d "$PROFILE/airootfs/var/lib/delay"
( eval "$(grep -m1 "^iso_version=" "$PROFILE/profiledef.sh")"; echo "${iso_version%%-*}" ) > "$PROFILE/airootfs/var/lib/delay/image-version"
if (( UNSIGNED )); then
  # the volume label too (what a file manager shows for the stick): DELAYOS_YYYYMM_UNSIGNED, 23 of 32 characters
  sed -i 's/^iso_label="\(.*\)"$/iso_label="\1_UNSIGNED"/' "$PROFILE/profiledef.sh"
  grep -q '^iso_label=.*_UNSIGNED"$' "$PROFILE/profiledef.sh" || die "profiledef.sh: could not mark iso_label UNSIGNED"
fi
log "Flavor: $FLAVOR"
for f in $(grep -rl 'archisobasedir' "$PROFILE/efiboot" "$PROFILE/syslinux" "$PROFILE/grub"); do
  sed -i "s/archisosearchuuid=%ARCHISO_UUID%/& $LIVE_OPTS/" "$f"
done
# Safe mode (docs/ko/compatibility.md): firmware framebuffer only (nomodeset), quiet splash, for GPUs or
# firmware the drivers cannot bring up (black screen, hang at the logo). The desktop then runs in
# the light software-rendering mode (delay-render-detect). BIOS: an extra syslinux entry (menu:
# Tab/arrow keys while it starts); UEFI: tools/iso-secureboot.sh adds the same to its GRUB menu.
SAFE_OPTS=$(echo " $LIVE_OPTS " | sed -e 's/ i915.modeset=1 / /; s/ amdgpu.modeset=1 / /')
SAFE_OPTS="${SAFE_OPTS# }nomodeset fbcon=vc:2-63"
f="$PROFILE/syslinux/archiso_sys-linux.cfg"
if [[ -f $f ]] && ! grep -q '^LABEL delaysafe' "$f"; then
  # archiso 92 named the entry "LABEL arch" (was "arch64") and ends APPEND with %KERNEL_PARAMS%: both forms
  # are matched, and the placeholder stays at the end of the safe entry too.
  # vga=791 (VESA 1024x768, BIOS only): syslinux starts the kernel in VGA text mode, and with nomodeset the
  # desktop has no screen then (simpledrm needs a VESA framebuffer). A card without that mode shows the
  # kernel's mode list for 30 s and goes on in text mode, as it would without the option.
  SAFE_OPTS="$SAFE_OPTS vga=791" perl -0pi -e 'my $s = $ENV{SAFE_OPTS};
    s{(^LABEL arch(?:64)?\n.*?^APPEND [^\n]*\n)}{ my $b = $1; my $c = $b;
      $c =~ s/^LABEL arch(?:64)?$/LABEL delaysafe/m;
      $c =~ s/^MENU LABEL .*$/MENU LABEL DelayOS (safe mode: basic graphics)/m;
      $c =~ s/^(APPEND archisobasedir=\S+ archisosearchuuid=\S+).*?( %KERNEL_PARAMS%)?$/$1 $s$2/m;
      $c =~ s/^TEXT HELP\n.*?^ENDTEXT\n//ms;
      "$b\n$c" }mse' "$f"
  grep -q '^LABEL delaysafe' "$f" || warn "syslinux: no safe-mode entry added (archiso_sys-linux.cfg changed?)"
fi
# Language (docs/ko/i18n.md): the first entry starts the English live session (the default), the second one
# the Korean session (delay.lang=ko: /usr/lib/delayos/delay-livelang). The menus wait 5 seconds (below).
# BIOS: a copy of the main syslinux entry right after it; UEFI without the signed GRUB: a copy of the main
# systemd-boot entry; UEFI with it: tools/iso-secureboot/grub.cfg has both entries itself.
if [[ -f $f ]] && ! grep -q '^LABEL delayko' "$f"; then
  ALT_LANG="$ALT_LANG" perl -0pi -e '
    s{(^LABEL arch(?:64)?\n.*?^APPEND [^\n]*\n)}{ my $b = $1; my $c = $b;
      $b =~ s/^MENU LABEL .*$/MENU LABEL DelayOS/m;
      $c =~ s/^LABEL arch(?:64)?$/LABEL delayko/m;
      $c =~ s/^MENU LABEL .*$/MENU LABEL DelayOS ($ENV{ALT_LANG})/m;
      $c =~ s/^(APPEND [^\n]*?)( %KERNEL_PARAMS%)?$/$1 delay.lang=$ENV{ALT_LANG}$2/m;
      $c =~ s/^TEXT HELP\n.*?^ENDTEXT\n//ms;
      "$b\n$c" }mse' "$f"
  grep -q '^LABEL delayko' "$f" || warn "syslinux: no Korean entry added (archiso_sys-linux.cfg changed?)"
fi
# BIOS menu in plain words for people coming from Windows (round 17): "Start DelayOS" first (the welcome
# window of the live session offers Install / Try it first), safe graphics second, Korean, "Boot from hard
# disk", "Restart"; speech, Memtest, hardware information and power off under "Advanced options". Title
# DelayOS, a visible countdown, one short help line. The entries are rebuilt from releng's own blocks
# (their LINUX/INITRD/APPEND lines, patched above), so the kernel options stay what the patches made them.
H="$PROFILE/syslinux/archiso_head.cfg" T="$PROFILE/syslinux/archiso_tail.cfg"
if [[ -f $f && -f $T ]]; then
  perl -0pi -e 's/^MENU TITLE .*$/MENU TITLE DelayOS/m;
    s/^MENU AUTOBOOT .*\n//m; s/^(MENU TITLE .*\n)/$1MENU AUTOBOOT Starting DelayOS in # second{,s}...\n/m;
    s/^MENU MARGIN .*$/MENU MARGIN 6/m' "$H" 2>/dev/null
  F="$f" T="$T" ALT_TITLE="$ALT_TITLE" ALT_HELP="$ALT_HELP" perl -e '
    sub rd { local $/; open my $h, "<", $_[0] or die "$_[0]: $!"; <$h> }
    sub blocks { my %b; my @o; for my $x (split /(?=^LABEL )/m, $_[0]) { next unless $x =~ /^LABEL (\S+)/; $b{$1} = $x; push @o, $1 } return (\%b, \@o) }
    sub entry { my ($blk, $label, $help) = @_; return "" unless defined $blk; my $c = $blk;
      $c =~ s/^TEXT HELP\n.*?^ENDTEXT\n//msg; $c =~ s/^MENU (?:DEFAULT|LABEL .*)\n//mg; $c =~ s/^#.*\n//mg; $c =~ s/\n*\z/\n/;
      my $h = $help ? "TEXT HELP\n$help\nENDTEXT\n" : "";
      $c =~ s/^(LABEL \S+\n)/$1MENU LABEL $label\n$h/m; return "$c\n" }
    my ($s, $so) = blocks(rd($ENV{F})); my ($t, $to) = blocks(rd($ENV{T}));
    my ($main) = grep { /^arch(?:64)?$/ } @$so; my ($speech) = grep { /speech|access/ } @$so;
    die "no main entry\n" unless $main;
    my $help = "Press Enter to start DelayOS. You can install it from the desktop.";
    my $sys = entry($s->{$main}, "Start DelayOS", $help) =~ s/^(LABEL \S+\n)/$1MENU DEFAULT\n/mr;
    $sys .= entry($s->{delaysafe}, "Start DelayOS (safe graphics)", "For a black screen or a frozen logo: basic graphics.");
    $sys .= entry($s->{delayko}, $ENV{ALT_TITLE}, $ENV{ALT_HELP});
    my $tail = entry($t->{existing}, "Boot from hard disk", "Start the system that is installed on this PC.");
    $tail .= entry($t->{reboot}, "Restart", "");
    $tail .= "MENU BEGIN advanced\nMENU TITLE Advanced options\nMENU LABEL Advanced options >\n\n";
    $tail .= entry($s->{$speech}, "Start DelayOS with a screen reader", "") if $speech;
    $tail .= entry($t->{memtest}, "Memory test (Memtest86+)", "");
    $tail .= entry($t->{hdt}, "Hardware information", "");
    $tail .= entry($t->{poweroff}, "Power off", "");
    $tail .= "LABEL back\nMENU LABEL < Back\nMENU EXIT\n\nMENU END\n";
    # whatever releng has before its first LABEL (comments) stays at the top of each file
    my ($sh) = rd($ENV{F}) =~ /\A(.*?)(?=^LABEL )/ms; my ($th) = rd($ENV{T}) =~ /\A(.*?)(?=^LABEL )/ms;
    open my $o, ">", $ENV{F} or die; print $o ($sh // ""), $sys; close $o;
    open $o, ">", $ENV{T} or die; print $o ($th // ""), $tail; close $o;
  ' || warn "syslinux: the plain-words menu could not be written (releng layout changed?)"
fi
E="$PROFILE/efiboot/loader/entries"
main_entry=$(grep -l 'archisobasedir' "$E"/*.conf 2>/dev/null | grep -v -e speech -e accessibility | sort | head -n1 || true)
if [[ -f $main_entry ]]; then
  sed -i 's/^title .*/title    Start DelayOS/' "$main_entry"
  # file name sorts right after the main entry ("01-archiso-linux" < "01-archiso-x-ko") and before "02-..."
  sed -e "s/^title .*/title    $ALT_TITLE/" -e "/^options/s/\$/ delay.lang=$ALT_LANG/" "$main_entry" > "$E/01-archiso-x-ko.conf"
  # safe graphics (nomodeset) as in the BIOS menu, for an ISO without the signed GRUB (tools/iso-secureboot.sh
  # has its own safe entry); sorts right after the Korean one
  if grep -qF -- "$LIVE_OPTS" "$main_entry"; then
    LIVE_OPTS="$LIVE_OPTS" SAFE_OPTS="$SAFE_OPTS video=efifb:1024x768" perl -pe 's/^title .*/title    Start DelayOS (safe graphics)/;
      s/\Q$ENV{LIVE_OPTS}\E/$ENV{SAFE_OPTS}/ if /^options/' "$main_entry" > "$E/01-archiso-x-safe.conf"
  else
    warn "systemd-boot: live options not found in $(basename "$main_entry") (no safe-graphics entry added)"
  fi
  # The order on screen: systemd-boot sorts by sort-key first, and entries with the same sort-key (the
  # copies above inherit the main entry's) newest id first: the default "Start DelayOS" came last of the
  # three (2026.12.05 ISOs). Own keys, as in the BIOS menu: Start, safe graphics, the other language.
  for ek in "$(basename "$main_entry"):01a" 01-archiso-x-safe.conf:01b 01-archiso-x-ko.conf:01c; do
    ef="$E/${ek%%:*}"; [[ -f $ef ]] || continue
    if grep -q '^sort-key' "$ef"; then sed -i "s/^sort-key .*/sort-key ${ek##*:}/" "$ef"
    else sed -i "/^title /a sort-key ${ek##*:}" "$ef"; fi
  done
  if grep -q '^default' "$PROFILE/efiboot/loader/loader.conf" 2>/dev/null; then
    sed -i "s/^default .*/default $(basename "$main_entry")/" "$PROFILE/efiboot/loader/loader.conf"
  else
    echo "default $(basename "$main_entry")" >> "$PROFILE/efiboot/loader/loader.conf"
  fi
else
  warn "systemd-boot: no live entry found in $E (no Korean entry added)"
fi
# NVMe behind Intel VMD ("RST"/"VMD" on in the firmware, the default on many laptops since 11th gen):
# the disk only appears with the vmd driver, which mkinitcpio's block hook does not pull in.
echo 'MODULES+=(vmd)' >> "$PROFILE/airootfs/etc/mkinitcpio.conf.d/archiso.conf"

# Services (releng uses systemd-networkd/iwd; we use NetworkManager + SDDM)
W="$PROFILE/airootfs/etc/systemd/system"
rm -f "$W/multi-user.target.wants/"{systemd-networkd,systemd-resolved,iwd}.service \
      "$W/sockets.target.wants/systemd-networkd.socket" \
      "$W/network-online.target.wants/systemd-networkd-wait-online.service" \
      "$W/systemd-networkd-wait-online.service.wants/"* 2>/dev/null || true
rm -rf "$W/getty@tty1.service.d" "$PROFILE/airootfs/etc/systemd/network" 2>/dev/null || true
# releng also enables units of packages DelayOS does not install (cloud-init, the Hyper-V daemons):
# links to nothing in every image and every installed system
rm -rf "$W/cloud-init.target.wants" 2>/dev/null || true
rm -f "$W/multi-user.target.wants/"hv_{fcopy,kvp,vss}_daemon.service 2>/dev/null || true
# Round 15 (docs/reports/round15-system.md), also no-ops when releng does not ship the link:
#  - reflector: not installed (a dangling link in every installed system);
#  - qemu-guest-agent / spice-vdagentd: see the VM guest tools below (their udev rules start them);
#  - sshd: nothing on the live medium uses it (the test tools talk to VMware Tools), but its
#    sshdgenkeys.service made new host keys (RSA 3072) at every live boot, next to the desktop
#    starting; delay-postinstall removed the link from installed systems already.
rm -f "$W/multi-user.target.wants/"{reflector,qemu-guest-agent,spice-vdagentd,sshd}.service 2>/dev/null || true
mkdir -p "$W/multi-user.target.wants" "$W/bluetooth.target.wants" "$W/timers.target.wants"
ln -sf /usr/lib/systemd/system/sddm.service            "$W/display-manager.service"
for s in NetworkManager bluetooth power-profiles-daemon ananicy-cpp irqbalance; do
  ln -sf "/usr/lib/systemd/system/$s.service" "$W/multi-user.target.wants/$s.service"
done
ln -sf /etc/systemd/system/delay-firstboot.service "$W/multi-user.target.wants/delay-firstboot.service"
ln -sf /usr/lib/systemd/system/fstrim.timer "$W/timers.target.wants/fstrim.timer"
# thermald: Intel CPUs only (its drop-in), as on the installed system (delay-postinstall)
for s in rtkit-daemon scx_loader thermald; do
  ln -sf "/usr/lib/systemd/system/$s.service" "$W/multi-user.target.wants/$s.service"
done
# NetworkManager-dispatcher is D-Bus activated (the alias below, what its [Install] section does):
# NetworkManager starts it for the first event and it leaves again when idle. The multi-user.target
# link only started it once more at every boot for nothing (round 15).
ln -sf /usr/lib/systemd/system/NetworkManager-dispatcher.service "$W/dbus-org.freedesktop.nm-dispatcher.service"
# (no delay-eac-facts link: it runs from delay-eac-facts.timer a minute after boot, timers.target.d drop-in, round 15)
# live session language from the boot menu entry (delay.lang=, ConditionKernelCommandLine)
ln -sf /etc/systemd/system/delay-livelang.service "$W/multi-user.target.wants/delay-livelang.service"
ln -sf /usr/lib/systemd/system/bluetooth.service "$W/dbus-org.bluez.service"
# VM guest tools (each unit has its own ConditionVirtualization, so they idle on real hardware).
# qemu-guest-agent and spice-vdagentd are NOT enabled here: they have no such condition and
# qemu-guest-agent waits 90 s for /dev/virtio-ports/org.qemu.guest_agent.0 on every machine
# that is not a QEMU guest. Their own udev rules start them when the virtio port exists.
for s in vmtoolsd vmware-vmblock-fuse vboxservice; do
  ln -sf "/usr/lib/systemd/system/$s.service" "$W/multi-user.target.wants/$s.service"
done
# pacman already runs ldconfig after every transaction; ldconfig.service only repeats it
# (ConditionNeedsUpdate is always true on the live overlay) and cost 7.5 s of every live boot
ln -sf /dev/null "$W/ldconfig.service"
# Boot was stuck 2 minutes in systemd-networkd-wait-online (we use NetworkManager), and
# systemd-loop@ tried to loop-attach the CD drive: mask both, plus networkd itself
for s in systemd-networkd-wait-online.service systemd-networkd.service systemd-networkd.socket \
         systemd-networkd-varlink.socket systemd-networkd-varlink-metrics.socket systemd-networkd-resolve-hook.socket \
         systemd-loop@.service NetworkManager-wait-online.service systemd-time-wait-sync.service; do
  ln -sf /dev/null "$W/$s"
done

# Time zone UTC (the installer asks for the real one), hardware clock left as UTC. The language of the image
# is English (profile/airootfs/etc/locale.conf); Korean (boot entry delay.lang=ko): delay-livelang sets
# Asia/Seoul for the live session and as the installer's suggestion.
ln -sf /usr/share/zoneinfo/UTC "$PROFILE/airootfs/etc/localtime"

# Boot menu (round 19): hidden, the first entry starts after one second (UEFI: tools/iso-secureboot/grub.cfg,
# Esc/F4/Shift shows the menu). BIOS: syslinux shows only its countdown line for that second, any key opens
# the menu. ALLOWOPTIONS 0: Esc in the syslinux menu otherwise leaves it for the "boot:" prompt, where the PC
# just waits (seen with Esc pressed repeatedly); the price is no Tab editing of an entry in the BIOS menu.
# The systemd-boot entries below are replaced by tools/iso-secureboot.sh.
sed -i 's/^timeout .*/timeout 5/' "$PROFILE/efiboot/loader/loader.conf" 2>/dev/null || true
grep -q '^timeout' "$PROFILE/efiboot/loader/loader.conf" || echo 'timeout 5' >> "$PROFILE/efiboot/loader/loader.conf"
for f in "$PROFILE"/syslinux/*.cfg; do
  sed -i -e 's/^TIMEOUT .*/TIMEOUT 10/' -e 's/^PROMPT .*/PROMPT 0/' -e '/^MENU HIDDEN/d' -e '/^ALLOWOPTIONS /d' \
      -e '/^TIMEOUT /a MENU HIDDEN' -e '/^TIMEOUT /a ALLOWOPTIONS 0' "$f"
done
for f in "$PROFILE"/grub/*.cfg; do
  sed -i 's/^\(\s*\)set timeout=.*/\1set timeout=5/' "$f" 2>/dev/null || true
done


# -------------------------------------------------------------------- diet
# docs/reports/diet.md. The image is installed with the NoExtract rules of
# profile/airootfs/etc/pacman.d/delayos-noextract.conf: no manual/info pages, no package
# documentation, only the Korean and English translations, no unused static libraries
# (/usr/share/licenses stays). The same file is in the image (delayos-settings-base) and the
# installed system includes it from /etc/pacman.conf (delay-postinstall), so there is one list.
# Only the pacman.conf of the live image gets the rules: the recovery environment and the packages
# on the medium are built as before (delay-postinstall prunes the medium packages after installing).
DIET_RULES="$HERE/profile/airootfs/etc/pacman.d/delayos-noextract.conf"
if [[ ${DELAYOS_DIET:-1} == 1 && -f $DIET_RULES ]]; then
  log "Diet: NoExtract rules for the live image"
  sed -e 's/\r$//' -e '/^NoExtract[[:space:]]*=/!d' "$DIET_RULES" > "$WORK/diet-noextract.conf"
  # Only add the QLogic SCSI firmware to the existing live set. Keep
  # these build-time exclusions out of the installed pacman configuration.
  echo 'NoExtract = usr/lib/firmware/qed/* usr/lib/firmware/ql2*_fw.bin* usr/lib/firmware/cbfw-*.bin* usr/lib/firmware/ctfw-*.bin* usr/lib/firmware/ct2fw-*.bin*' >> "$WORK/diet-noextract.conf"
  [[ -s $WORK/diet-noextract.conf ]] || die "no NoExtract lines in $DIET_RULES"
  sed -i "/^\[options\]/r $WORK/diet-noextract.conf" "$PROFILE/pacman.conf"
  grep -q '^NoExtract' "$PROFILE/pacman.conf" || die "the NoExtract rules did not reach $PROFILE/pacman.conf"
  rm -f "$WORK/diet-noextract.conf"
fi

# ------------------------------------------------- precompiled QML / Python of the DelayOS apps
# docs/reports/optimize-apps.md (round 5): .qmlc/.jsc files next to the QML sources of the apps, the
# shell modules and the plasmoids, made by the Qt that is in the image, so that the first start of
# every app (and of plasmashell) does not compile them. They have to be made inside the image root
# after all packages are installed and before the squashfs is written: mkarchiso runs
# /root/customize_airootfs.sh in the image chroot exactly there (and removes the script). The files
# are generated, they belong to no package and are never in the repository; on installed systems
# the pacman hook 70-delay-pycache.hook rebuilds them after updates.
#
# Clock epoch (docs/bughunt/area-d.md, 2nd pass): systemd moves the clock forward to the mtime of
# /usr/lib/clock-epoch at every boot (a PC with a dead RTC battery then starts near the right date).
# mkarchiso sets that mtime to SOURCE_DATE_EPOCH, which is a label of the build (ISO version, file
# dates), often a round date and, for 2026.12.01, nine hours AFTER the real build: every start of that
# ISO and of systems installed from it began in the future ("Time jumped backwards", shadow.timer
# "timestamp in the future"; offline it stayed there). The same script therefore sets the mtime to the
# real time of the build, which is never in the future. Nothing else reads it, so everything else is
# as reproducible as before; for a bit-identical rebuild give the first build's value as
# DELAYOS_CLOCK_EPOCH=<seconds> (used as it is unless it is later than now).
CLOCK_NOW=$(date +%s)
CLOCK_EPOCH=${DELAYOS_CLOCK_EPOCH:-$CLOCK_NOW}
[[ $CLOCK_EPOCH =~ ^[0-9]+$ ]] || die "DELAYOS_CLOCK_EPOCH must be seconds since 1970 (got '$CLOCK_EPOCH')"
if (( CLOCK_EPOCH > CLOCK_NOW )); then warn "DELAYOS_CLOCK_EPOCH is in the future: using the real time"; CLOCK_EPOCH=$CLOCK_NOW; fi
if [[ ${SOURCE_DATE_EPOCH:-} =~ ^[0-9]+$ ]] && (( SOURCE_DATE_EPOCH > CLOCK_NOW + 300 )); then
  warn "SOURCE_DATE_EPOCH ($(date -u -d "@$SOURCE_DATE_EPOCH" '+%F %R') UTC) is later than now ($(date -u -d "@$CLOCK_NOW" '+%F %R') UTC): the ISO version and file dates carry it, the clock epoch does not"
fi
if grep -q 'customize_airootfs.sh' "$(command -v mkarchiso)"; then
  install -d -m750 "$PROFILE/airootfs/root"
  cat > "$PROFILE/airootfs/root/customize_airootfs.sh" <<'CUSTOMIZE'
#!/bin/sh
if [ -f /usr/share/delayos/apps/common/delay-cache-build ]; then
  /bin/sh /usr/share/delayos/apps/common/delay-cache-build
  echo "delay-cache-build: $(find /usr/share/delayos /usr/lib/qt6/qml/DelayUI /usr/lib/qt6/qml/DelayShell /usr/share/plasma/plasmoids -name '*.qmlc' 2>/dev/null | wc -l) .qmlc files"
fi
# Delay Cursor as the default pointer theme (68-delay-cursor.hook does this on updates; pacstrap installs the
# hook in the same transaction as the theme, so it did not run for the image)
if [ -f /usr/share/icons/Delay-Cursor/index.theme ]; then mkdir -p /usr/share/icons/default; printf '[Icon Theme]\nInherits=Delay-Cursor\n' > /usr/share/icons/default/index.theme
  echo "default pointer theme: Delay-Cursor"
fi
touch -m -d @__DELAY_CLOCK_EPOCH__ /usr/lib/clock-epoch && echo "clock epoch: $(date -u -r /usr/lib/clock-epoch '+%F %T') UTC"
if [ -f /root/delay-web-strip.sh ]; then bash /root/delay-web-strip.sh; rm -f /root/delay-web-strip.sh; fi
# No broken links in the image: a NoExtract rule that drops the target of a link (2026-12-09: nvidia
# bootloader-570.144 -> bootloader-535.113.01 broke mkinitcpio on NVIDIA PCs) stops the build here.
# Allowed: links into /dev, /proc, /run (exist at run time), the recovery image link (made on the medium by
# delay-medium), the Papirus 32x32/64x64 folders (left out on purpose, delayos-noextract.conf) and two links
# Arch's own packages ship broken (qt6-connectivity sdpscanner6, python-jaraco.collections LICENSE).
broken=$(find / -xdev -xtype l 2>/dev/null | while IFS= read -r l; do
  t=$(readlink "$l")
  case $t in /dev/*|/proc/*|/run/*|../proc/*|../run/*) continue ;; esac
  case $l in /usr/share/delayos/recovery/image|/usr/share/icons/Papirus/*|/usr/share/icons/Papirus-Dark/*) continue ;; esac
  # a licence link into /usr/share/doc (dropped by NoExtract; 2026-12-11: openvpn COPYING, COPYRIGHT.GPL) is harmless
  case $l:$t in /usr/share/licenses/*:/usr/share/doc/*) continue ;; esac
  case $l in /usr/bin/sdpscanner6|/usr/share/licenses/python-jaraco.collections/LICENSE|/usr/share/licenses/lib32-e2fsprogs) continue ;; esac
  echo "$l -> $t"
done)
if [ -n "$broken" ]; then echo "BROKEN LINKS in the image:"; echo "$broken"; exit 1; fi
echo "broken links: none"
exit 0
CUSTOMIZE
  sed -i "s/@__DELAY_CLOCK_EPOCH__/@$CLOCK_EPOCH/" "$PROFILE/airootfs/root/customize_airootfs.sh"
  # Kernel headers and compilers are not in the image any more (round 18): the modules DelayOS ships come
  # ready-built with the kernel (linux-delayos-nvidia-open, -xpadneo, -v4l2loopback), so nothing in the image
  # needs DKMS. Something installed later that does brings them from the network (delay-online-setup devtools).
  cat > "$PROFILE/airootfs/root/delay-web-strip.sh" <<'STRIP'
#!/bin/bash
# build.sh: runs in the image chroot (customize_airootfs.sh), then removed
set -u
export LC_ALL=C
# Qt WebEngine (about 280 MB installed) should not be in the image at all: delayos-settings-base provides
# signon-ui, the only thing that pulled it in (purpose -> kaccounts-integration -> signon-ui). Should anything
# bring it in again, it goes here, with KDE's online-accounts pieces that only it needed, unless something else
# in the image still requires it (logged). (The image has no web browser; the one users install brings its own engine.)
# kaccounts-integration stays: purpose (the Share menu) needs it.
# only a package installed under its own name: signon-ui is also provided by delayos-settings-base, which must stay
web=(); for p in qt6-webengine qt6-webview signon-ui kaccounts-providers; do [[ $(pacman -Qq "$p" 2>/dev/null) == "$p" ]] && web+=("$p"); done
if (( ${#web[@]} )); then
  if wout=$(pacman -Rsp --print-format '%n' "${web[@]}" 2>&1); then
    pacman -Rs --noconfirm --noprogressbar "${web[@]}" >/dev/null && echo "web stack: removed $(echo $wout)"
  else
    echo "web stack: KEPT ($(echo "$wout" | grep -m3 -iE 'breaks|required' | tr '\n' ' '))"
  fi
fi
exit 0
STRIP
else
  warn "this mkarchiso has no customize_airootfs.sh step any more: the QML cache is not prebuilt (apps compile their QML at first start)"
fi

# ------------------------------------------------------------------- build
# mkarchiso's work directory: an interrupted run leaves /proc, /sys, /dev of this machine mounted
# inside (see --clean above), and a stale one would make mkarchiso skip steps
clean_archiso_tmp() {
  [[ -e $WORK/archiso-tmp ]] || return 0
  findmnt -rno TARGET | awk -v p="$WORK/archiso-tmp/" 'index($0, p) == 1' | sort -r | while read -r m; do umount -R "$m" 2>/dev/null || umount -R -l "$m" || true; done
  findmnt -rno TARGET | awk -v p="$WORK/archiso-tmp/" 'index($0, p) == 1 { f = 1 } END { exit !f }' \
    && die "$WORK/archiso-tmp still has mounted file systems inside (findmnt -R). Unmount them or reboot, then run again."
  rm -rf --one-file-system "$WORK/archiso-tmp"
}
clean_archiso_tmp
log "Building ISO (this takes a while)"
# no -r: the package database of the image is needed below (clean_archiso_tmp removes the directory)
# (net: its own folder first, mkarchiso names it like the full ISO; renamed to *-net.iso at the end)
ISO_OUT=$OUT; [[ $VARIANT == net ]] && { ISO_OUT=$WORK/out-net; rm -rf "$ISO_OUT"; mkdir -p "$ISO_OUT"; }
# Kernel pins (12-12: the 2026.12.12 ISO had linux-delayos 7.3.7-7, [delayos] still 7.3.7-4, so installing
# the NVIDIA driver after setup wanted to downgrade the kernel and failed). Two checks before the image is made:
#  1. every package this ISO carries that requires linux-delayos*=V has that kernel at V next to it;
#  2. the module packages installed from the network after setup (only -nvidia-open: the ISO carries no NVIDIA
#     driver) require the kernel this ISO installs. If not, publish the kernel set with the ISO first
#     (tools/repo-publish.sh); DELAYOS_KERNEL_REPO_GAP_OK=1 builds anyway (test ISOs only).
kpin_check() {
  local f d k v have bad=0 dirs=("$LOCALREPO" "$PROFILE/airootfs/var/cache/delayos/eac-pkgs" "$PROFILE/airootfs/var/cache/delayos/kernel-v3")
  declare -A kv=()
  for f in $(find "${dirs[@]}" -maxdepth 1 -name 'linux-delayos*.pkg.tar.zst' 2>/dev/null); do
    k=$(bsdtar -xOf "$f" .PKGINFO | sed -n 's/^pkgname = //p'); v=$(bsdtar -xOf "$f" .PKGINFO | sed -n 's/^pkgver = //p')
    [[ -z ${kv[$k]:-} || $(vercmp "$v" "${kv[$k]}") -gt 0 ]] && kv[$k]=$v
  done
  for f in $(find "${dirs[@]}" -maxdepth 1 -name '*.pkg.tar.zst' 2>/dev/null); do
    while read -r d; do
      k=${d%%=*}; v=${d#*=}; have=${kv[$k]:-}
      [[ $have == "$v" ]] || { warn "$(basename "$f") requires $k=$v, this ISO has ${have:-no $k}"; bad=1; }
    done < <(bsdtar -xOf "$f" .PKGINFO | sed -n 's/^depend = \(linux-delayos[a-z0-9-]*=.*\)/\1/p' | grep -v -E -- '-(headers)=')
  done
  (( bad )) && die "kernel module packages pinned to another kernel version would be installed (above)"
  local want=${kv[linux-delayos]:-} pub
  [[ -n $want ]] || return 0
  pub=$(bash "$HERE/tools/repo-fetch.sh" --depends linux-delayos-nvidia-open 2>/dev/null | sed -n 's/^linux-delayos=//p' | head -n1) || true
  if [[ -z $pub ]]; then
    warn "could not read linux-delayos-nvidia-open from the published [delayos] (offline?): kernel pin not checked"
  elif [[ $pub != "$want" ]]; then
    local m="the published linux-delayos-nvidia-open requires linux-delayos=$pub, this ISO installs $want: the NVIDIA driver could not be installed after setup. Publish the linux-delayos $want set (+ delayos-sb-general) first"
    [[ ${DELAYOS_KERNEL_REPO_GAP_OK:-0} == 1 ]] && warn "$m (DELAYOS_KERNEL_REPO_GAP_OK=1: building anyway)" || die "$m, or set DELAYOS_KERNEL_REPO_GAP_OK=1 for a test ISO"
  fi
}
kpin_check

# The staging tree has no snapper configurations. Skip only the build-time snapshot hooks.
SNAP_PAC_SKIP=1 mkarchiso -v -w "$WORK/archiso-tmp" -o "$ISO_OUT" "$PROFILE"
# Inspect the assembled root. A host-side ldd check cannot prove image compatibility.
python3 -I "$HERE/tools/check-installer-abi.py" "$WORK/archiso-tmp/x86_64/airootfs" ||
  die "Calamares and the live partitioning tools must use the same kpmcore ABI"
# The clock epoch of the image must not be later than the build (CLOCK_EPOCH above). A mkarchiso that sets
# it after the customize step, or has no such step, would bring the future date back without a word.
ce=$(stat -c %Y "$WORK/archiso-tmp/x86_64/airootfs/usr/lib/clock-epoch" 2>/dev/null || echo 0)
if (( ce > $(date +%s) )); then
  die "the image's /usr/lib/clock-epoch ($(date -u -d "@$ce" '+%F %R') UTC) is in the future: build with SOURCE_DATE_EPOCH not later than now"
fi

# never a personal ISO (one that carries third-party software is not for publishing)
ISO=$(ls -t "$ISO_OUT"/delayos-*.iso | grep -vi personal | head -1)

# ------------------------------------------- /delayos: what rides next to the live image
# Packages of profile/packages-medium.x86_64 with everything they need that the image does not
# have (resolved against the package database of the image that was just built), as a pacman
# repository the installer installs from, and the recovery environment. Reason and use:
# profile/airootfs/usr/lib/delayos/delay-medium, docs/ko/secure-boot.md ("4 GiB").
MEDIUM="$WORK/medium"
rm -rf "$MEDIUM" "$WORK/medium-db"; mkdir -p "$MEDIUM"
# net: only the AUR packages ride along (tools/net-variant.sh), without their dependencies (the
# installer resolves them against the online repositories)
NODEPS=()
if [[ $VARIANT == net ]]; then
  MEDIUM_PKGS=(); MEDIUM_LIST=$(cat "$WORK/net-medium.list"); NODEPS=(-dd)
  while read -r n _; do [[ -n $n ]] && MEDIUM_PKGS+=("$n"); done < "$WORK/net-medium.list"
fi
if (( ${#MEDIUM_PKGS[@]} )); then
  log "Collecting the packages that ride on the medium (${MEDIUM_PKGS[*]})"
  IMGDB="$WORK/archiso-tmp/x86_64/airootfs/var/lib/pacman/local"
  [[ -d $IMGDB ]] || die "mkarchiso left no package database ($IMGDB)"
  mkdir -p "$WORK/medium-db" "$MEDIUM/pkgs"
  cp -a "$IMGDB" "$WORK/medium-db/local"
  mpac=(pacman --config "$PROFILE/pacman.conf" --dbpath "$WORK/medium-db" --noconfirm --noprogressbar)
  "${mpac[@]}" -Sy >/dev/null
  # AUR packages that did not build (optional ones) cannot be installed: leave them out
  want=()
  for p in "${MEDIUM_PKGS[@]}"; do
    if "${mpac[@]}" -Si "$p" >/dev/null 2>&1; then
      want+=("$p")
    else
      if (( ! UNSIGNED )) && [[ $VARIANT == full ]]; then
        die "Missing offline package $p in the full release"
      fi
      warn "$p (packages-medium.x86_64) is in no repository: left out"
      MEDIUM_LIST=$(grep -v "^$p\( \|$\)" <<<"$MEDIUM_LIST" || true)$'\n'
      continue
    fi
    # kernel headers (none on the medium today; once linux-lts-headers rode here) must be those of the
    # kernel in the image; the mirror may have moved on since mkarchiso ran. DKMS would otherwise
    # build for a kernel that is not installed.
    if [[ $p == *-headers ]]; then
      # -Q does not take --noprogressbar (the mpac options): it failed, and with set -e + pipefail the build ended silently
      kv=$(pacman --dbpath "$WORK/medium-db" -Q "${p%-headers}" 2>/dev/null | awk '{print $2}' || true)
      # no early "exit" in awk: pacman would die of SIGPIPE and pipefail + set -e end the build silently
      hv=$(LC_ALL=C "${mpac[@]}" -Si "$p" 2>/dev/null | awk -F': ' '/^Version/ && !v {v=$2} END {print v}' || true)
      if [[ -z $kv || $kv != "$hv" ]]; then
        warn "$p $hv does not match ${p%-headers} ${kv:-(not in the image)}: left out"
        unset 'want[-1]'; MEDIUM_LIST=$(grep -v "^$p\( \|$\)" <<<"$MEDIUM_LIST" || true)$'\n'
      fi
    fi
  done
  "${mpac[@]}" -Sw "${NODEPS[@]}" "${want[@]}" >/dev/null || die "could not download the packages for the medium"
  # %l: where pacman takes the file from, a file:// URL once it is in the cache or in the local repo
  while read -r loc; do
    [[ $loc == file://* ]] || die "not downloaded: $loc"
    f=${loc#file://}
    # ":" (epoch) cannot be stored on FAT32: the same name rule as the GitHub repository
    n=$(basename "$f"); cp "$f" "$MEDIUM/pkgs/${n//[^A-Za-z0-9._+-]/.}"
  done < <("${mpac[@]}" -Sp "${NODEPS[@]}" --print-format '%l' "${want[@]}")
  # The ISO stores these files as they are (no second compression), so each one is packed again with
  # xz -9e, plain and with the x86 BCJ filter, single-threaded (-T0 splits into blocks and loses), and
  # the smallest of zstd / xz / xz+BCJ stays. Same tar inside: pacman reads .pkg.tar.xz like .zst. The
  # medium repository does not check signatures (SigLevel Never). 2026.12.12 (55 packages): 595.9 MB ->
  # 548.4 MB, every one smaller (podman 27.0 -> 17.4 MB, Proton 296.6 -> 286.6 MB). Install unpacks xz
  # a little slower than zstd. DELAYOS_MEDIUM_XZ=0 leaves them as zstd.
  if [[ ${DELAYOS_MEDIUM_XZ:-1} != 0 ]]; then
    msz0=$(du -sb "$MEDIUM/pkgs" | cut -f1)
    medium_xz() (
      # xargs starts a fresh shell. Without pipefail a failed decoder can produce
      # a valid, truncated xz stream. Only discard the source after a tar hash match.
      set -euo pipefail
      local f=$1 x=${1%.zst}.xz b=${1%.zst}.xz.bcj expected actual
      trap 'rm -f -- "$b" "$x.tmp"' EXIT
      expected=$(zstd -dcq -- "$f" | sha256sum)
      zstd -dcq -- "$f" | xz -9e -T1 -c > "$x.tmp"
      zstd -dcq -- "$f" | xz --x86 --lzma2=preset=9e -T1 -c > "$b"
      if (( $(stat -c %s "$b") < $(stat -c %s "$x.tmp") )); then mv -f -- "$b" "$x.tmp"; fi
      if (( $(stat -c %s "$x.tmp") < $(stat -c %s "$f") )); then
        actual=$(xz -dcq -- "$x.tmp" | sha256sum)
        [[ $actual == "$expected" ]] || { echo "Repacked tar differs: $f" >&2; exit 1; }
        mv -f -- "$x.tmp" "$x"
        rm -- "$f"
      fi
    )
    export -f medium_xz
    # Each worker runs one xz at a time. Keep room for the rest of the build on small machines.
    available_kib=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
    xz_workers=$(( (${available_kib:-0} - 1048576) / 786432 ))
    (( xz_workers >= 1 )) || xz_workers=1
    (( xz_workers <= 6 )) || xz_workers=6
    find "$MEDIUM/pkgs" -maxdepth 1 -type f -name '*.pkg.tar.zst' -print0 |
      xargs -0 -r -P "$xz_workers" -n 1 bash -c 'medium_xz "$1"' _
    log "Medium packages packed again with xz: $(( msz0 / 1048576 )) MB -> $(( $(du -sb "$MEDIUM/pkgs" | cut -f1) / 1048576 )) MB"
  fi
  # a database under the plain name pacman asks for: no symbolic links, FAT32 has none
  repo-add -q --prevent-downgrade "$MEDIUM/pkgs/delayos-medium.db.tar.gz" $(compgen -G "$MEDIUM/pkgs/*.pkg.tar.zst"; compgen -G "$MEDIUM/pkgs/*.pkg.tar.xz")
  rm -f "$MEDIUM/pkgs/delayos-medium.db" "$MEDIUM/pkgs"/delayos-medium.files* "$MEDIUM/pkgs"/*.old
  mv "$MEDIUM/pkgs/delayos-medium.db.tar.gz" "$MEDIUM/pkgs/delayos-medium.db"
  sed '/^$/d' <<<"$MEDIUM_LIST" > "$MEDIUM/pkgs/install.list"
  rm -rf "$WORK/medium-db"
  log "Medium packages: $(compgen -G "$MEDIUM/pkgs/*.pkg.tar.[zx]*" | wc -l) files, $(du -sh "$MEDIUM/pkgs" | cut -f1)"
fi
if (( RECOVERY_BUILT )); then
  mkdir -p "$MEDIUM/recovery"
  cp -a "$WORK/recovery/image/delayos-re" "$MEDIUM/recovery/"
  rm -f "$MEDIUM/recovery/delayos-re/.stamp"
  # The recovery kernel is the linux-delayos of the live image, byte for byte (checked above): the medium
  # carries only its SHA-256 (19 MB less). delay-medium stage and delay-deploy take the file from
  # usr/lib/modules/*/vmlinuz of the system that is being installed (or of the live image).
  for re_k in "$MEDIUM/recovery/delayos-re/boot/x86_64"/vmlinuz-*; do
    [[ -f $re_k ]] || continue
    echo "$(sha256sum "$re_k" | cut -d' ' -f1)  $(basename "$re_k")" > "$MEDIUM/recovery/delayos-re/boot/x86_64/kernel.sha256"
    rm -f "$re_k"
  done
fi
if [[ -n $(ls -A "$MEDIUM") ]]; then
  bash "$HERE/tools/iso-medium.sh" --iso "$ISO" --out "$ISO.medium" --dir "$MEDIUM" \
    || { rm -f "$ISO.medium"; die "/delayos could not be added to the ISO"; }
  mv -f "$ISO.medium" "$ISO"
fi

# ------------------------------------------- Secure Boot for the live/install medium itself
# docs/ko/secure-boot.md. mkarchiso wrote an ISO that starts through the unsigned systemd-boot (UEFI
# with Secure Boot off) and syslinux (BIOS). With the general keys, its EFI boot path becomes
#   shim (Microsoft-signed, shim-signed) -> GRUB -> linux-delayos, both signed with the DelayOS
#   general key (the files of delayos-sb-general built above: no private key is used here),
# so the same medium starts with Secure Boot on or off; BIOS boot stays as it is. Only the public
# CA certificate (delayos-general-ca.cer) goes onto the medium, for MokManager's "Enroll key from disk".
ISO_SB=0
if (( SBG_BUILT )); then
  SHIM_PKG=$(ls -t "$LOCALREPO"/shim-signed*.pkg.tar.zst 2>/dev/null | head -n1 || true)
  SBG_PKG=$(ls -t "$LOCALREPO"/delayos-sb-general-*.pkg.tar.zst | head -n1)
  if [[ -f $SHIM_PKG ]]; then
    log "Making the ISO start with Secure Boot on (shim + DelayOS general key)"
    if ! bash "$HERE/tools/iso-secureboot.sh" --iso "$ISO" --out "$ISO.sb" --sb-pkg "$SBG_PKG" --shim-pkg "$SHIM_PKG" --opts "$LIVE_OPTS" --flavor "$FLAVOR" --work "$WORK/iso-secureboot"; then
      rm -f "$ISO.sb"
      die "The Secure Boot boot path could not be put on the ISO. $ISO is left as mkarchiso wrote it: it starts with Secure Boot off only."
    fi
    mv -f "$ISO.sb" "$ISO"
    rm -rf "$WORK/iso-secureboot"
    ISO_SB=1
  else
    warn "shim-signed was not built (aur-packages.txt): the ISO starts with Secure Boot OFF only"
  fi
else
  warn "No general Secure Boot keys: the ISO is not signed and starts with Secure Boot OFF only (docs/ko/secure-boot.md)"
fi
# the check at the start found the keys, so a release ISO that still is not signed (shim missing, signing
# skipped) is an error, not a warning: it is kept for inspection, renamed UNSIGNED so it cannot be published
if (( ! ISO_SB && ! UNSIGNED )); then
  mv -f "$ISO" "${ISO%-x86_64.iso}-UNSIGNED-x86_64.iso"
  die "The ISO was not signed for Secure Boot (see the warnings above). Kept as ${ISO%-x86_64.iso}-UNSIGNED-x86_64.iso: not for publishing."
fi

# A file of 4 GiB or more (airootfs.sfs grew): a stick made by copying the files (Rufus "ISO mode")
# would be NTFS with a chain loader instead of FAT32 and not start on many PCs. Stop here rather
# than ship that: move packages to profile/packages-medium.x86_64. DELAYOS_ALLOW_BIG=1 builds it anyway.
if ! bash "$HERE/tools/iso-medium.sh" --check "$ISO"; then
  [[ ${DELAYOS_ALLOW_BIG:-0} == 1 ]] || die "$ISO is left where it is but must not be released (see above; DELAYOS_ALLOW_BIG=1 to accept)"
  warn "DELAYOS_ALLOW_BIG=1: this ISO only works written as an image (dd, Rufus DD mode, balenaEtcher)"
fi

if (( RECOVERY_BUILT )); then
  release_check=(--kernel-sha256 "$k_sum")
  (( UNSIGNED )) || release_check+=(--release)
  if [[ $VARIANT == full && $UNSIGNED == 0 ]]; then
    release_check+=(--offline-list "$HERE/profile/packages-medium.x86_64")
  fi
  TMPDIR="$WORK" python3 -I "$HERE/tools/verify-iso.py" "$ISO" --live-root "$WORK/archiso-tmp/x86_64/airootfs" --medium "$MEDIUM" "${release_check[@]}" \
    || die "Recovery, gaming runtime, offline packages or size check failed. Do not publish this ISO."
fi
# The verifier needs both the live root and the staged offline files.
clean_archiso_tmp
rm -rf "$MEDIUM"

if [[ $VARIANT == net ]]; then
  mv -f "$ISO" "$OUT/$(basename "${ISO%.iso}")-net.iso"; ISO="$OUT/$(basename "${ISO%.iso}")-net.iso"
fi
( cd "$OUT" && sha256sum "$(basename "$ISO")" > "$(basename "$ISO").sha256" )
log "Done: $ISO"
(( ISO_SB )) && log "Secure Boot: the ISO starts with Secure Boot on. First start on a PC: MokManager > Enroll key from disk > delayos-general-ca.cer"
log "Publish the packages of this ISO now (tools/repo-publish.sh): until then the [delayos] repository can be older than what this ISO installs"
log "Write it to a USB stick with Rufus/Ventoy (Windows) or: dd if=$ISO of=/dev/sdX bs=4M status=progress oflag=sync"
