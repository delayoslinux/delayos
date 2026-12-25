if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# Sourced by startplasma at every login (no process is started unless a link is missing).
# KDE's GTK settings module (kded gtkconfig) draws the title-bar buttons of GTK apps from the Aurorae
# theme of the window frame, but it only looks for that theme under ~/.local/share/aurorae/themes. The
# DelayOS frames are installed in /usr/share, so every login logged about 50 "Cannot open file
# .../aurorae/themes/DelayOS/close.svg" lines and GTK apps got no DelayOS buttons. A link per theme fixes both.
for _t in DelayOS DelayOS-Light; do
    _d="${XDG_DATA_HOME:-$HOME/.local/share}/aurorae/themes"
    if [ -d "/usr/share/aurorae/themes/$_t" ] && [ ! -e "$_d/$_t" ]; then
        mkdir -p "$_d" && ln -sfn "/usr/share/aurorae/themes/$_t" "$_d/$_t"
    fi
done
unset _t _d
# 12-25: the buttons then came out tiny and stretched (the 46x28 frame button, drawn into a square picture, shown
# at 18x18: a 4x7 px glyph; a tester could hardly see Lutris's window buttons). The size is set right in
# /usr/share/delayos/gtk/titlebuttons.css; GTK reads only the user's gtk.css besides the theme, so that file
# imports it, as its first line (kded gtkconfig puts its own "@import 'colors.css'" there the same way).
# 주의(성능): 이미 들어 있으면 첫 줄만 읽고 끝나요 (프로세스를 시작하지 않아요).
_c=/usr/share/delayos/gtk/titlebuttons.css
# Second line: the buttons' pictures themselves. kded's GTK module loads window_decorations.css on Wayland;
# a GTK program on X11 (Xwayland) did not get it and showed Breeze's own chevrons, stretched to the size
# above (12-26, Lutris with GDK_BACKEND=x11). Imported from gtk.css it applies on both.
_d="@import 'window_decorations.css';"
if [ -r "$_c" ]; then
    _i="@import url(\"file://$_c\");"
    for _v in gtk-3.0 gtk-4.0; do
        _f="${XDG_CONFIG_HOME:-$HOME/.config}/$_v/gtk.css"; _l=; _m=
        if [ -r "$_f" ]; then { IFS= read -r _l; IFS= read -r _m; } < "$_f"; fi
        [ "$_l" = "$_i" ] && [ "$_m" = "$_d" ] && continue
        # (cat into the file: a gtk.css that is a link into someone's dotfiles stays a link)
        mkdir -p "${_f%/*}" && { printf '%s\n%s\n' "$_i" "$_d"; [ ! -f "$_f" ] || grep -vF "$_c" "$_f" | grep -vxF "$_d"; } > "$_f.delayos" \
            && cat "$_f.delayos" > "$_f"
        rm -f "$_f.delayos"
    done
fi
unset _c _d _i _v _f _l _m
