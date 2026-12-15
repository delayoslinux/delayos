#!/usr/bin/env bash
# Builds packages for the DelayOS pacman repositories into the local pool (docs/ko/packaging.md).
# Run as root on Arch Linux (the build VM). Nothing is signed or uploaded here: tools/repo-publish.sh.
#
#   tools/repo-build.sh [options] <target>...
#
# Targets
#   content        delayos-settings-base, -branding, -shell, -apps, -winsetup, -keyring, -mirrorlist,
#                  -desktop   (arch "any", only into [delayos]; unchanged packages are skipped)
#   pahole         pahole with the merged-LTO-CU fix (the kernel needs it)          -> [delayos]
#   kernel         linux-delayos (generic) / linux-delayos-v3, -v4, -znver4, -znver5        -> matching repo
#                  (+ the NVIDIA user space of its modules: nvidia-utils, nvidia-580xx-utils -> [delayos])
#   sb-general     delayos-sb-general for the linux-delayos in the pool (needs DELAYOS_KEYS) -> [delayos]
#   curated        every package of packages/repo/curated.list, rebuilt per level   -> level repos
#   pkg:<name>     one Arch package (by pkgbase), rebuilt per level                  -> level repos
#   local:<dir>    a PKGBUILD directory below packages/                              -> [delayos]
#   proton         proton-delayos (hours, 60 GB disk: see packages/proton-delayos)   -> [delayos]
#   all            content pahole kernel curated
#   import <file>...   put packages built elsewhere into the pool (no rebuild); must be the only target
#   list           show what the pool holds
#
# Options
#   --level L[,L]  generic, v3, v4, znver4 or all. Default: generic for kernel, the levels named in
#                  curated.list for curated, v3 for pkg:<name>
#   --no-chroot    build with makepkg on this machine instead of a devtools clean chroot
#                  (containers without systemd-nspawn, e.g. GitHub Actions)
#   --force        rebuild even when the pool already has this version (pkgrel .N goes up)
#   --nocheck      skip check() (also automatic when this CPU cannot run the level)
#   --jobs N       parallel compile jobs (default: all cores)
#
# Environment: DELAYOS_REPO_STATE (default /var/lib/delayos-repo), DELAYOS_KEYS (Secure Boot keys for
# delayos-sb-general, default /root/delayos-keys), DELAYOS_PKGVER (version of the content packages).
set -euo pipefail
# 하는 일: DelayOS pacman 저장소에 올릴 패키지를 빌드해 로컬 풀에 모아요 (서명과 업로드는 하지 않아요).
# 부르는 곳: build.sh, tools/repo-update.sh, .github/workflows/packages.yml.
# 참고: 이 머리말은 사용법으로 찍히는 줄 범위(sed -n 으로 $0 을 읽는 줄) 밖에 있어야 해서 여기에 있어요.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
# shellcheck source=tools/repo-common.sh
. "$HERE/repo-common.sh"

USE_CHROOT=1; FORCE=0; NOCHECK=0; LEVELSEL=""
TARGETS=()
while (( $# )); do
  case "$1" in
    --level) LEVELSEL=${2:?}; shift ;;
    --level=*) LEVELSEL=${1#*=} ;;
    --no-chroot) USE_CHROOT=0 ;;
    --force) FORCE=1 ;;
    --nocheck) NOCHECK=1 ;;
    --jobs) export DELAYOS_JOBS=${2:?}; shift ;;
    -h|--help) sed -n '2,33p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    -*) die "unknown option $1" ;;
    *) TARGETS+=("$1") ;;
  esac
  shift
