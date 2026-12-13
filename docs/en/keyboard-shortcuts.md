# Keyboard shortcuts

DelayOS uses the Windows 11 keys. **Win** is the Windows key (KDE calls it Meta). The same list is in
Settings › Time & language › Keyboard shortcuts. Keys can be changed or turned off in KDE's shortcut
settings (`kcmshell6 kcm_keys`, also linked from that page).

## Basics

| Keys | Action | Set in |
|---|---|---|
| Win | Start menu | `org.delayos.start` (Plasma launcher menu) |
| Win+S, Win+Q | Search (command bar) | Win+S: command bar widget shortcut (panel layout); Win+Q: `delay-search.desktop` |
| Win+R | Run: the command bar opened in command mode (`>`, runs in the terminal) | `kglobalaccel/org.delayos.run.desktop` |
| Win+I | Settings | `org.delayos.Settings.desktop` |
| Win+E | File Explorer | `org.delayos.Files.desktop` |
| Win+A | Quick settings (Control Center) | Control Center widget shortcut |
| Win+N | Notifications (Control Center, which holds the notification list) | `kglobalaccel/org.delayos.notifications.desktop` |
| Win+X | Quick link menu | `org.delayos.winx` widget shortcut |
| Win+V | Clipboard history | `org.delayos.clipboard` widget shortcut |
| Win+. or Win+; | Emoji panel | `kglobalaccel/org.delayos.emoji-panel.desktop` |
| Win+1 … Win+9 | Open or switch to the n-th app on the taskbar / dock | `delay-dock-entry-N.desktop` |
| Ctrl+Shift+Esc | Task Manager | `org.delayos.TaskManager.desktop` |
| Ctrl+Alt+T | Terminal | `org.delayos.Terminal.desktop` |
| Win+L | Lock | KDE (ksmserver) |
| Ctrl+Alt+Del | Session screen: lock, sign out, restart, shut down | KDE (ksmserver "Log Out") |
| Win+P | Display mode (duplicate, extend, …) | KDE (kscreen OSD) |
| Win+Pause | Settings › About (PC specs) | `org.delayos.about.desktop` |
| Win+U | Settings › Accessibility | `org.delayos.accessibility.desktop` |
| Win+Alt+K | Microphone on/off | plasma-pa |
| Ctrl+Esc | Start (same as the Win key) | plasmashell |
| Alt+Space | Window menu (restore, move, size, minimize, maximize, close) | KWin |
| Win+Alt+Up / Win+Alt+Down | Snap the window to the top / bottom half | KWin |
| Win+, | Peek at the desktop (press again to come back, like Win+D) | KWin |
| Win+Alt+PrtScn | Screenshot of the active window | Spectacle |
| Win+Alt+R | Start or stop recording the screen | Spectacle |

## Windows

| Keys | Action | Set in |
|---|---|---|
| Win+Tab | Task View | KWin Overview |
| Alt+Tab, Alt+Shift+Tab | Switch windows | KWin |
| Alt+F4 | Close the window | KWin |
| Win+Left / Win+Right | Snap to the left / right half | KWin quick tile |
| Win+Up | Maximize | KWin |
| Win+Shift+Up | Maximize vertically (stretch top to bottom) | KWin |
| Win+Down | Restore a maximized or snapped window, minimize a restored one | KWin script `delayos_windowkeys` |
| Win+Shift+Left / Right | Move the window to the other monitor | KWin |
| Win+M, Win+Shift+M | Minimize all windows, bring them back | `delayos_windowkeys` |
| Win+Home | Minimize all windows except the active one | `delayos_windowkeys` |
| Win+D | Show the desktop | KWin |
| Win+Z | Edit the window tile layout (KWin's tile editor, the closest thing to Snap layouts) | KWin |
| Win+Ctrl+T | Keep the window above others | KWin |
| Win+Plus, Win+Minus, Win+Esc | Magnifier: zoom in, zoom out, back to normal (Win+0 too) | KWin zoom effect |

## Virtual desktops

| Keys | Action | Set in |
|---|---|---|
| Win+Ctrl+D | New desktop (and switch to it) | `delayos_windowkeys` |
| Win+Ctrl+F4 | Close the current desktop (its windows move to the neighbouring one) | `delayos_windowkeys` |
| Win+Ctrl+Left / Right | Switch desktop | KWin |

## Screenshots and input

| Keys | Action | Set in |
|---|---|---|
| Win+Shift+S, PrtScn | Snip: capture a region, window or the screen | `org.delayos.Snip.desktop` |
| Win+PrtScn | Save the whole screen to Pictures › Screenshots, no window | `delay-screenshot-full` |
| 한/영, Right Alt, Win+Space, Ctrl+Space | Switch Korean / English input | fcitx5 trigger keys (`~/.config/fcitx5/config`) |

## Games

| Keys | Action | Set in |
|---|---|---|
| Win+G | Game mode on/off (while an Android game runs: its game controls on/off) | `delay-game-key` |
| Win+Shift+G | Edit the Android game controls | `delay-gamecontrols --edit` |
| F12 | Android game controls on/off (only while Android runs) | `delay-game-key controls` |
| Alt | While game controls are on: release / capture the mouse again (layouts with mouse aim) | `delay-gamecontrols-input` |

## Not mapped

- **Win+T** (cycle the taskbar items), **Win+B** (focus the tray): the DelayOS taskbar has no keyboard focus mode yet.
- **Win+K** (Cast), **Win+Ctrl+Enter** (Narrator): DelayOS has no cast or screen reader feature.
- **Win+W** (Widgets): no widget board; the key does nothing (it used to open Task View).

## Changes for existing users

The keys moved once at the first login after the update (`/etc/xdg/plasma-workspace/env/delay-windowkeys.sh`,
marker `win11keys=1` in `~/.config/delayosrc`; the command bar by the Plasma update script
`delayos-win11-keys.js`). Only keys still at the old default were changed:

| Old | New |
|---|---|
| Meta+Space: command bar | Win+S (Win+Space switches the input language) |
| Meta+W: Task View (besides Meta+Tab) | off |
| F11: KWin full screen | off (apps handle F11 themselves) |
| Ctrl+F1 … Ctrl+F4: go to desktop 1–4 | off (Ctrl+F4 closes a tab or document in apps) |
| Meta+Q: KDE activities | search |
| Meta+T: KWin tile editor | Win+Z |
| Meta+Print: Spectacle window shot | save a full screenshot |
| Meta+Esc: KDE System Monitor | closes the magnifier |
