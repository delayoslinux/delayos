# Delay Cursor

The mouse pointers of DelayOS: original artwork made for DelayOS (the "dart" arrow with the V-cut tail,
the extruded blue rim, the two-triangle resize pointer). No third-party cursor art is used.

License: GPL-3.0-or-later, like the rest of this repository (see `LICENSE` at the top of the repository).

- `*.svg`: one file per pointer shape. 32x32 design grid, 4 units of room around it for the glow;
  the hotspot is written in each file. A group with `id="spin"` turns in the animated pointers.
- `aliases.txt`: the other cursor names and the shape each one shows.
- `tools/make-delay-cursor.sh` builds the Xcursor theme (`/usr/share/icons/Delay-Cursor`) from them at
  24, 32, 48, 64 and 96 px; `build.sh` runs it for every ISO.