done
(( ${#TARGETS[@]} )) || { sed -n '2,33p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

if [[ ${TARGETS[*]} == list ]]; then
  for l in "${LEVELS[@]}"; do
    echo "[$(repo_name "$l")]  $(pool_dir "$l")"
    db_list "$(db_file "$l")" | awk '{printf "  %-34s %s\n", $1, $2}'
  done
  exit 0
fi

# import <file>...: packages that were built elsewhere (an earlier kernel build, build.sh's local repo)
# go into the pool without rebuilding. linux-delayos-v3/-v4/-znver4 find their repository by name;
# everything else goes to [delayos] or to the one level given with --level.
if [[ ${TARGETS[0]} == import ]]; then
  (( ${#TARGETS[@]} > 1 )) || die "usage: repo-build.sh [--level L] import <file.pkg.tar.zst>..."
  command -v repo-add >/dev/null || die "repo-add is missing (pacman)"
  for f in "${TARGETS[@]:1}"; do
    [[ -f $f ]] || die "no such file: $f"
    n=$(pkg_field "$f" pkgname); v=$(pkg_field "$f" pkgver)
    [[ -n $n && -n $v ]] || die "$f is not a pacman package"
    case "$n" in
      # the kernel of a level with its headers and ready-built modules (-nvidia-open, -xpadneo, ...)
      linux-delayos-v3|linux-delayos-v3-*) l=v3 ;;
      linux-delayos-v4|linux-delayos-v4-*) l=v4 ;;
      linux-delayos-znver4|linux-delayos-znver4-*) l=znver4 ;;
      linux-delayos-znver5|linux-delayos-znver5-*) l=znver5 ;;
      *) l=${LEVELSEL:-generic}; valid_level "$l" || die "import takes one level (--level v3), got '$l'" ;;
    esac
    a=$(pkg_field "$f" arch)
    [[ $l == generic && $a == x86_64_v* ]] && die "$n is built for $a: it does not belong in [delayos] (use --level)"
    log "$n $v -> [$(repo_name "$l")]"
    pool_add "$l" "$f"
  done
  exit 0
fi

[[ $EUID -eq 0 ]] || die "Run as root: sudo $0"
[[ -f /etc/arch-release ]] || die "This must run on Arch Linux"

WORK="$STATE/work"
SRC="$WORK/tree"          # a copy of the repository the builder user may read, LF line endings
FAILED=()

host_setup() {
  local need=(base-devel git libarchive pacman-contrib)
  (( USE_CHROOT )) && need+=(devtools)
  pacman -S --noconfirm --needed "${need[@]}" >/dev/null
  ensure_builder
  mkdir -p "$WORK" "$STATE/conf" "$POOL"
  ensure_pool generic
  # the builder reads the pool (pacman -U of its own results) and the chroot binds it
  chmod 755 "$STATE" "$POOL" "$WORK"
  rm -rf "$SRC"; mkdir -p "$SRC/profile"
  cp -a "$REPO_ROOT/packages" "$REPO_ROOT/tools" "$REPO_ROOT/kernel" "$SRC/"
  cp -a "$REPO_ROOT/profile/airootfs" "$REPO_ROOT/profile/profiledef.sh" "$SRC/profile/"
  # SVG sources of the Delay Cursor (tools/content-generate.sh -> make-delay-cursor.sh)
  mkdir -p "$SRC/assets-src"; cp -a "$REPO_ROOT/assets-src/cursors" "$SRC/assets-src/"
  find "$SRC/packages" "$SRC/tools" "$SRC/kernel" "$SRC/profile/profiledef.sh" -type f \
    \( -name PKGBUILD -o -name '*.sh' -o -name '*.list' -o -name '*.install' -o -name '*-mirrorlist' \
       -o -name 'delayos-trusted' -o -name 'delayos-revoked' -o -name '*.patch' -o -name '*.template' \) \
    -exec sed -i 's/\r$//' {} +
  chown -R "$BUILDER:$BUILDER" "$SRC"
}

ensure_chroot() { # $1 = level
  local level=$1 c="$STATE/chroot/$1" mk pc
  mk=$(gen_makepkg_conf "$level"); pc=$(gen_pacman_conf "$level")
  ensure_pool "$level"; ensure_pool generic
  if [[ ! -d $c/root ]]; then
    log "Creating the $level build chroot ($c)"
    mkdir -p "$c"
    mkarchroot -C "$pc" -M "$mk" "$c/root" base-devel
  else
    install -m644 "$pc" "$c/root/etc/pacman.conf"
    install -m644 "$mk" "$c/root/etc/makepkg.conf"
  fi
  # a published pool is signed (repo-publish.sh): pacman in the chroot checks those signatures, so the
  # chroot trusts the DelayOS repository key as an installed system does (delayos-keyring). Without it a
  # new chroot stopped at "key F407A5C43C12D54C could not be looked up remotely" (round 18 level kernels).
  local kr="$SRC/packages/delayos-keyring" fpr
  fpr=$(cut -d: -f1 "$kr/delayos-trusted" | head -n1)
  pacman-key --gpgdir "$c/root/etc/pacman.d/gnupg" --add "$kr/delayos.gpg" >/dev/null 2>&1 \
    && pacman-key --gpgdir "$c/root/etc/pacman.d/gnupg" --lsign-key "$fpr" >/dev/null 2>&1 \
    || die "cannot add the DelayOS repository key to the $level chroot"
  # makepkg reads /etc/makepkg.conf.d/*.conf after makepkg.conf (Arch keeps RUSTFLAGS in rust.conf
  # there): our settings again, sorted last, so they are the ones that count
  install -Dm644 "$mk.dropin" "$c/root/etc/makepkg.conf.d/zz-delayos.conf"
}

# run makepkg for one PKGBUILD directory; the package files end up in that directory
run_makepkg() { # $1 = level, $2 = dir, rest = makepkg arguments
  local level=$1 dir=$2 mk binds=(); shift 2
  chown -R "$BUILDER:$BUILDER" "$dir"
  rm -f "$dir"/*.pkg.tar.zst
  if (( USE_CHROOT )); then
    ensure_chroot "$level"
    binds=(-D "$(pool_dir generic)")
    [[ $level != generic ]] && binds+=(-D "$(pool_dir "$level")")
    ( cd "$dir" && makechrootpkg -c -u -r "$STATE/chroot/$level" -U "$BUILDER" "${binds[@]}" -- "$@" )
  else
    mk=$(gen_makepkg_conf "$level")
    as_builder "cd '$dir' && makepkg --config '$mk' -s -f --noconfirm $*"
  fi
}

# every package a level build produced must carry that level's architecture
check_arch() { # $1 = level, $2.. = package files
  local level=$1 want f a; shift
  want=$(level_arch "$level")
  for f in "$@"; do
    a=$(pkg_field "$f" arch)
    [[ $a == any || $a == "$want" ]] || die "$(basename "$f") is '$a', expected '$want' (PACKAGECARCH override in makepkg.conf did not work)"
  done
}

built_files() { # $1 = dir -> the package files of this build, without debug packages
  find "$1" -maxdepth 1 -name '*.pkg.tar.zst' ! -name '*-debug-[0-9]*' | sort
}

# ------------------------------------------------------------------ content packages
dir_hash() { # packages that do not come out of profile/airootfs
  find "$1" -maxdepth 1 -type f ! -name '*.pkg.tar.zst' -print0 | sort -z | xargs -0 cat | sha256sum | cut -d' ' -f1
}

build_content() {
  local ver hashes p h old mk dir files
  ver="${DELAYOS_PKGVER:-$(date -u +%Y.%m.%d.%H%M)}"
  hashes="$(pool_dir generic)/content-hashes.txt"; touch "$hashes"
  mk=$(gen_makepkg_conf generic)
  # translation tables and the Delay Cursor are generated, not committed: build.sh has made them in the tree
  # it copied (DELAYOS_CONTENT_GENERATED=1); used alone (CI, the build VM) they are made here, the same way
  if [[ ${DELAYOS_CONTENT_GENERATED:-0} != 1 ]]; then
    bash "$SRC/tools/content-generate.sh" "$SRC" || die "tools/content-generate.sh failed"
    chown -R "$BUILDER:$BUILDER" "$SRC/profile"
  fi
  local crc=0
  DELAYOS_REPO_ROOT="$SRC" bash "$SRC/tools/content-pkgs.sh" check || crc=$?
  (( crc == 1 )) && die "A file is listed in two packages (see above): fix packages/delayos-*/files.list"
  # in no list: the build goes on (the file stays in the ISO overlay as before), but say it loudly
  (( crc == 2 )) && warn "Files without a package (see above) will not be updated on installed systems: add them to a files.list"
  for p in delayos-keyring delayos-mirrorlist $(DELAYOS_REPO_ROOT="$SRC" bash "$SRC/tools/content-pkgs.sh" list) delayos-desktop; do
    dir="$SRC/packages/$p"
    if [[ $p == delayos-keyring && ! -s $dir/delayos.gpg ]]; then
      warn "delayos-keyring: no public key yet (tools/make-delayos-repo-key.sh). Skipped: nothing can be published without it."
      continue
    fi
    if [[ -f $dir/files.list ]]; then h=$(DELAYOS_REPO_ROOT="$SRC" bash "$SRC/tools/content-pkgs.sh" hash "$p"); else h=$(dir_hash "$dir"); fi
    old=$(awk -v p="$p" '$1==p{print $2}' "$hashes")
    if (( ! FORCE )) && [[ $h == "$old" && -n $(pool_version generic "$p") ]]; then
      log "$p: unchanged ($(pool_version generic "$p"))"
      continue
    fi
    log "$p: building $ver"
    chown -R "$BUILDER:$BUILDER" "$dir"; rm -f "$dir"/*.pkg.tar.zst
    # no chroot: these packages only copy files (arch "any"), nothing is compiled
    if ! as_builder "cd '$dir' && DELAYOS_REPO_ROOT='$SRC' DELAYOS_PKGVER='$ver' makepkg --config '$mk' -f -d --noconfirm"; then
      FAILED+=("$p"); warn "$p failed to build"; continue
    fi
    mapfile -t files < <(built_files "$dir")
    # delayos-shell without its pointer theme would take the mouse pointers away from every installed PC
    if [[ $p == delayos-shell ]] && ! { bsdtar -tf "${files[0]}" | grep -qx 'usr/share/icons/Delay-Cursor/index.theme' \
         && bsdtar -tf "${files[0]}" | grep -q '^usr/share/icons/Delay-Cursor/cursors/.'; }; then
      FAILED+=("$p"); warn "$p has no usr/share/icons/Delay-Cursor (index.theme + cursors/): not added to the pool"; continue
    fi
    pool_add generic "${files[@]}"
    sed -i "/^$p /d" "$hashes"; echo "$p $h" >> "$hashes"
  done
}

# ------------------------------------------------------------------ pahole, local PKGBUILDs
# external.list in a package folder: files from outside it that its build reads (repository paths, one per line).
# They are copied into <package>/external/ at the same paths: the clean chroot only gets the package folder.
copy_external() { # $1 = package directory
  local dir=$1 p
  [[ -f $dir/external.list ]] || return 0
  rm -rf "$dir/external"
  while read -r p; do
    [[ -z $p || $p == \#* ]] && continue
    [[ -e $SRC/$p ]] || return 1
    mkdir -p "$dir/external/$(dirname "$p")"
    cp -a "$SRC/$p" "$dir/external/$p"
  done < "$dir/external.list"
}

build_local() { # $1 = directory name below packages/, rest = makepkg arguments
  local name=$1 dir files; shift
  dir="$SRC/packages/$name"
  [[ -f $dir/PKGBUILD ]] || die "packages/$name/PKGBUILD does not exist"
  log "$name -> [delayos]"
  copy_external "$dir" || { FAILED+=("$name"); warn "$name: a file of its external.list is missing"; return 1; }
  run_makepkg generic "$dir" --skippgpcheck "$@" || { FAILED+=("$name"); warn "$name failed to build"; return 1; }
  mapfile -t files < <(built_files "$dir")
  pool_add generic "${files[@]}"
}

build_pahole() {
  local want; want=$(set +eu; . "$SRC/packages/pahole/PKGBUILD" >/dev/null 2>&1; echo "${epoch:+$epoch:}$pkgver-$pkgrel")
  if (( ! FORCE )) && [[ $(pool_version generic pahole) == "$want" ]]; then log "pahole: up to date ($want)"; return 0; fi
  build_local pahole --nocheck
}

# ------------------------------------------------------------------ kernel
kernel_version() { ( set +eu; _major=; _minor=; pkgrel=; eval "$(grep -E '^(_major|_minor|pkgrel)=' "$SRC/kernel/linux-delayos/PKGBUILD")"; echo "$_major.$_minor-$pkgrel" ); }

# NVIDIA (round 18): every DelayOS kernel ships the open NVIDIA module ready-built (<kernel>-nvidia-open), and
# [delayos] carries the NVIDIA user space of exactly that version, so an Arch update of nvidia-utils can never get
# ahead of the module (pacman takes a package from the first repository that has it, [delayos] is first).
# The version: the one the generic kernel in the pool was built for, when it is this kernel version; otherwise
# (a new generic kernel) what Arch's [extra] has now. Every level of one kernel version gets the same one.
NV_USERSPACE=(extra/nvidia-utils extra/opencl-nvidia extra/nvidia-settings multilib/lib32-nvidia-utils multilib/lib32-opencl-nvidia)
nv_ver_of() { pkg_field "$1" depend | sed -n 's/^nvidia-utils=//p' | head -n1; }
kernel_nv_ver() { # $1 = level about to be built
  local f v
  if [[ $1 != generic ]] || (( ! FORCE )); then
    f=$(ls "$(pool_dir generic)"/linux-delayos-nvidia-open-"$(kernel_version)"-*.pkg.tar.zst 2>/dev/null | head -n1)
    [[ -n $f ]] && { nv_ver_of "$f"; return; }
  fi
  pacman -Sy >/dev/null
  v=$(LC_ALL=C pacman -Si extra/nvidia-utils | sed -n 's/^Version *: *//p' | head -n1)
  v=${v#*:}; echo "${v%-*}"
}
# the NVIDIA user space of version $1 into [delayos] (Arch's signed packages, checked by pacman while they download)
pin_nvidia() {
  local nv=$1 have tmp files=() f
  have=$(pool_version generic nvidia-utils)
  [[ ${have%-*} == "$nv" ]] && { log "nvidia-utils $have: already pinned in [delayos]"; return 0; }
  pacman -Sy >/dev/null
  have=$(LC_ALL=C pacman -Si extra/nvidia-utils | sed -n 's/^Version *: *//p' | head -n1)
  if [[ ${have%-*} != "$nv" ]]; then
    FAILED+=(nvidia-userspace)
    warn "Arch has nvidia-utils $have, the kernel modules are $nv: [delayos] keeps its NVIDIA user space (rebuild the kernel: tools/repo-build.sh --force kernel)"
    return 1
  fi
  tmp=$(mktemp -d)
  if pacman -Sw --noconfirm --cachedir "$tmp" "${NV_USERSPACE[@]}" >/dev/null; then
    for f in "$tmp"/*.pkg.tar.zst; do files+=("$f"); done
    log "NVIDIA user space $have -> [delayos] (${#files[@]} packages)"
    pool_add generic "${files[@]}"
  else
    FAILED+=(nvidia-userspace); warn "could not download the NVIDIA user space $have"
  fi
  rm -rf "$tmp"
}

# the NVIDIA 580 legacy user space (packages/nvidia-580xx-utils, from the same NVIDIA .run) of exactly the version
# the kernels' -nvidia-580xx modules were built for (_nv580_ver), into [delayos] when the pool does not have it yet
build_nv580() {
  local want have
  want=$(sed -n 's/^_nv580_ver=//p' "$SRC/kernel/linux-delayos/PKGBUILD")
  [[ -n $want ]] || return 0
  have=$(pool_version generic nvidia-580xx-utils)
  [[ ${have%-*} == "$want" ]] && { log "nvidia-580xx-utils $have: already in [delayos]"; return 0; }
  if [[ $(sed -n 's/^pkgver=//p' "$SRC/packages/nvidia-580xx-utils/PKGBUILD") != "$want" ]]; then
    FAILED+=(nvidia-580xx-utils); warn "packages/nvidia-580xx-utils is not version $want (_nv580_ver of the kernel): fix the PKGBUILD"; return 1
  fi
  build_local nvidia-580xx-utils
}

build_kernel() { # $1 = level
  local level=$1 suffix kopt dir want have files nv
  suffix=$(level_ksuffix "$level"); kopt=$(level_kopt "$level")
  want=$(kernel_version); have=$(pool_version "$level" "linux-$suffix")
  if (( ! FORCE )) && [[ $have == "$want" ]]; then log "linux-$suffix: up to date ($want)"; return 0; fi
  [[ -n $(pool_version generic pahole) ]] || build_pahole || die "the kernel needs the patched pahole"
  dir="$WORK/linux-$suffix"
  rm -rf "$dir"; mkdir -p "$dir"
  cp "$SRC/kernel/linux-delayos/"{PKGBUILD,config} "$SRC/kernel/linux-delayos/"*.patch "$dir/"
  # makepkg checks the kernel.org PGP signature of the tarball (validpgpkeys): the builder needs the keys
  mkdir -p "$dir/keys/pgp"; cp "$SRC/kernel/pgp-keys/"*.asc "$dir/keys/pgp/"; chown -R "$BUILDER:$BUILDER" "$dir"
  as_builder "gpg --batch --quiet --import '$dir'/keys/pgp/*.asc" || die "cannot import the kernel.org PGP keys"
  # one PKGBUILD for every level: only the package suffix and the compiler target differ
  # _build_debug=yes: the -dbg package keeps the unstripped vmlinux of this exact build for AutoFDO
  # profiles (tools/profile/delay-kprofile); it is archived in $STATE/kernel-dbg, never published
  # _nv_ver: fixed here (in the chroot, pacman -Si nvidia-utils would answer with the pinned [delayos] one)
  nv=$(kernel_nv_ver "$level"); [[ $nv =~ ^[0-9]+(\.[0-9]+)+$ ]] || die "no NVIDIA version for linux-$suffix"
  sed -i -e "s/^_pkgsuffix=delayos\$/_pkgsuffix=$suffix\n_nv_ver=$nv/" \
         -e "s/^: \"\${_processor_opt:=generic_v1}\"/: \"\${_processor_opt:=$kopt}\"/" \
         -e "s/^: \"\${_build_debug:=no}\"/: \"\${_build_debug:=yes}\"/" "$dir/PKGBUILD"
  grep -q "^_pkgsuffix=$suffix\$" "$dir/PKGBUILD" && grep -q "_processor_opt:=$kopt}" "$dir/PKGBUILD" \
    && grep -q '_build_debug:=yes}' "$dir/PKGBUILD" && grep -qx "_nv_ver=$nv" "$dir/PKGBUILD" \
    || die "linux-$suffix: could not derive the PKGBUILD from kernel/linux-delayos/PKGBUILD"
  log "linux-$suffix $want (_processor_opt=$kopt, NVIDIA $nv) -> [$(repo_name "$level")]   this takes a while"
  # the kernel is compiled with clang by its own flags; the generic makepkg.conf is used for every
  # level so the package architecture stays x86_64 (the level is in the package name)
  run_makepkg generic "$dir" || { FAILED+=("linux-$suffix"); warn "linux-$suffix failed to build"; return 1; }
  local d
  for d in "$dir"/linux-"$suffix"-dbg-[0-9]*.pkg.tar.zst; do
    [[ -e $d ]] || continue
    mkdir -p "$STATE/kernel-dbg"; mv -f "$d" "$STATE/kernel-dbg/"; log "kept $(basename "$d") in $STATE/kernel-dbg"
  done
  mapfile -t files < <(built_files "$dir")
  pool_add "$level" "${files[@]}"
  pin_nvidia "$nv" || true
  build_nv580 || true
  [[ $level == generic ]] && build_sb_general "$dir"
  return 0
}

# Secure Boot (general key): the signed image belongs to exactly one linux-delayos build, so the
# two are always published together. Without the keys the package cannot be built here.
build_sb_general() { # $1 = directory with the linux-delayos package
  local keys="${DELAYOS_KEYS:-/root/delayos-keys}" kpkg gk dir files
  kpkg=$(find "$1" -maxdepth 1 -name 'linux-delayos-[0-9]*.pkg.tar.zst' | head -n1)
  if [[ ! -f $keys/delayos-general-signing.key || ! -f $keys/delayos-general-signing.crt || ! -f $keys/delayos-general-ca.crt ]]; then
    warn "No general Secure Boot keys in $keys: delayos-sb-general is NOT rebuilt for this kernel."
    warn "PCs that boot with Secure Boot on (hidden Windows) must not get this kernel: repo-publish.sh refuses to publish it while the pool holds an older delayos-sb-general."
    return 0
  fi
  pacman -S --noconfirm --needed sbsigntools grub openssl >/dev/null
  gk=$(mktemp -d /dev/shm/delayos-general.XXXXXXXX); dir="$SRC/packages/delayos-sb-general"
  trap "rm -rf -- '${gk:?}'" EXIT
  install -d -m700 -o "$BUILDER" -g "$BUILDER" "$gk"
  install -m600 -o "$BUILDER" -g "$BUILDER" "$keys"/delayos-general-signing.{key,crt} "$keys"/delayos-general-ca.crt "$gk/"
  log "delayos-sb-general for $(basename "$kpkg")"
  chown -R "$BUILDER:$BUILDER" "$dir"; rm -f "$dir"/*.pkg.tar.zst
  if as_builder "cd '$dir' && DELAYOS_SBG_KEY=$gk/delayos-general-signing.key DELAYOS_SBG_CERT=$gk/delayos-general-signing.crt DELAYOS_SBG_CA=$gk/delayos-general-ca.crt DELAYOS_KERNEL_PKG='$kpkg' makepkg -f --noconfirm"; then
    mapfile -t files < <(built_files "$dir")
    pool_add generic "${files[@]}"
  else
    FAILED+=(delayos-sb-general); warn "delayos-sb-general failed to build"
  fi
  rm -rf "${gk:?}"
  trap - EXIT
}

# ------------------------------------------------------------------ Arch packages rebuilt per level
# devtools' rule for the GitLab project name of a package
gitlab_name() { sed -E 's/([a-zA-Z0-9]+)\+([a-zA-Z]+)/\1-\2/g; s/\+/plus/g; s/[^a-zA-Z0-9_.-]/-/g; s/[_-]{2,}/-/g; s/^tree$/unix-tree/' <<<"$1"; }

build_arch_pkg() { # $1 = level, $2 = pkgbase, $3 = flags (comma separated: nocheck)
  local level=$1 name=$2 flags=",${3:-}," archver have n=1 dir tag args=(--skippgpcheck) files gotver
  archver=$(arch_version "$name")
  [[ -n $archver ]] || { warn "$name: not in the Arch repositories (core/extra/multilib)"; FAILED+=("$name@$level"); return 1; }
  have=$(pool_version "$level" "$name")
  if [[ -n $have && $(base_version "$have") == "$archver" ]]; then
    if (( ! FORCE )); then log "$name@$level: up to date ($have)"; return 0; fi
    n=$(( ${have##*.} + 1 ))
  fi
  dir="$WORK/$level/$name"
  rm -rf "$dir"; mkdir -p "$(dirname "$dir")"
  # the release that is in the Arch repositories right now (the branch head may be ahead of it)
  tag=${archver//:/-}
  # Only that release (--depth 1 --branch <tag>): one commit instead of the package's whole history, for
  # every package and every level. Without such a tag the full clone is made, as before, and the checkout
  # below reports it.
  local url; url="https://gitlab.archlinux.org/archlinux/packaging/packages/$(gitlab_name "$name").git"
  if ! git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "$url" "$dir" 2>/dev/null; then
    rm -rf "$dir"
    git clone -q "$url" "$dir" \
      || { warn "$name: cannot clone the Arch packaging repository"; FAILED+=("$name@$level"); return 1; }
  fi
  if ! git -C "$dir" -c advice.detachedHead=false checkout -q "$tag" 2>/dev/null; then
    warn "$name: no tag $tag in the packaging repository, using the branch head"
  fi
  chown -R "$BUILDER:$BUILDER" "$dir"
  gotver=$(as_builder "cd '$dir' && makepkg --printsrcinfo" | awk '$1=="epoch"{e=$3":"} $1=="pkgver"{v=$3} $1=="pkgrel"{r=$3} END{print e v "-" r}')
  [[ $gotver == "$archver" ]] || warn "$name: PKGBUILD is $gotver, the Arch repositories have $archver"
  # 1 -> 1.1: newer than Arch's build of the same release, older than Arch's next one
  sed -i -E "s/^pkgrel=([0-9]+)(\.[0-9]+)?[[:space:]]*\$/pkgrel=\1.$n/" "$dir/PKGBUILD"
  grep -qE "^pkgrel=[0-9]+\.$n\$" "$dir/PKGBUILD" || { warn "$name: could not set pkgrel"; FAILED+=("$name@$level"); return 1; }
  if (( NOCHECK )) || [[ $flags == *,nocheck,* ]] || ! cpu_runs_level "$level"; then args+=(--nocheck); fi
  cpu_runs_level "$level" || warn "$name@$level: this CPU cannot run $level code; a build that executes its own programs will fail"
  log "$name ${gotver%-*}-${gotver##*-}.$n -> [$(repo_name "$level")]  ($(level_march "$level"))"
  if ! run_makepkg "$level" "$dir" "${args[@]}"; then
    FAILED+=("$name@$level"); warn "$name@$level failed to build"; return 1
  fi
  mapfile -t files < <(built_files "$dir")
  (( ${#files[@]} )) || { FAILED+=("$name@$level"); warn "$name@$level produced no package"; return 1; }
  check_arch "$level" "${files[@]}"
  pool_add "$level" "${files[@]}"
}

build_curated() { # $1 = level filter ("" = every level a line names)
  local filter=$1 name levels flags l
  pacman -Sy >/dev/null
  while read -r name levels flags; do
    for l in $(expand_levels "$levels"); do
      [[ $l == generic ]] && continue
      [[ -z $filter || " $filter " == *" $l "* ]] || continue
      build_arch_pkg "$l" "$name" "${flags:-}" || true
    done
  done < <(curated_lines)
}

# ------------------------------------------------------------------ Proton
build_proton() {
  # Flavours: generic level -> proton-delayos (x86-64-v3 build) in [delayos]; znver4 level ->
  # proton-delayos-znver4 (Zen 4/5 build) in [delayos-znver4]; znver5 level -> proton-delayos-znver5 (Zen 5
  # build) in [delayos-znver5]. --level selects; default generic and znver4.
  local dir="$SRC/packages/proton-delayos" tar files lv flavor
  pacman -S --noconfirm --needed podman git make rsync fuse-overlayfs >/dev/null
  # DELAYOS_PROTON_WORK: the Proton work directory (default $WORK/proton); DELAYOS_PROTON_OPT: O3 or O2;
  # DELAYOS_PROTON_LTO: 0 or 1; DELAYOS_PROTON_REUSE=1: package the result tar that is already there (build-proton.sh)
  # PROTON_MIN_GB: the free-space check of build-proton.sh, passed on to the builder user
  local pw="${DELAYOS_PROTON_WORK:-$WORK/proton}" popt="${DELAYOS_PROTON_OPT:-O3}" plto="${DELAYOS_PROTON_LTO:-0}" psfx=""
  psfx="-$popt"; [[ $plto == 0 ]] || psfx+="-lto"
  install -d -o "$BUILDER" -g "$BUILDER" "$pw"
  grep -q "^$BUILDER:" /etc/subuid 2>/dev/null || usermod --add-subuids 200000-265535 --add-subgids 200000-265535 "$BUILDER"
  # The builder has no systemd user session here (no login, no linger): rootless podman then prints cgroup
  # warnings into the output that Proton's configure.sh reads as the container's UID ("integer expected",
  # "File owner's UID doesn't map"). cgroupfs and a file event log need no user session.
  local bhome; bhome=$(getent passwd "$BUILDER" | cut -d: -f6)
  if [[ -n $bhome && ! -f $bhome/.config/containers/containers.conf ]]; then
    install -d -o "$BUILDER" -g "$BUILDER" "$bhome/.config" "$bhome/.config/containers"
    printf '[engine]\ncgroup_manager = "cgroupfs"\nevents_logger = "file"\n' > "$bhome/.config/containers/containers.conf"
    chown "$BUILDER:$BUILDER" "$bhome/.config/containers/containers.conf"
  fi
  for lv in ${sel:-generic}; do
    case $lv in generic) flavor=generic ;; znver4) flavor=znver4 ;; znver5) flavor=znver5 ;; *) warn "proton: no flavour for level $lv"; continue ;; esac
    log "proton-delayos ($flavor): building Proton from source in the Steam Runtime SDK container (hours)"
    as_builder "PROTON_WORK='$pw' PROTON_OPT=$popt PROTON_LTO=$plto PROTON_REUSE=${DELAYOS_PROTON_REUSE:-0} PROTON_FLAVOR=$flavor ${DELAYOS_JOBS:+PROTON_JOBS=$DELAYOS_JOBS} ${PROTON_MIN_GB:+PROTON_MIN_GB=$PROTON_MIN_GB} bash '$dir/build-proton.sh'" \
      || { FAILED+=("proton-delayos-$flavor"); warn "the Proton build failed (log: $pw/build-$flavor$psfx.log)"; continue; }
    tar=$(find "$pw" -maxdepth 1 -name "proton-delayos-*-$flavor$psfx.tar" | sort | tail -n1)
    [[ -f $tar ]] || { FAILED+=("proton-delayos-$flavor"); continue; }
    as_builder "cd '$dir' && DELAYOS_PROTON_FLAVOR=$flavor DELAYOS_PROTON_TARBALL='$tar' makepkg --config '$(gen_makepkg_conf generic)' -f -d --noconfirm" \
      || { FAILED+=("proton-delayos-$flavor"); continue; }
    mapfile -t files < <(built_files "$dir")
    pool_add "$lv" "${files[@]}"
  done
}

# ------------------------------------------------------------------ main
host_setup
sel=""; [[ -n $LEVELSEL ]] && sel=$(expand_levels "$LEVELSEL" | tr '\n' ' ')

run_target() {
  local t=$1 l
  case "$t" in
    content) build_content ;;
    pahole)  build_pahole || true ;;
    kernel)  for l in ${sel:-generic}; do build_kernel "$l" || true; done ;;
    sb-general) # the signed image for the linux-delayos that is in the pool (imported kernels)
             ls "$(pool_dir generic)"/linux-delayos-[0-9]*.pkg.tar.zst >/dev/null 2>&1 || die "no linux-delayos in the [delayos] pool"
             build_sb_general "$(pool_dir generic)" ;;
    curated) build_curated "${sel% }" ;;
    pkg:*)   pacman -Sy >/dev/null
             for l in ${sel:-v3}; do
               [[ $l == generic ]] && { warn "pkg: targets are level rebuilds; [delayos] takes Arch's own build"; continue; }
               build_arch_pkg "$l" "${t#pkg:}" "" || true
             done ;;
    local:*) build_local "${t#local:}" || true ;;
    proton)  build_proton || true ;;
    all)     for l in content pahole kernel curated; do run_target "$l"; done ;;
    *) die "unknown target '$t'" ;;
  esac
}
for t in "${TARGETS[@]}"; do run_target "$t"; done

echo
for l in "${LEVELS[@]}"; do
  n=$(db_list "$(db_file "$l")" | wc -l)
  (( n )) && log "[$(repo_name "$l")] $n packages in $(pool_dir "$l")"
done
if (( ${#FAILED[@]} )); then
  warn "Failed: ${FAILED[*]}"
  exit 1
fi
log "Done. Publish with: DELAYOS_REPO_KEY=... GITHUB_TOKEN=... tools/repo-publish.sh"
