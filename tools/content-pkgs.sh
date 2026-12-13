#!/usr/bin/env bash
# DelayOS content packages: which file of profile/airootfs belongs to which delayos-* package.
#
# The files stay where every work stream edits them (profile/airootfs/<final path>). Each content
# package has a list of paths, packages/delayos-<name>/files.list, and its PKGBUILD copies exactly
# those files out of the tree. Nothing is stored twice. docs/ko/packaging.md has the whole picture.
#
#   tools/content-pkgs.sh list                     names of the content packages
#   tools/content-pkgs.sh files <pkg>              files of one package (relative to airootfs)
#   tools/content-pkgs.sh check                    every file is in exactly one package or live-only
#                                                  (exit 1: a file is in two lists; exit 2: a file is in none)
#   tools/content-pkgs.sh hash <pkg>               content hash (files, modes, PKGBUILD, files.list, install script)
#   tools/content-pkgs.sh install <pkg> <destdir>  copy the files into <destdir> with their modes
#   tools/content-pkgs.sh backup <pkg>             the /etc files for the PKGBUILD backup=() array
#   tools/content-pkgs.sh strip <airootfs> <profiledef.sh> <pkgfile>...
#                                                  build.sh: take what the built packages ship out of
#                                                  the assembled ISO profile (pacstrap installs it)
#
# files.list: one path per line, relative to airootfs. A directory (trailing "/") means everything
# below it. Shell globs work (*, ?, **). A line starting with "!" takes matching files out again.
# packages/delayos-live-only.list has the same format: files that only the live ISO needs.
#
# DELAYOS_REPO_ROOT overrides the repository root (default: the parent directory of tools/).
# 하는 일: airootfs의 어느 파일이 어느 delayos-* 패키지에 들어가는지(files.list) 관리하고 검사해요.
# 부르는 곳: build.sh, packages/delayos-*/PKGBUILD, .github/workflows/packages.yml.
# 참고: 이 머리말은 사용법으로 찍히는 줄 범위(sed -n 으로 $0 을 읽는 줄) 밖에 있어야 해서 여기에 있어요.
set -euo pipefail
export LC_ALL=C.UTF-8

ROOT="${DELAYOS_REPO_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)}"
TREE="${DELAYOS_TREE:-$ROOT/profile/airootfs}"
PKGS="$ROOT/packages"
PROFILEDEF="${DELAYOS_PROFILEDEF:-$ROOT/profile/profiledef.sh}"

die() { printf 'content-pkgs: %s\n' "$*" >&2; exit 1; }

content_pkgs() {
  local d
  for d in "$PKGS"/delayos-*/; do
    [[ -f $d/files.list ]] && basename "$d"
  done
}

