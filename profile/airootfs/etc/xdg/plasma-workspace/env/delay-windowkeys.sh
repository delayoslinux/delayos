if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# DelayOS window keys (sourced by startplasma before KWin and kglobalacceld start).
_wk_cfg="${XDG_CONFIG_HOME:-$HOME/.config}"
_k="$_wk_cfg/kglobalshortcutsrc"

# 주의(성능): 이걸 바꾸면 느려져요 — 작은 설정 파일은 grep 대신 셸 내장 read로 읽어요 (로그인할 때마다 프로세스 세 개를 덜 만들어요).
# _wk_line FILE LINE: is LINE (whole line, no pattern) in FILE? Shell builtins only. Used for the small files
# (~/.config/delayosrc, kdedefaults/kwinrc: a few lines each); kglobalshortcutsrc has hundreds of lines and kwinrc
# can grow long, where one grep is faster than a shell loop, so those keep it.
_wk_line() {
    [ -r "$1" ] || return 1
    while IFS= read -r _wk_v || [ -n "$_wk_v" ]; do
        [ "$_wk_v" = "$2" ] && return 0
    done < "$1"
    return 1
}

# Meta+Down belongs to the KWin script delayos_windowkeys (restore a maximised/snapped window first, then
# minimise, as on Windows). Older user configs gave Meta+Down to KWin's own "Window Minimize"; two actions
# cannot share a key, so move that one to Meta+PgDown (its KDE default). One grep per login; the file is only
# touched when the old line is there.
if [ -f "$_k" ] && grep -q '^Window Minimize=Meta+Down,' "$_k"; then
    sed -i 's/^Window Minimize=Meta+Down,/Window Minimize=Meta+PgDown,/' "$_k"
fi

# Alt+Tab layout: Plasma copies the look-and-feel defaults to ~/.config/kdedefaults once, and that copy wins
# over /etc/xdg/kwinrc. Users from before delay_grid have thumbnail_grid there; a layout the user picked is in
# their own kwinrc and is not touched. docs/en/latency.md, "Alt+Tab".
_k="$_wk_cfg/kdedefaults/kwinrc"
if [ -f "$_k" ] && [ -d /usr/share/kwin/tabbox/delay_grid ] && _wk_line "$_k" LayoutName=thumbnail_grid; then
    sed -i 's/^LayoutName=thumbnail_grid$/LayoutName=delay_grid/' "$_k"
fi

# Virtual desktop names: KWin's own "Desktop N" in every language but Korean, where they are "데스크톱 N"
# like the rest of DelayOS. Written to the user's kwinrc when the session is Korean and no name is set;
# taken out again when the language is no longer Korean. A name the user typed is never touched.
_k="$_wk_cfg/kwinrc"
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
ko*)
    if ! grep -qs '^Name_[0-9]*=' "$_k"; then
        for _wk_n in 1 2 3 4; do
            kwriteconfig6 --file "$_k" --group Desktops --key "Name_$_wk_n" "데스크톱 $_wk_n"
        done
    fi ;;
*)
    if grep -qs '^Name_[1-4]=데스크톱 [1-4]$' "$_k"; then
        sed -i '/^Name_\([1-4]\)=데스크톱 \1$/d' "$_k"
    fi ;;
esac
_k="$_wk_cfg/kglobalshortcutsrc"

# Meta+R is Run (org.delayos.run). Spectacle's "record a region" asks for Meta+Shift+R and Meta+R, and its
# default is in force as long as the user's file has no RecordRegion line: give it Meta+Shift+R only.
if [ -f "$_k" ] && ! grep -q '^RecordRegion=' "$_k"; then
    kwriteconfig6 --file "$_k" --group services --group org.kde.spectacle.desktop --key RecordRegion 'Meta+Shift+R'
fi

