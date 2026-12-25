#!/usr/bin/env bash
# Builds Proton for DelayOS from Valve's Proton sources (github.com/ValveSoftware/Proton, a release tag), the way
# upstream documents it (BUILDING.md):
# (Steam Linux Runtime), driven by podman. Run as a normal user with rootless podman; called by
# tools/repo-build.sh proton.
#
#   PROTON_TAG    tag or branch of the source repository           (default: proton-<_srctag of the PKGBUILD>)
#   PROTON_WORK   work directory, needs ~60 GB                       (default: ~/proton-build)
#   PROTON_JOBS   parallel jobs (default: cores, at most RAM/1.5 GB)
#   PROTON_FLAVOR generic (default) | v3 | znver4 | znver5: compiler target of the Linux-side code
#                 generic -march=nocona -mtune=core-avx2    (upstream's target, every 64-bit CPU: the package in [delayos])
#                 v3      -march=x86-64-v3 -mtune=generic   (AVX2 CPUs; measured no faster than generic, see below)
#                 znver4  -march=znver4 -mtune=znver4       (Zen 4, and Zen 5 without its own build; proton-delayos-znver4)
#                 znver5  -march=znver5 -mtune=znver5       (Zen 5 only; package proton-delayos-znver5)
#                 The upstream Makefile appends -mno-avx -mno-avx2 -mno-avx512f for GCC (Wine's
#                 ms_abi stack alignment); that guard is kept on purpose, so the gain is BMI/BMI2,
#                 LZCNT, MOVBE and the scheduling model, not 256-bit vector code.
#   PROTON_MARCH  override the -march value of the chosen flavour
#   PROTON_MTUNE  override the -mtune value (build dir and tar get a -t<mtune> suffix)
#   PROTON_OPT    O3 (default) | O2: optimisation level of HOST_CFLAGS, i.e. of Wine (Unix and PE side) and the
#                 media libraries. DXVK, dxvk-nvapi, vkd3d and vkd3d-proton are -O3 either way (upstream sets it
#                 per component after HOST_CFLAGS, with -Db_ndebug=true: what meson's buildtype=release does).
#                 Wine stays without LTO; Rust stays x86-64-v3 on znver; the result is stripped (no UNSTRIPPED_BUILD).
#                 Builds in build-<flavor>-<opt> and gives proton-delayos-<ver>-<flavor>-<opt>.tar.
#                 Measured 2026-12-07 (docs/en/gaming-performance.md, "Proton build flags"): -O3 beats -O2 in the
#                 string, heap and sync tests; generic -O3 equals or beats the v3 builds.
#   PROTON_LTO    0 (default) | 1: link-time optimisation (meson b_lto) for DXVK, dxvk-nvapi and vkd3d-proton,
#                 the D3D translation layers a game spends its CPU time in. Set as overrides after the generated
#                 Makefile's include of Makefile.in, so the source tree stays untouched. Builds in
#                 build-<flavor>-<opt>-lto and gives proton-delayos-<ver>-<flavor>-<opt>-lto.tar.
#                 NOT for release: with LTO vkd3d-proton's d3d12core.dll crashes at device creation (2026-12-06),
#                 and DXVK with LTO measured no faster.
#   PROTON_REUSE  1 = when the result tar of this flavour and level already exists, keep it and build nothing
#                 (package exactly the tree that was tested).
#   PROTON_CCACHE 1 (default) = ccache in $PROTON_WORK/ccache (upstream's --enable-ccache, mounted into the SDK
#                 container): a retried or re-run build of the same flavour and level recompiles only what changed,
#                 instead of 4 to 6 hours from zero. Skipped below 75 GB free (the cache is capped at 12 GB). 0 = off.
#   PROTON_REPO   source repository (default https://github.com/ValveSoftware/Proton); a fork with the same layout
#                 works too (PROTON_TAG then names its tag or branch, e.g. Valve's experimental_11.0).
#   PROTON_DXVK, PROTON_VKD3D   tag or full commit hash of DXVK / vkd3d-proton to check out in their submodules
#                 after the update (e.g. v3.2.1 / v3.2): the D3D11 and D3D12 translation layers, newer than the tag's own.
#   PROTON_LABEL  extra name part of the build directory and the tar (keeps the A/B builds apart)
#   PROTON_WAYLAND 1 (default) = build Wine's Wayland driver too (static libxml2 + xkbregistry, fetched here; see
#                 the block before "make redist"). 0 = winex11 only, as the 11.0-3 package of 12-13 was.
#   PROTON_TTS    1 = build the text-to-speech libraries too (OpenFST, VOSK, Kaldi, Piper). Default 0:
#                 piper downloads onnxruntime 1.14.1 from github.com/microsoft/onnxruntime, which answers 404 (checked 2026-12-01).
#
# Result: $PROTON_WORK/proton-delayos-<version>.tar  (the "redist" tree, top directory proton-delayos)
#
# What to expect on the DelayOS build VM (8 vCPU, 10 GB RAM): the first build compiles Wine twice
# (64-bit and 32-bit), DXVK, vkd3d-proton, GStreamer, FFmpeg and a Rust tool chain's worth of
# media code: 4 to 6 hours, ~15 GB of sources, ~40 GB of build tree, ~6 GB for the SDK image.
# 10 GB RAM is the floor: the script limits the job count to RAM/1.5 GB and the VM needs swap.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
TAG="${PROTON_TAG:-proton-$(sed -n 's/^_srctag=\([^ ]*\).*/\1/p' "$HERE/PKGBUILD" | head -n1)}"
REPO="${PROTON_REPO:-https://github.com/ValveSoftware/Proton}"
SRC="src-$(basename "$REPO" | tr '[:upper:]' '[:lower:]')"
WORK="${PROTON_WORK:-$HOME/proton-build}"
VER="${TAG#proton-}"; VER="${VER//\//-}"
NAME="proton-delayos"

