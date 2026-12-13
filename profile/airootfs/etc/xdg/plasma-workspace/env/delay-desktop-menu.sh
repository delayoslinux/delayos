if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# DelayOS desktop right-click menu: makes sure the Plasma layout uses it.
# Sourced by startplasma before plasmashell starts. The mouse actions of the desktop are the root
# group [ActionPlugins][0] of plasma-org.kde.plasma.desktop-appletsrc; new users get it from
# /etc/skel. Handled here:
#   - no layout file (it was deleted to reset the layout): start it with the DelayOS mouse
#     actions, Plasma then adds the default layout to it;
#   - a layout from before this update, which still names KDE's menu (org.kde.contextmenu) for
#     the right button: switched once. The marker in ~/.config/delayosrc makes it a one-time
#     change, so whoever picks another mouse action afterwards keeps it;
#   - the plugin cannot be loaded (missing, or built for another libPlasma after an update):
#     KDE's menu is used until it loads again, instead of a desktop without any menu.
_dm_cfg="${XDG_CONFIG_HOME:-$HOME/.config}"
_dm_rc="$_dm_cfg/plasma-org.kde.plasma.desktop-appletsrc"
_dm_so=/usr/lib/qt6/plugins/plasma/containmentactions/org.delayos.desktopmenu.so
_dm_set() {
    kwriteconfig6 --file "$_dm_rc" --group ActionPlugins --group 0 --key 'RightButton;NoModifier' "$1"
}
# Whether the plugin loads is asked from ldd, but only after something changed: the answer is kept
# in ~/.cache/delayos/desktopmenu.ldd and is good while that file is newer than the plugin and than
# pacman's package database (any installed, updated or removed package touches the directory).
# A normal login then costs two file tests instead of an ldd run (7 ms warm, 57 ms on a cold cache).
_dm_ok() {
    [ -e "$_dm_so" ] || return 1
    _dm_st="${XDG_CACHE_HOME:-$HOME/.cache}/delayos/desktopmenu.ldd"
    if [ "$_dm_st" -nt "$_dm_so" ] && [ "$_dm_st" -nt /var/lib/pacman/local ] && read -r _dm_r < "$_dm_st"; then
        [ "$_dm_r" = ok ]; return
    fi
    if ldd "$_dm_so" 2>/dev/null | grep -q 'not found'; then _dm_r=bad; else _dm_r=ok; fi
    mkdir -p "${_dm_st%/*}" 2>/dev/null && echo "$_dm_r" > "$_dm_st" 2>/dev/null
    [ "$_dm_r" = ok ]
}
# 주의(성능): 이걸 바꾸면 느려져요 — grep 대신 셸 내장 read로 표시 줄을 찾아요 (로그인할 때마다 프로세스 하나 덜 만들어요).
# the marker line "desktopmenu=1" in ~/.config/delayosrc, read with shell builtins (was a grep at every login)
_dm_done() {
    [ -r "$_dm_cfg/delayosrc" ] || return 1
    while IFS= read -r _dm_r || [ -n "$_dm_r" ]; do
        [ "$_dm_r" = desktopmenu=1 ] && return 0
    done < "$_dm_cfg/delayosrc"
    return 1
}
if _dm_ok; then
    if [ ! -e "$_dm_rc" ]; then
        mkdir -p "$_dm_cfg" && cp /etc/skel/.config/plasma-org.kde.plasma.desktop-appletsrc "$_dm_rc" 2>/dev/null
    elif ! _dm_done; then
        _dm_set org.delayos.desktopmenu
        kwriteconfig6 --file "$_dm_cfg/delayosrc" --group Migrations --key desktopmenu 1
    fi
elif grep -qs '^RightButton;NoModifier=org.delayos.desktopmenu$' "$_dm_rc"; then
    _dm_set org.kde.contextmenu
    kwriteconfig6 --file "$_dm_cfg/delayosrc" --group Migrations --key desktopmenu --delete
fi
unset -f _dm_set _dm_ok _dm_done
unset _dm_cfg _dm_rc _dm_so _dm_st _dm_r
