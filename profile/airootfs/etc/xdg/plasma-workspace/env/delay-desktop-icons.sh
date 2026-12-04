if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# "This PC", "Recycle Bin" and "Delay Store" on the desktop, top left, as on Windows (round 17).
# Sourced by startplasma before
# plasmashell starts; once per user (marker in ~/.config/delayosrc: a normal login costs one grep). Icons the
# user deletes afterwards stay deleted. Names follow the session language (Name / Name[ko]: 내 PC, 휴지통,
# 딜레이스토어). desktopicons=1: the first two (round 17); =2 adds the Store icon, also for those who had 1;
# =3: versions 1 and 2 did not expand $HOME of user-dirs.dirs and wrote the icons to ~/$HOME/Desktop, where
# Plasma never showed them: they move to the real desktop folder.
_di_cfg="${XDG_CONFIG_HOME:-$HOME/.config}"
_di_v=$(sed -n 's/^desktopicons=\([0-9]*\)$/\1/p' "$_di_cfg/delayosrc" 2>/dev/null | head -n1)
if [ "${_di_v:-0}" -lt 3 ]; then
    # the desktop folder from user-dirs.dirs (바탕 화면 on Korean folder names), without starting a process
    _di_dir=$(sed -n 's/^XDG_DESKTOP_DIR="\(.*\)"$/\1/p' "$_di_cfg/user-dirs.dirs" 2>/dev/null)
    _di_dir=${_di_dir:-'$HOME/Desktop'}
    case $_di_dir in '$HOME'*) _di_dir=$HOME${_di_dir#'$HOME'} ;; esac
    mkdir -p "$_di_dir"
    # icons of versions 1 and 2 in ~/$HOME/<desktop folder>
    _di_bad="$HOME/\$HOME"
    if [ -d "$_di_bad" ]; then
        for _di_f in "$_di_bad"/*/this-pc.desktop "$_di_bad"/*/trash.desktop "$_di_bad"/*/delay-store.desktop; do
            [ -e "$_di_f" ] || continue
            [ -e "$_di_dir/${_di_f##*/}" ] || mv "$_di_f" "$_di_dir/"
        done
        rm -f "$_di_bad"/*/.directory
        rmdir "$_di_bad"/* "$_di_bad" 2>/dev/null
    fi
    if [ "${_di_v:-0}" -lt 1 ]; then
    [ -e "$_di_dir/this-pc.desktop" ] || cat > "$_di_dir/this-pc.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=This PC
Name[ko]=내 PC
Comment=Drives and folders on this computer
Comment[ko]=이 컴퓨터의 드라이브와 폴더
Exec=delay-files home:
Icon=computer
Terminal=false
DESK
    # a Link to trash:/ gets the empty / full icon and "Empty Recycle Bin" in the desktop's menu from Plasma
    [ -e "$_di_dir/trash.desktop" ] || cat > "$_di_dir/trash.desktop" <<'DESK'
[Desktop Entry]
Type=Link
Name=Recycle Bin
Name[ko]=휴지통
URL=trash:/
Icon=user-trash-full
EmptyIcon=user-trash
DESK
    fi
    if [ "${_di_v:-0}" -lt 2 ]; then
    [ -e "$_di_dir/delay-store.desktop" ] || cat > "$_di_dir/delay-store.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=Delay Store
Name[ko]=딜레이스토어
Comment=Get apps and games
Comment[ko]=앱과 게임 받기
Exec=delay-store
Icon=delayos-store
Terminal=false
DESK
    fi
    chmod +x "$_di_dir/this-pc.desktop" "$_di_dir/delay-store.desktop" 2>/dev/null
    kwriteconfig6 --file "$_di_cfg/delayosrc" --group Migrations --key desktopicons 3
    unset _di_dir _di_bad _di_f
fi
unset _di_cfg _di_v