die() { printf 'build-proton: %s\n' "$*" >&2; exit 1; }
[[ $EUID -ne 0 ]] || die "run as a normal user (rootless podman), not as root"
command -v podman >/dev/null || die "podman is missing (pacman -S podman fuse-overlayfs)"
command -v git >/dev/null || die "git is missing"

mem_kb=$(awk '/^MemTotal:/{print $2}' /proc/meminfo)
jobs=$(nproc); cap=$(( mem_kb / 1572864 )); (( cap < 1 )) && cap=1
(( jobs > cap )) && jobs=$cap
jobs="${PROTON_JOBS:-$jobs}"
avail_gb=$(( $(df -Pk "$(dirname "$WORK")" | awk 'NR==2{print $4}') / 1048576 ))
mkdir -p "$WORK"
OPT="${PROTON_OPT:-O3}"; [[ $OPT == O2 || $OPT == O3 ]] || die "PROTON_OPT must be O2 or O3 (got '$OPT')"
LTO="${PROTON_LTO:-0}"; [[ $LTO == 0 || $LTO == 1 ]] || die "PROTON_LTO must be 0 or 1 (got '$LTO')"
SUFFIX="-$OPT"; [[ $LTO == 0 ]] || SUFFIX+="-lto"
[[ -z ${PROTON_MTUNE:-} ]] || SUFFIX+="-t$PROTON_MTUNE"
[[ -z ${PROTON_LABEL:-} ]] || SUFFIX+="-$PROTON_LABEL"
BDIR="build-${PROTON_FLAVOR:-generic}$SUFFIX"
if [[ ${PROTON_REUSE:-0} == 1 && -f $WORK/$NAME-$VER-${PROTON_FLAVOR:-generic}$SUFFIX.tar ]]; then
  echo "==> $WORK/$NAME-$VER-${PROTON_FLAVOR:-generic}$SUFFIX.tar (kept: PROTON_REUSE=1)"; exit 0
fi
[[ -d $WORK/$BDIR ]] || (( avail_gb >= ${PROTON_MIN_GB:-60} )) || die "only ${avail_gb} GB free below $(dirname "$WORK"); a Proton build needs about ${PROTON_MIN_GB:-60} GB (a Valve-source build peaked at ~24 GB; PROTON_MIN_GB lowers the check)"

if [[ ! -d $WORK/$SRC/.git ]]; then
  echo "==> Cloning $TAG from $REPO"
  git clone --filter=tree:0 --branch "$TAG" "$REPO" "$WORK/$SRC"
fi
cd "$WORK/$SRC"
if git ls-remote --exit-code --heads origin "$TAG" >/dev/null 2>&1; then
  { git fetch --filter=tree:0 origin "$TAG" && git checkout -f FETCH_HEAD; } || die "cannot check out $TAG"   # a branch (Valve's experimental_11.0)
elif [[ $(git describe --tags --exact-match 2>/dev/null || true) != "$TAG" ]]; then
  git fetch --filter=tree:0 origin "refs/tags/$TAG:refs/tags/$TAG"
  git checkout -f "$TAG"
