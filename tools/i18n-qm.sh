#!/usr/bin/env bash
# 하는 일: 앱들의 Qt 번역 파일(.qm)을 i18n/*.json에서 컴파일해요.
# 부르는 곳: tools/content-generate.sh (빌드 때).
# Compiles the Qt tables of the DelayOS apps from usr/share/delayos/i18n/<lang>.json (docs/en/i18n.md):
#   i18n/<lang>/common.qm   every qsTr("...") text of every app (apps/*/qml, apps/syskit/qml/DelaySys, .js) that
#                           <lang>.json has: apps/common/i18n.py installs common.qm of the whole chain
#                           (en first, then pt, then pt-BR ...), so a text missing in a language shows in English
#   i18n/en/delaystrap.qm   DelayStrap's own English table (kept: older DelayStrap builds load only this one)
# for every <lang>.json (en.json is the reference: every text has an English entry there). Also regenerates the
# shell's Tr.js table (tools/i18n-jstable.sh). Needs python3 (tools/i18n.py) and lrelease (qt6-tools).
# The .qm files are committed like the sources.
set -euo pipefail
export LC_ALL=C.UTF-8
ROOT="${DELAYOS_REPO_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)}"
APPS="$ROOT/profile/airootfs/usr/share/delayos/apps"
I18N="$ROOT/profile/airootfs/usr/share/delayos/i18n"
LRELEASE=$(command -v lrelease6 || command -v /usr/lib/qt6/bin/lrelease || command -v lrelease || true)

bash "$ROOT/tools/i18n-jstable.sh"
[[ -n $LRELEASE ]] || { echo "i18n-qm: lrelease not found (pacman -S qt6-tools): .qm files not rebuilt" >&2; exit 1; }
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
for tf in $(ls "$I18N" | grep -E '^[a-z]{2,3}([-_][A-Za-z0-9]+)?\.json$'); do
  lang=${tf%.json}
  python3 "$ROOT/tools/i18n.py" check "$I18N/$tf" || echo "i18n-qm: $tf: placeholder problems above (the table is made anyway)" >&2
  mkdir -p "$I18N/$lang"
  python3 "$ROOT/tools/i18n.py" ts "$I18N/$tf" "$tmp/$lang.ts" "$APPS"
  "$LRELEASE" -silent "$tmp/$lang.ts" -qm "$I18N/$lang/common.qm"
  echo "i18n-qm: $lang -> i18n/$lang/common.qm"
done
python3 "$ROOT/tools/i18n.py" ts "$I18N/en.json" "$tmp/delaystrap.ts" "$APPS/delaystrap"
"$LRELEASE" -silent "$tmp/delaystrap.ts" -qm "$I18N/en/delaystrap.qm"
echo "i18n-qm: texts of the apps still without an English entry:"
python3 "$ROOT/tools/i18n.py" missing "$I18N/en.json" "$APPS" | head -50
