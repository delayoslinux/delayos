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
