#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Optional per-user application entry for the WSL distribution.
set -euo pipefail
app=$(realpath -e -- "$1")
[[ "$app" == /mnt/?/*/DelayOS/Valorant/delay-valorant && -x "$app" ]] || exit 2
case "$app" in
    *[![:alnum:]/._\ -]*) echo 'Unsupported desktop path' >&2; exit 2 ;;
esac
"$app" --check
folder="$HOME/.local/share/applications"
entry="$folder/org.delayos.Valorant.desktop"
icon=/mnt/c/ProgramData/Riot\ Games/Metadata/valorant.live/valorant.live.ico
[[ -f "$icon" ]] || icon="$(dirname "$app")/assets/delayos.png"
mkdir -p "$folder"
set -o noclobber
cat > "$entry" <<EOF
[Desktop Entry]
Type=Application
Name=VALORANT (Windows)
Name[ko]=발로란트 (Windows)
Comment=Open the Windows Riot Client from WSL
Comment[ko]=Windows에서 Riot 클라이언트로 발로란트 실행
Exec="$app" --play
Icon=$icon
Terminal=false
StartupNotify=false
Categories=Game;
Keywords=DelayOS;Riot;Valorant;
Keywords[ko]=DelayOS;Riot;Valorant;발로란트;
EOF
echo "$entry"
