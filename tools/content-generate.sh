#!/usr/bin/env bash
# 하는 일: 소스에서 만들어지는 파일(번역 표 TrTable.js, .qm 파일, 커서 테마)을 생성해요.
# 부르는 곳: build.sh (ISO를 만들기 전), tools/repo-build.sh (패키지를 빌드하기 전).
# Generates the files of the DelayOS content packages that are made from sources, not committed as they are:
#   - the shell's translation table DelayUI/TrTable.js          (tools/i18n-jstable.sh: bash + perl)
#   - the apps' Qt translation tables i18n/<lang>/*.qm          (tools/i18n-qm.sh: python3 + lrelease, qt6-tools)
#   - the Delay Cursor pointer theme usr/share/icons/Delay-Cursor (tools/make-delay-cursor.sh: librsvg + xcursorgen)
# into <root>/profile/airootfs. The one place these steps live: build.sh runs it on the repository before the
# ISO, tools/repo-build.sh runs it on its copy of the tree before the content packages, so a package built for the
# repository has the same files as the one in the ISO (2026.12.06: a delayos-shell built by repo-build alone had
# no Delay-Cursor at all).
#
# Usage (as root on Arch, the needed tools are installed with pacman):  tools/content-generate.sh [<root>]
set -euo pipefail
ROOT="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)}"
die()  { printf 'content-generate: %s\n' "$*" >&2; exit 1; }
warn() { printf 'content-generate: WARNING: %s\n' "$*" >&2; }
[[ -d $ROOT/profile/airootfs ]] || die "$ROOT/profile/airootfs does not exist"
export DELAYOS_REPO_ROOT="$ROOT"

bash "$ROOT/tools/i18n-jstable.sh" || die "tools/i18n-jstable.sh failed"

pacman -S --noconfirm --needed qt6-tools python >/dev/null 2>&1 || warn "qt6-tools could not be installed"
if command -v lrelease6 >/dev/null || [[ -x /usr/lib/qt6/bin/lrelease ]] || command -v lrelease >/dev/null; then
  bash "$ROOT/tools/i18n-qm.sh" || warn "tools/i18n-qm.sh failed: the committed .qm tables are used as they are"
else
  warn "lrelease (qt6-tools) is not installed: the committed .qm tables of the apps are used as they are"
fi

pacman -S --noconfirm --needed librsvg xorg-xcursorgen >/dev/null 2>&1 \
  || die "librsvg/xorg-xcursorgen could not be installed (Delay Cursor)"
bash "$ROOT/tools/make-delay-cursor.sh" "$ROOT/profile/airootfs" || die "tools/make-delay-cursor.sh failed"
C="$ROOT/profile/airootfs/usr/share/icons/Delay-Cursor"
[[ -s $C/index.theme && -n $(ls -A "$C/cursors" 2>/dev/null) ]] || die "Delay-Cursor was not generated ($C)"