fi
echo "==> Updating submodules (wine, dxvk, vkd3d-proton, gstreamer, ...)"
git submodule update --init --recursive --filter=tree:0 --jobs 4
# DelayOS patches (patches/*.patch, paths from the source root): applied once, an applied one is skipped
for p in "$HERE"/patches/*.patch; do
  [[ -e $p ]] || continue
  if git apply --reverse --check "$p" 2>/dev/null; then echo "==> $(basename "$p"): already applied"
  else git apply "$p" || die "$(basename "$p") does not apply to $TAG"; echo "==> $(basename "$p")"; fi
done
for sub in dxvk:${PROTON_DXVK:-} vkd3d-proton:${PROTON_VKD3D:-}; do
  d=${sub%%:*} t=${sub#*:}
  [[ -n $t ]] || continue
  echo "==> $d -> $t"
  r="refs/tags/$t:refs/tags/$t"; [[ $t =~ ^[0-9a-f]{40}$ ]] && r=$t
  git -C "$d" fetch --filter=tree:0 origin "$r" && git -C "$d" checkout -f "$t" && git -C "$d" submodule update --init --recursive --filter=tree:0 || die "cannot check out $d $t"
done

FLAVOR="${PROTON_FLAVOR:-generic}"
case "$FLAVOR" in
  generic) MARCH=nocona;    MTUNE=core-avx2 ;;
  v3)      MARCH=x86-64-v3; MTUNE=generic ;;
  znver4)  MARCH=znver4;    MTUNE=znver4 ;;
  znver5)  MARCH=znver5;    MTUNE=znver5 ;;
  *) die "unknown PROTON_FLAVOR '$FLAVOR' (generic, v3, znver4, znver5)" ;;
esac
MARCH="${PROTON_MARCH:-$MARCH}"; MTUNE="${PROTON_MTUNE:-$MTUNE}"
RMARCH=$MARCH   # the SDK's rustc (old LLVM) crashes on -Ctarget-cpu=znver4/5: Rust code gets x86-64-v3 there
[[ $FLAVOR == znver4 || $FLAVOR == znver5 ]] && RMARCH=x86-64-v3
CF="-$OPT -march=$MARCH -mtune=$MTUNE"; RF="-Copt-level=3 -Ctarget-cpu=$RMARCH"
COMMIT=$(git -C "$WORK/$SRC" rev-parse HEAD)
CCACHE_ARG=""
if [[ ${PROTON_CCACHE:-1} == 1 ]] && { [[ -d $WORK/ccache ]] || (( avail_gb >= 75 )); }; then
  CCACHE_ARG=--enable-ccache
  export CCACHE_DIR="$WORK/ccache" CCACHE_MAXSIZE=12G CCACHE_COMPRESS=1
  mkdir -p "$CCACHE_DIR"
fi
mkdir -p "$WORK/$BDIR"; cd "$WORK/$BDIR"
# a Makefile from before PROTON_CCACHE does not have ENABLE_CCACHE: configure again (the build tree is kept)
if [[ -f Makefile && -n $CCACHE_ARG ]] && ! grep -q '^ENABLE_CCACHE' Makefile; then rm -f Makefile; fi
if [[ ! -f Makefile ]]; then
  CFLAGS="$CF" RUSTFLAGS="$RF" "$WORK/$SRC/configure.sh" --container-engine=podman --build-name="$NAME" $CCACHE_ARG \
    $([[ ${PROTON_TTS:-0} == 1 ]] || ! grep -q -- --without-tts "$WORK/$SRC/configure.sh" || echo --without-tts)   # Valve's configure has no such option
fi
# Valve's Makefile.in sets CFLAGS (-O2) and each arch's -march/-mtune itself and ignores the CFLAGS that
# configure.sh is given (12-10: the first Valve-source builds came out with Valve's -O2 nocona). The
# overrides go after its include, like the LTO lines below; recipes expand them when they run.
# -O3 inlines more and GCC then warns where -O2 did not; Wine's tools are built with -Werror (12-11: widl's
# typegen.c stopped on maybe-uninitialized, then ntdll's server.c on nonnull). Warnings stay warnings there:
# the override is appended, so -Wno-error stands after Wine's -Werror and wins.
WNOERR=; [[ $OPT == O2 ]] || WNOERR=" -Wno-error"
if grep -q '^CFLAGS  = -O2 ' "$WORK/$SRC/Makefile.in" && ! grep -q '^# DelayOS CFLAGS' Makefile; then
  cat >> Makefile <<MK
# DelayOS CFLAGS ($CF)
CFLAGS := \$(patsubst -O2,-$OPT,\$(CFLAGS))$WNOERR
x86_64_CFLAGS := \$(subst -march=nocona -mtune=core-avx2,-march=$MARCH -mtune=$MTUNE,\$(x86_64_CFLAGS))
i386_CFLAGS := \$(subst -march=nocona -mtune=core-avx2,-march=$MARCH -mtune=$MTUNE,\$(i386_CFLAGS))
MK
fi
if grep -q '^CFLAGS  = -O2 ' "$WORK/$SRC/Makefile.in"; then
  grep -q "^# DelayOS CFLAGS ($CF)" Makefile || die "the CFLAGS override in $WORK/$BDIR/Makefile is not for $CF: remove the Makefile and build again"
fi
# overrides after the generated Makefile's "include Makefile.in": the meson arguments are read when a
# component is configured, so a later += reaches them
if [[ $LTO == 1 ]] && ! grep -q '^# DelayOS LTO' Makefile; then
  cat >> Makefile <<'MK'
# DelayOS LTO: link-time optimisation for the D3D translation layers
DXVK_MESON_ARGS += -Db_lto=true
DXVK_NVAPI_MESON_ARGS += -Db_lto=true
VKD3D_PROTON_MESON_ARGS += -Db_lto=true
MK
fi
# Wine's Wayland driver (winewayland.drv). Wine's configure leaves it out without the xkbregistry development
# files, and neither Valve's SDK image nor the Steam Linux Runtime has that library (checked 12-26 in
# steamrt4 sdk 4.0.20260714 and platform 4.0.20261110; i386 has no libxml2 either): that is why 11.0-3 came out
# with winex11 only. libxml2 and libxkbcommon's xkbregistry are built here as static libraries for both
# architectures, with Proton's own package rules, and linked into winewayland.so; nothing new is needed at run
# time. Sources are fetched into the build directory (the container sees only the source and the build tree).
WL="${PROTON_WAYLAND:-1}"; [[ $WL == 0 || $WL == 1 ]] || die "PROTON_WAYLAND must be 0 or 1 (got '$WL')"
XML2_VER=2.9.14; XML2_SHA256=60d74a257d1ccec0475e749cba2f21559e48139efba6ff28224357c7c798dfee   # the SDK's libxml2 version
XKB_TAG=xkbcommon-1.7.0; XKB_COMMIT=7a31e3585edf78be281559377e26d15f8c4bc655                      # the SDK's libxkbcommon version
if [[ $WL == 1 ]]; then
  X="$WORK/$BDIR/delayos-src"; mkdir -p "$X"
  if [[ ! -f $X/libxml2/configure ]]; then
    echo "==> libxml2 $XML2_VER (static, for xkbregistry)"
    curl -fsSL --retry 3 -o "$X/libxml2.tar.xz" "https://download.gnome.org/sources/libxml2/${XML2_VER%.*}/libxml2-$XML2_VER.tar.xz"
    echo "$XML2_SHA256  $X/libxml2.tar.xz" | sha256sum -c - >/dev/null || die "libxml2-$XML2_VER.tar.xz: wrong checksum"
    rm -rf "$X/libxml2"; mkdir "$X/libxml2"; tar -xf "$X/libxml2.tar.xz" --strip-components=1 -C "$X/libxml2"; rm -f "$X/libxml2.tar.xz"
  fi
  if [[ $(git -C "$X/libxkbcommon" rev-parse HEAD 2>/dev/null || true) != "$XKB_COMMIT" ]]; then
    echo "==> libxkbcommon $XKB_TAG (xkbregistry)"
    rm -rf "$X/libxkbcommon"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$XKB_TAG" https://github.com/xkbcommon/libxkbcommon "$X/libxkbcommon"
    [[ $(git -C "$X/libxkbcommon" rev-parse HEAD) == "$XKB_COMMIT" ]] || die "libxkbcommon $XKB_TAG is not commit $XKB_COMMIT"
  fi
  if ! grep -q '^# DelayOS Wayland' Makefile; then
    cat >> Makefile <<'MK'
# DelayOS Wayland: static libxml2 + xkbregistry for Wine's Wayland driver (see build-proton.sh)
ifeq ($(CONTAINER),1)
XML2_CONFIGURE_ARGS := --enable-static --disable-shared --with-pic --without-python --without-zlib --without-lzma \
  --without-icu --without-http --without-ftp --without-debug --without-legacy --without-modules
XML2_i386_CONFIGURE_ARGS := --host=i686-linux-gnu
$(eval $(call rules-source,xml2,$(OBJ)/delayos-src/libxml2))
$(eval $(call rules-configure,xml2,i386,unix))
$(eval $(call rules-configure,xml2,x86_64,unix))
XKBREG_DEPENDS = xml2
# libxkbcommon's test programs link the static libxml2, which needs libm (wherever the option lands in the line)
XKBREG_LDFLAGS := -Wl,--push-state,--no-as-needed,-lm,--pop-state
XKBREG_MESON_ARGS := -Ddefault_library=static -Denable-xkbregistry=true -Denable-x11=false -Denable-wayland=false \
  -Denable-tools=false -Denable-docs=false -Denable-bash-completion=false
$(eval $(call rules-source,xkbreg,$(OBJ)/delayos-src/libxkbcommon))
$(eval $(call rules-meson,xkbreg,i386,unix))
$(eval $(call rules-meson,xkbreg,x86_64,unix))
# build-time only: nothing of them goes into the redist tree
$(OBJ)/.xml2-i386-dist $(OBJ)/.xml2-x86_64-dist $(OBJ)/.xkbreg-i386-dist $(OBJ)/.xkbreg-x86_64-dist:
	touch $@
# --exclude-libs: the static libraries' symbols stay inside winewayland.so (a libxml2.so of the runtime that some
# other library loads into the game cannot take their place, and the other way round)
# libxkbcommon itself stays the runtime's shared library, as upstream has it: the static one built along with
# xkbregistry is removed, or the linker would take it from this directory first
define delayos-wayland
$(OBJ)/.xkbreg-$(1)-post-build:
	rm -f $$(XKBREG_$(1)_LIBDIR)/$$($(1)-unix_LIBDIR)/libxkbcommon.a
	touch $$@
$(OBJ)/.wine-$(1)-configure: $(OBJ)/.xkbreg-$(1)-post-build
WINE_$(1)_AUTOCONF_ARGS += XKBREGISTRY_CFLAGS="-I$$(XKBREG_$(1)_INCDIR)" \
  XKBREGISTRY_LIBS="-L$$(XKBREG_$(1)_LIBDIR)/$$($(1)-unix_LIBDIR) -L$$(XML2_$(1)_LIBDIR)/$$($(1)-unix_LIBDIR) -lxkbregistry -lxml2 -lm -Wl,--exclude-libs,libxkbregistry.a:libxml2.a"
endef
$(eval $(call delayos-wayland,i386))
$(eval $(call delayos-wayland,x86_64))
endif
MK
  fi
fi
echo "==> make redist  (-j$jobs)   log: $WORK/$BDIR.log"
rm -rf "./$NAME" "./$NAME.tar.xz" ./redist
make -j"$jobs" redist 2>&1 | tee "$WORK/$BDIR.log" | grep -E --line-buffered '^(:: |make.*Error)|\] Error [0-9]' || true
# Valve's Makefile leaves the tree in ./redist; forks may move it to ./$NAME (BUILD_NAME)
[[ ! -e $NAME && -f redist/proton ]] && mv redist "$NAME"
[[ -f $NAME/proton && -f $NAME/version ]] || die "the build did not produce redist/ (see $WORK/$BDIR.log; grep -n '] Error [0-9]')"
if [[ $WL == 1 ]]; then
  for a in i386 x86_64; do
    [[ -f $NAME/files/lib/wine/$a-unix/winewayland.so && -f $NAME/files/lib/wine/$a-windows/winewayland.drv ]] \
      || die "PROTON_WAYLAND=1, but the $a Wayland driver was not built (grep -n -i wayland obj-wine-$a/config.log)"
  done
fi

# the build note goes straight into the redist tree (the next run deletes ./$NAME before make anyway):
# no copy of the multi-GB tree just to add one file
cat > "$NAME/delayos-build.txt" <<INFO
source=$REPO
tag=$TAG
dxvk=$(git -C "$WORK/$SRC/dxvk" describe --tags 2>/dev/null || echo ?)
vkd3d_proton=$(git -C "$WORK/$SRC/vkd3d-proton" describe --tags 2>/dev/null || echo ?)
commit=$COMMIT
flavor=$FLAVOR
opt=$OPT
lto=$LTO
tts=${PROTON_TTS:-0}
wayland=$WL
ccache=${CCACHE_ARG:+1}
CFLAGS=$CF
RUSTFLAGS=$RF
built=$(date -u +%FT%TZ)
INFO
OUT="$WORK/$NAME-$VER-$FLAVOR$SUFFIX.tar"
tar -cf "$OUT" "$NAME"
echo "==> $OUT"