# Windows 11 keys (docs/en/keyboard-shortcuts.md), once per user: the marker in ~/.config/delayosrc makes it a
# one-time change, a normal login reads the marker with shell builtins. New users already have the new keys from /etc/skel, so
# nothing matches for them. Only keys still at the old DelayOS or KDE default are changed: a key the user set
# stays. The command bar's Meta+Space -> Meta+S is a widget setting and is moved by Plasma's update script
# /usr/share/plasma/shells/org.kde.plasma.desktop/contents/updates/delayos-win11-keys.js.
if ! _wk_line "$_wk_cfg/delayosrc" win11keys=1; then
    if [ -f "$_k" ]; then
        # Overview gives up Meta+W (Widgets on Windows); F11 and Ctrl+F1..F4 go back to the apps; Meta+Q
        # (activities) becomes search; KWin's tile editor moves from Meta+T (taskbar key) to Meta+Z (Snap
        # layouts); Meta+Esc (close the magnifier) joins Meta+0 for the zoom
        sed -i \
            -e 's/^Overview=Meta+Tab\\tMeta+W,/Overview=Meta+Tab,/' \
            -e 's/^Window Fullscreen=F11,/Window Fullscreen=none,/' \
            -e 's/^manage activities=Meta+Q,/manage activities=none,/' \
            -e 's/^Edit Tiles=Meta+T,/Edit Tiles=Meta+Z,/' \
            -e 's/^Switch to Desktop \([1-4]\)=Ctrl+F\1,/Switch to Desktop \1=none,/' \
            "$_k"
        # an action kglobalacceld has not written yet still has the KDE default key: write the new one
        _wk_add() {   # group key value: only when the key is not in the file at all
            grep -q "^$2=" "$_k" || kwriteconfig6 --file "$_k" --group "$1" --key "$2" "$3"
        }
        _wk_add plasmashell "manage activities" "none,Meta+Q,Show Activity Switcher"
        _wk_add kwin "Edit Tiles" "Meta+Z,Meta+T,Toggle Tiles Editor"
        for _wk_n in 1 2 3 4; do
            _wk_add kwin "Switch to Desktop $_wk_n" "none,Ctrl+F$_wk_n,Switch to Desktop $_wk_n"
        done
        # zoom reset keeps Meta+0 and gets Meta+Esc (kwriteconfig6 stores the tab between the keys as \t)
        if grep -q '^view_actual_size=Meta+0,' "$_k"; then sed -i '/^view_actual_size=/d' "$_k"; fi
        _wk_add kwin view_actual_size "$(printf 'Meta+0\tMeta+Esc,Meta+0,Zoom to Actual Size')"
        # app launch keys: unset (= the app's default) or still the default -> off
        _wk_svc() {   # desktop file, key, old default
            _wk_v=$(kreadconfig6 --file "$_k" --group services --group "$1" --key "$2")
            if [ -z "$_wk_v" ] || [ "$_wk_v" = "$3" ]; then
                kwriteconfig6 --file "$_k" --group services --group "$1" --key "$2" none
            fi
        }
        _wk_svc org.kde.spectacle.desktop ActiveWindowScreenShot Meta+Print   # Meta+Print = save a screenshot
        _wk_svc org.kde.plasma-systemmonitor.desktop _launch Meta+Esc
        unset -f _wk_add _wk_svc
    fi
    # Meta+Space and Ctrl+Space switch the input language (한/영) as on Windows, next to the 한/영 key and
    # Right Alt: added to fcitx5's trigger keys when they are still DelayOS's (only 0=Hangul)
    _wk_f="$_wk_cfg/fcitx5/config"
    # (awk exits 0 only when it added the keys)
    if [ -f "$_wk_f" ] && awk '
        function add() { print "1=Super+space"; print "2=Control+space"; c = 1 }
        f == 2 { if ($0 !~ /^[0-9]+=/) add(); f = 0 }
        f == 1 { f = ($0 == "0=Hangul") ? 2 : 0 }
        $0 == "[Hotkey/TriggerKeys]" { f = 1 }
        { print }
        END { if (f == 2) add(); exit !c }
    ' "$_wk_f" > "$_wk_f.delay-new" 2>/dev/null; then
        mv -f "$_wk_f.delay-new" "$_wk_f"
    fi
    rm -f "$_wk_f.delay-new"
    kwriteconfig6 --file "$_wk_cfg/delayosrc" --group Migrations --key win11keys 1
