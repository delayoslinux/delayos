if [ -n "$DELAY_STOCK" ]; then return 0; fi  # recovery session: plain KDE
# DelayOS window keys (sourced by startplasma before KWin starts): Meta+Down belongs to the KWin script
# delayos_windowkeys (restore a maximised/snapped window first, then minimise, as on Windows). Older user
# configs gave Meta+Down to KWin's own "Window Minimize"; two actions cannot share a key, so move that one
# to Meta+PgDown (its KDE default). One grep per login; the file is only touched when the old line is there.
_k="${XDG_CONFIG_HOME:-$HOME/.config}/kglobalshortcutsrc"
if [ -f "$_k" ] && grep -q '^Window Minimize=Meta+Down,' "$_k"; then
    sed -i 's/^Window Minimize=Meta+Down,/Window Minimize=Meta+PgDown,/' "$_k"
fi
unset _k