# expand one list file to the files it names (sorted, unique)
expand_list() { # $1 = list file
  local list=$1 line pat inc ex
  [[ -f $list ]] || die "no such list: $list"
  inc=$(mktemp); ex=$(mktemp)
  (
    cd "$TREE"
    shopt -s globstar nullglob dotglob
    while IFS= read -r line || [[ -n $line ]]; do
      line="${line%$'\r'}"; line="${line%%#*}"
      line="${line#"${line%%[![:space:]]*}"}"; line="${line%"${line##*[![:space:]]}"}"
      [[ -z $line ]] && continue
      out=$inc
      [[ $line == \!* ]] && { out=$ex; line="${line#!}"; }
      pat="${line%/}"
      for m in $pat; do
        if [[ -d $m && ! -L $m ]]; then
          find "$m" \( -type f -o -type l \) -print
        elif [[ -e $m || -L $m ]]; then
          printf '%s\n' "$m"
        fi
      done >> "$out"
    done < "$list"
  )
  sort -u "$inc" | grep -vxFf <(sort -u "$ex") || true
  rm -f "$inc" "$ex"
}

pkg_files() { # $1 = package
  [[ -f $PKGS/$1/files.list ]] || die "$1 is not a content package (no packages/$1/files.list)"
  expand_list "$PKGS/$1/files.list"
}

# modes from the archiso profile: file_permissions=( ["/path"]="uid:gid:mode" )
declare -A file_permissions=()
load_modes() {
  [[ -f $PROFILEDEF ]] || return 0
  # shellcheck disable=SC1090
  source "$PROFILEDEF" >/dev/null 2>&1 || die "cannot read $PROFILEDEF"
}

# sets MODE (no subshell, no child process: called once per file, ~1800 files)
mode_of() { # $1 = path relative to airootfs
  local m="${file_permissions["/$1"]:-}" sb=
  if [[ -n $m ]]; then MODE="${m##*:}"; return; fi
  case "/$1" in
    /usr/bin/*|/usr/local/bin/*) MODE=755 ;;
    /etc/sudoers.d/*) MODE=440 ;;
    /etc/grub.d/*) MODE=755 ;;
    *) MODE=644
       if [[ -x $TREE/$1 && ! -d $TREE/$1 ]]; then
         # "#!/hint/bash" (makepkg.conf.d) only names the syntax: sourced, never run, so 644. Git keeps the
         # scripts as 100755 (a clone gives the same modes as the Windows tar, which marks every #! file)
         IFS= read -r -n7 sb < "$TREE/$1" 2>/dev/null || true
         if [[ $sb == '#!'* && $sb != '#!/hint' ]]; then MODE=755; fi
       fi ;;
  esac
  return 0
}

cmd_check() {
  local all tmp p rc=0
  tmp=$(mktemp -d)
  ( cd "$TREE" && find . \( -type f -o -type l \) -print | sed 's|^\./||' | sort ) > "$tmp/all"
  : > "$tmp/claimed"
  for p in $(content_pkgs); do
    pkg_files "$p" | sed "s|\$|\t$p|" >> "$tmp/claimed"
  done
  expand_list "$PKGS/delayos-live-only.list" | sed 's|$|\tlive-only|' >> "$tmp/claimed"
  # in two lists
  if cut -f1 "$tmp/claimed" | sort | uniq -d | grep -q .; then
    echo "Files claimed more than once:"
    cut -f1 "$tmp/claimed" | sort | uniq -d | while IFS= read -r f; do
      printf '  %s  (%s)\n' "$f" "$(grep -F "$f"$'\t' "$tmp/claimed" | cut -f2 | tr '\n' ' ')"
    done
    rc=1
  fi
  # in no list: they stay baked into the ISO and never update on installed systems
  if comm -23 "$tmp/all" <(cut -f1 "$tmp/claimed" | sort -u) | grep -q .; then
    echo "Files in no package and not in delayos-live-only.list (they will not receive updates):"
    comm -23 "$tmp/all" <(cut -f1 "$tmp/claimed" | sort -u) | sed 's/^/  /'
    (( rc )) || rc=2
  fi
  for p in $(content_pkgs); do
    printf '%-24s %5d files\n' "$p" "$(grep -c $'\t'"$p"'$' "$tmp/claimed" || true)"
  done
  printf '%-24s %5d files\n' "live-only" "$(grep -c $'\tlive-only$' "$tmp/claimed" || true)"
  rm -rf "$tmp"
  return $rc
}

cmd_hash() { # stable over checkouts: path, mode and content of every file + the packaging files
  local p=$1 f i=0 MODE line
  local -a files sums
  load_modes
  mapfile -t files < <(pkg_files "$p")
  # one sha256sum for all files (it prints them in argument order; a leading "\" marks an escaped name)
  (( ${#files[@]} )) && mapfile -t sums < <(cd "$TREE" && sha256sum -- "${files[@]}")
  {
    for f in "${files[@]}"; do
      line=${sums[i]#\\}; i=$((i + 1))
      mode_of "$f"
      printf '%s %s %s\n' "$f" "$MODE" "${line:0:64}"
    done
    for f in "$PKGS/$p"/*; do
      case "$f" in *.pkg.tar.zst|*.sig|*.log) continue ;; esac
      [[ -f $f ]] && printf '%s %s\n' "$(basename "$f")" "$(tr -d '\r' < "$f" | sha256sum | cut -d' ' -f1)"
    done
  } | sha256sum | cut -d' ' -f1
}

cmd_install() {
  local p=$1 dest=$2 f n=0 MODE d lastdir= bmode=
  local -a batch=()
  [[ -d $dest ]] || die "no such directory: $dest"
  load_modes
  # 주의(성능): 이걸 바꾸면 느려져요 — 파일마다 install을 따로 띄우지 않고, 같은 폴더·같은 권한의 파일을 모아 한 번에 복사해요.
  # One "install" per run of files that share a folder and a mode (install -t), not one per file: the
  # packages are about 1800 files in about 250 folders, and each install is a process to start.
  # flush copies the collected files into $lastdir, so it runs before lastdir or the mode changes.
  flush() {
    if (( ${#batch[@]} )); then
      install -m "$bmode" -t "$dest/$lastdir" -- "${batch[@]}"
      batch=()
    fi
  }
  while IFS= read -r f; do
    # the list is sorted: one install -d per directory, not per file
    d=.; [[ $f == */* ]] && d=${f%/*}
    if [[ -L $TREE/$f ]]; then
      flush
      [[ $d == "$lastdir" ]] || { install -d "$dest/$d"; lastdir=$d; }
      cp -P "$TREE/$f" "$dest/$f"
    else
      mode_of "$f"
      if [[ $d != "$lastdir" || $MODE != "$bmode" ]]; then
        flush
        [[ $d == "$lastdir" ]] || { install -d "$dest/$d"; lastdir=$d; }
        bmode=$MODE
      fi
      batch+=("$TREE/$f")
    fi
    n=$((n + 1))
  done < <(pkg_files "$p")
  flush
  (( n )) || die "$p: files.list matches nothing in $TREE"
  # the directories other packages own with special modes
  [[ -d $dest/etc/sudoers.d ]] && chmod 750 "$dest/etc/sudoers.d"
  # polkit owns its rules directories as 0750 root:polkitd (fixed GID 102, polkit's sysusers.d): the same
  # here, or every install/upgrade printed "directory permissions/ownership differ on /etc/polkit-1/rules.d/"
  local pd
  for pd in "$dest/etc/polkit-1/rules.d" "$dest/usr/share/polkit-1/rules.d"; do
    [[ -d $pd ]] && { chmod 750 "$pd"; chown 0:102 "$pd" 2>/dev/null || true; }
  done
  # ship Python bytecode: /usr is not writable for users, they could never cache it themselves.
  # checked-hash stays valid whatever happens to file times; 70-delay-pycache.hook redoes it
  # when Python itself is upgraded.
  if [[ -d $dest/usr/share/delayos ]] && find "$dest/usr/share/delayos" -name '*.py' -print -quit | grep -q .; then
    python3 -X no_debug_ranges -m compileall -q -s "$dest" -p / --invalidation-mode checked-hash "$dest/usr/share/delayos" >/dev/null \
      || echo "content-pkgs: bytecode precompile failed for $p (apps compile at start)" >&2
  fi
  # DelayStrap's play path is C (delaystrap/launch.c). The installed system has no compiler (round 18 diet), so
  # delay-cache-build could only link it to the bash version; the package ships the program instead, built
  # here (static: no loader at start, glibc updates cannot break it). No compiler on this machine: bash version.
  # It goes to /usr/lib/delayos/delaystrap-launch, never to apps/delaystrap/launch: 12.11 systems have that
  # path already (delay-cache-build's link, owned by no package), and pacman stops the whole update on a
  # file that exists. delay-cache-build links apps/delaystrap/launch (the path everything calls) to it.
  local lc=$dest/usr/share/delayos/apps/delaystrap lb=$dest/usr/lib/delayos/delaystrap-launch
  if [[ -f $lc/launch.c ]]; then
    mkdir -p "${lb%/*}"
    if command -v cc >/dev/null 2>&1 &&
       { cc -O2 -s -static -o "$lb" "$lc/launch.c" || cc -O2 -s -o "$lb" "$lc/launch.c"; } >/dev/null 2>&1; then
      chmod 755 "$lb"
    else
      echo "content-pkgs: launch.c not built for $p (no compiler here; the bash version is used)" >&2
    fi
  fi
  # game controls input helper (apps/android/gcinput.c, root through pkexec): keys -> touches in Android games.
  # Built the same way; without it the overlay still shows the keys, they just do nothing in the game.
  local gc=$dest/usr/share/delayos/apps/android/gcinput.c gb=$dest/usr/lib/delayos/delay-gamecontrols-input
  if [[ -f $gc ]]; then
    mkdir -p "${gb%/*}"
    if command -v cc >/dev/null 2>&1 &&
       { cc -O2 -s -static -o "$gb" "$gc" -lm || cc -O2 -s -o "$gb" "$gc" -lm; } >/dev/null 2>&1; then
      chmod 755 "$gb"
    else
      echo "content-pkgs: gcinput.c not built for $p (no compiler here; game controls cannot press keys)" >&2
    fi
  fi
  echo "$p: $n files"
}

# /etc files a user may edit are backup files (pacman keeps the user's version and writes .pacnew).
# Hooks, units, sudoers and autostart entries are code, not configuration: always replaced.
cmd_backup() {
  pkg_files "$1" | grep '^etc/' | grep -Ev '^etc/(pacman\.d/hooks|systemd/system|sudoers.d|grub.d|xdg/autostart|xdg/menus|skel)/' || true
}

cmd_strip() {
  local airootfs=$1 profiledef=$2; shift 2
  local pkg f n=0 tmp
  local -A seen=()
  [[ -d $airootfs ]] || die "no such directory: $airootfs"
  # 주의(성능): 이걸 바꾸면 느려져요 — 파일마다 rm, rmdir, sed -i를 따로 띄우지 않고 목록을 모아 끝에서 한 번씩만 실행해요.
  # The loop only collects (bash builtins): the files to delete, their folders, and one sed line per path.
  # Then one rm, one rmdir and one sed do the work. Before, every path of every package started a rm, a
  # subshell with rmdir and a sed -i that rewrote profiledef.sh: thousands of processes per ISO build.
  tmp=$(mktemp -d)
  : > "$tmp/files"; : > "$tmp/dirs"; : > "$tmp/sed"
  for pkg in "$@"; do
    while IFS= read -r f; do
      [[ $f == .* || $f == */ ]] && continue
      if [[ -z ${seen[$f]:-} && ( -e $airootfs/$f || -L $airootfs/$f ) ]]; then
        seen[$f]=1
        printf '%s\0' "$f" >> "$tmp/files"; n=$((n + 1))
        # (a file directly in / has no folder to remove)
        [[ $f == */* ]] && printf '%s\0' "${f%/*}" >> "$tmp/dirs"
      fi
      # mkarchiso stops when a file_permissions entry points into a directory that is gone
      printf '%s\n' "\\|^[[:space:]]*\\[\"/$f\"\\]=|d" >> "$tmp/sed"
    done < <(bsdtar -tf "$pkg")
  done
  if [[ -s $tmp/files ]]; then
    ( cd "${airootfs:?}" && xargs -0 rm -f -- < "$tmp/files" )
  fi
  if [[ -s $tmp/dirs ]]; then
    # rmdir -p walks up from each folder and stops at the first one that still has something in it; a
    # folder an earlier argument already removed is an error it reports and goes on from (hence || true)
    ( cd "$airootfs" && sort -zu "$tmp/dirs" | xargs -0 rmdir -p --ignore-fail-on-non-empty -- 2>/dev/null ) || true
  fi
  if [[ -f $profiledef && -s $tmp/sed ]]; then
    sed -i -f "$tmp/sed" "$profiledef"
  fi
  rm -rf "$tmp"
  echo "content-pkgs: $n files now come from packages instead of the ISO overlay"
}

case "${1:-}" in
  list)    content_pkgs ;;
  files)   pkg_files "${2:?package}" ;;
  check)   cmd_check ;;
  hash)    cmd_hash "${2:?package}" ;;
  install) cmd_install "${2:?package}" "${3:?destdir}" ;;
  backup)  cmd_backup "${2:?package}" ;;
  strip)   shift; (( $# >= 3 )) || die "usage: strip <airootfs> <profiledef.sh> <pkgfile>..."; cmd_strip "$@" ;;
  *) sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