fi

# 12-10 Windows keys, second set: Win+Shift+Up (maximize vertically), Win+Alt+K (microphone). Once per user;
# a key the user already set stays (only written while kglobalacceld still has the action at its default).
if ! _wk_line "$_wk_cfg/delayosrc" win11keys2=1; then
    if [ -f "$_k" ]; then
        grep -q '^Window Maximize Vertical=' "$_k" && ! grep -q '^Window Maximize Vertical=none,' "$_k" ||
            kwriteconfig6 --file "$_k" --group kwin --key "Window Maximize Vertical" "Meta+Shift+Up,none,Maximize Window Vertically"
        grep -q '^Window One Screen Up=Meta+Shift+Up,' "$_k" && sed -i 's/^Window One Screen Up=Meta+Shift+Up,/Window One Screen Up=none,/' "$_k"
        _wk_v=$(kreadconfig6 --file "$_k" --group kmix --key mic_mute); _wk_t=$(printf "\t")
        case "$_wk_v" in
            ""|"Microphone Mute${_wk_t}Meta+Volume Mute"|"Microphone Mute${_wk_t}Meta+Volume Mute,"*)
                kwriteconfig6 --file "$_k" --group kmix --key mic_mute "$(printf 'Microphone Mute\tMeta+Volume Mute\tMeta+Alt+K,Microphone Mute\tMeta+Volume Mute,Mute Microphone')" ;;
        esac
        grep -q '^Switch to Next Keyboard Layout=Meta+Alt+K,' "$_k" && sed -i 's/^Switch to Next Keyboard Layout=Meta+Alt+K,/Switch to Next Keyboard Layout=none,/' "$_k"
        grep -q '^Switch to Next Keyboard Layout=' "$_k" || kwriteconfig6 --file "$_k" --group "KDE Keyboard Layout Switcher" --key "Switch to Next Keyboard Layout" "none,Meta+Alt+K,Switch to Next Keyboard Layout"
        # group, key, the KDE default "active" part, new value: written only while the key is unset or at the default
        _wk_def() {
            _wk_v=$(kreadconfig6 --file "$_k" --group "$1" --key "$2")
            case "$_wk_v" in ""|"$3,"*) kwriteconfig6 --file "$_k" --group "$1" --key "$2" "$(printf "$4")" ;; esac
        }
        _wk_def kwin "Window Operations Menu" "Alt+F3" 'Alt+Space\tAlt+F3,Alt+F3,Window Menu'
        _wk_def kwin "Window Quick Tile Top" "none" 'Meta+Alt+Up,Meta+Up,Quick Tile Window to the Top'
        _wk_def kwin "Window Quick Tile Bottom" "none" 'Meta+Alt+Down,Meta+Down,Quick Tile Window to the Bottom'
        _wk_def kwin "Show Desktop" "Meta+D" 'Meta+D\tMeta+\,,Meta+D,Peek at Desktop'
        _wk_def plasmashell "activate application launcher" "Meta${_wk_t}Alt+F1" 'Meta\tAlt+F1\tCtrl+Esc,Meta\tAlt+F1,Activate Application Launcher'
        # Spectacle: the window shot was turned off for Meta+Print (first set); Win+Alt+PrtScn and Win+Alt+R
        _wk_v=$(kreadconfig6 --file "$_k" --group services --group org.kde.spectacle.desktop --key ActiveWindowScreenShot)
        [ "$_wk_v" = none ] && kwriteconfig6 --file "$_k" --group services --group org.kde.spectacle.desktop --key ActiveWindowScreenShot 'Meta+Alt+Print'
        unset -f _wk_def
    fi
    kwriteconfig6 --file "$_wk_cfg/delayosrc" --group Migrations --key win11keys2 1
fi
unset -f _wk_line
unset _k _wk_cfg _wk_f _wk_n _wk_v _wk_t
