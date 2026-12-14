if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# "This PC" and "Trash" on the desktop, top left, as on Windows (round 17; their order: the desktop layout).
# Sourced by startplasma before
# plasmashell starts; once per user (marker in ~/.config/delayosrc: a normal login reads that small file with
# shell builtins, no process). Icons the
# user deletes afterwards stay deleted. Names follow the session language (Name / Name[ko]: 내 PC, 휴지통,
# 딜레이스토어). desktopicons=1: the first two (round 17); =2 adds the Store icon, also for those who had 1;
# =3: versions 1 and 2 did not expand $HOME of user-dirs.dirs and wrote the icons to ~/$HOME/Desktop, where
# Plasma never showed them: they move to the real desktop folder. =4 (2026-12-09): no Store icon on the desktop
# (it is in the Start menu and on the taskbar); the one DelayOS made is removed, a copy the person made stays. =5: the
# trash icon is named "Trash" like in the Files app (was "Recycle Bin").
_di_cfg="${XDG_CONFIG_HOME:-$HOME/.config}"
# 주의(성능): 이걸 바꾸면 느려져요 — sed | head 대신 셸 내장 read로 읽어서 로그인할 때마다 프로세스 두 개를 덜 만들어요.
# the first "desktopicons=<number>" line (was sed | head: two programs and a subshell at every login)
_di_v=
if [ -r "$_di_cfg/delayosrc" ]; then
    while IFS= read -r _di_l || [ -n "$_di_l" ]; do
        case $_di_l in
            desktopicons=*)
                _di_l=${_di_l#desktopicons=}
                case $_di_l in *[!0-9]*) ;; *) _di_v=$_di_l; break ;; esac ;;
        esac
    done < "$_di_cfg/delayosrc"
fi
if [ "${_di_v:-0}" -lt 6 ]; then
    # first login: user-dirs.dirs is not there yet (xdg-user-dirs-update is an autostart entry, it runs later).
    # Making ~/Desktop here made xdg-user-dirs keep the English name on a Korean system (바탕화면 for every
    # other folder's language, 12-14 test K34), so the folders are made now, in the session language.
    [ -e "$_di_cfg/user-dirs.dirs" ] || xdg-user-dirs-update >/dev/null 2>&1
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
Exec=delay-files /
Icon=computer
Terminal=false
DESK
    # a Link to trash:/ gets the empty / full icon and "Empty Recycle Bin" in the desktop's menu from Plasma
    [ -e "$_di_dir/trash.desktop" ] || cat > "$_di_dir/trash.desktop" <<'DESK'
[Desktop Entry]
Type=Link
Name=Trash
Name[ko]=휴지통
URL=trash:/
Icon=user-trash-full
EmptyIcon=user-trash
DESK
    fi
    # the Store icon of versions 2 and 3: only when it is still DelayOS's own file
    _di_f="$_di_dir/delay-store.desktop"
    if [ -f "$_di_f" ] && grep -qx 'Exec=delay-store' "$_di_f" && grep -qx 'Comment=Get apps and games' "$_di_f"; then
        rm -f "$_di_f"
    fi
    # =5 (2026-12-14): "Trash", the name the Files app and the desktop menu use (the icon said "Recycle Bin")
    if [ -f "$_di_dir/trash.desktop" ] && grep -qx 'Name=Recycle Bin' "$_di_dir/trash.desktop"; then
        sed -i 's/^Name=Recycle Bin$/Name=Trash/' "$_di_dir/trash.desktop"
    fi
    # =6 (2026-12-14): "This PC" opens This PC (the drives), not the Home page of the Files app (global retest Q2)
    if [ -f "$_di_dir/this-pc.desktop" ] && grep -qx 'Exec=delay-files home:' "$_di_dir/this-pc.desktop"; then
        sed -i 's|^Exec=delay-files home:$|Exec=delay-files /|' "$_di_dir/this-pc.desktop"
    fi
    chmod +x "$_di_dir/this-pc.desktop" 2>/dev/null
    kwriteconfig6 --file "$_di_cfg/delayosrc" --group Migrations --key desktopicons 6
    unset _di_dir _di_bad _di_f
fi
unset _di_cfg _di_v _di_l
