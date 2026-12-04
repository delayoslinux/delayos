// DelayOS Windows 11 keys: the command bar (search) moves from Meta+Space to Meta+S, as Win+S on Windows;
// Meta+Space goes back to the input language switch (fcitx5, 한/영). Plasma runs this once per user at the
// next login. Only a command bar still on the old DelayOS key is changed; a key the user picked stays.
// The rest of the move (kglobalshortcutsrc, fcitx5) is done by /etc/xdg/plasma-workspace/env/delay-windowkeys.sh.
panels().forEach(function (p) {
    p.widgets("org.delayos.commandbar").forEach(function (w) {
        if (String(w.globalShortcut) === "Meta+Space") w.globalShortcut = "Meta+S";
    });
});
