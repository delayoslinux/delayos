# DelayOS Brand Guide

Rules for using the DelayOS logo. To see it all at a glance as pictures, open [reports/brand-preview.html](../reports/brand-preview.html).

Every file is produced by `assets-src/gen_brand.py`. The symbol shape is defined in only one place, `assets-src/brand_mark.py`, and the icon theme (`gen_icons.py`) uses that definition too. Do not edit the SVGs by hand; fix the generator and run it again (see "10. Regenerating" at the bottom).

## 1. Components

| Element | Description |
|---|---|
| Symbol | The "wave sphere". A circle divided into three bands by two wavy gaps. It gets darker from top to bottom. |
| Wordmark | `DelayOS`. Lettering drawn by hand from only circles and straight stems (no font file). `Delay` is neutral, `OS` is the accent color. |
| Korean wordmark | `딜레이OS`. Drawn with straight strokes and circles of the same weight. Used in Korean documents and on Korean screens. |
| Lockup | Symbol + wordmark. There is a horizontal form (default) and a vertical form. |

In running text it is always `DelayOS` (no space; D, O, and S are capitals). In Korean script, `딜레이OS`.

## 2. Symbol specification

- A 64×64 grid, circle radius 28 (diameter 56), outer margin 4. This is the same size as the tile grid of the icon set (`docs/en/icon-style.md`).
- The wave gap thickness is 3.4 and the wave height is ±3.2. For use at 16–24px, use `delayos-small.svg`, whose gap is widened to 5.0 (so the gap does not fall below 1px and blur out). The PNGs at 16/22/24 and the 16–24px sizes in the `.ico` are already made that way.
- The logo is never placed on an icon tile. Always use the circle as it is.

### Variants

| File (`/usr/share/delayos/logo/`) | Use |
|---|---|
| `delayos.svg` | The default color logo. Works on both dark and light backgrounds. If unsure, use this one. |
| `delayos-on-dark.svg` | For very dark backgrounds (boot screen, installer, banners). One step brighter. |
| `delayos-on-light.svg` | For white backgrounds (documents, print). One step darker. |
| `delayos-white.svg` | Solid white. On photos, accent-color backgrounds, and low-contrast backgrounds. |
| `delayos-black.svg` | Solid black. Black-and-white print, engraving. |
| `delayos-symbolic.svg` | For panels and trays. Follows the text color (`currentColor`), and each band has a different opacity (55 %, 80 %, 100 %). |
| `delayos-small.svg` | For 16–24px (wide gap). |

## 3. Lockup specification

Units are the symbol grid (64).

| | Horizontal | Vertical |
|---|---|---|
| Wordmark cap height | 25 (0.45 × the circle diameter) | 21 |
| Between symbol and text | 12 (from the edge of the circle) | 10 (from the bottom of the circle to the top line of the text) |
| Alignment | Center of the cap height = center of the circle | Centered |

File names are `delayos[-ko]-{wordmark,lockup-h,lockup-v}-{on-dark,on-light,white,black}.svg`. `on-dark` is for placing on a dark background (white text), and `on-light` is for placing on a light background (dark text).

Do not change the proportions or spacing. If a combination you need does not exist, add it to the generator.

## 4. Clear space

**X = 1/4 of the circle diameter** (14 on the 64 grid).

Keep at least X clear around the logo (whether the symbol alone or a lockup). No other text, image, or edge of a screen or paper may enter that space. When it goes into a fixed slot like an icon (favicon, app icon, panel), the outer margin of 4 already in the SVG is enough.

## 5. Minimum size

| | Screen | Print |
|---|---|---|
| Symbol | 16px (at 24px or less, `delayos-small.svg` or the prepared PNG) | 5mm |
| Horizontal lockup | Height 20px (width about 70px) | Height 7mm |
| Vertical lockup | Height 56px | Height 15mm |
| Wordmark only | Height 14px | Height 4mm |

Below this, use the symbol only.

## 6. Color

A family of blues centered on `Theme.accent` (#4D6BFE). The same table as the icon set.

| Name | HEX | RGB | Use |
|---|---|---|---|
| B100 | `#E4E9FF` | 228, 233, 255 | Light background |
| B200 | `#C5CEFF` | 197, 206, 255 | Top band of the symbol for dark backgrounds |
| B300 | `#A9B8FF` | 169, 184, 255 | Start of the top band, secondary text on dark backgrounds |
| B400 | `#7C93FF` | 124, 147, 255 | End of the top band, `OS` on dark backgrounds |
| B500 | `#6480FF` | 100, 128, 255 | Start of the middle band |
| **B600** | `#4D6BFE` | 77, 107, 254 | **Accent color**, end of the middle band, `OS` on light backgrounds |
| B700 | `#3350D8` | 51, 80, 216 | Start of the bottom band |
| B800 | `#2640B4` | 38, 64, 180 | |
| B900 | `#1F2F94` | 31, 47, 148 | End of the bottom band |
| Ink | `#141A2E` | 20, 26, 46 | `Delay` text on light backgrounds |
| Night | `#0E1224` | 14, 18, 36 | Banner and avatar background |
| White | `#FFFFFF` | 255, 255, 255 | `Delay` text on dark backgrounds |

Every band of the symbol is a linear gradient running from top left to bottom right.

| Variant | Top band | Middle band | Bottom band |
|---|---|---|---|
| Default | `#A9B8FF` → `#7C93FF` | `#6480FF` → `#4D6BFE` | `#3350D8` → `#1F2F94` |
| For dark backgrounds | `#C5CEFF` → `#A9B8FF` | `#7C93FF` → `#5B77FF` | `#4D6BFE` → `#3350D8` |
| For light backgrounds | `#8FA3FF` → `#6480FF` | `#4D6BFE` → `#3F58E8` | `#2640B4` → `#182675` |

### Choosing a background

- Dark background (darker than roughly `#2A2F45`): the `on-dark` lockup; for the symbol, `delayos.svg` or `delayos-on-dark.svg`.
- Light background (lighter than roughly `#C5CEFF`): the `on-light` lockup; for the symbol, `delayos.svg` or `delayos-on-light.svg`.
- Blue backgrounds, mid-brightness backgrounds, and photos: do not use the color logo; use the solid `white` (or `black`) one.

## 7. Don'ts

- Do not stretch or squash it. Keep the aspect ratio.
- Do not rotate, skew, or flip it.
- Do not apply colors other than the specified ones. Do not change the order of the bands (bright on top, dark below).
- Do not add shadows, outlines, glow, or 3D effects.
- Do not blur it or make it translucent (the panel `symbolic` is the exception).
- Do not place the color logo on a low-contrast background or a busy photo.
- Do not re-set the wordmark in a different font. When writing the name in body text, just write `DelayOS` as plain text.
- Do not change the size ratio, spacing, or position between the symbol and the text.
- Do not place the symbol on an icon tile (rounded square) or enclose it in another shape.
- Do not mix it with another product's logo to make a new logo. Do not use the names, logos, or artwork of FlowOS/Velotic anywhere.

## 8. Files

### What goes into the image (the `delayos-branding` package, `/usr/share/delayos/logo/`)

- 7 symbol SVGs, 24 wordmark/lockup SVGs (English/Korean × 3 kinds × 4 colors).
- Symbol PNGs: 16, 22, 24, 32, 48, 64, 96, 128, 256, 512.
- `delayos.ico`: 16, 20, 24, 32, 40, 48, 64, 256.

### What is only in the repository (`docs/assets/`)

| File | Size | Use |
|---|---|---|
| `banner-dark.png`, `banner-light.png` (+ `.svg`) | 1600×400 | The banner at the top of the README. It switches to match the GitHub theme. |
| `social-preview.png` | 1280×640 | GitHub repository Settings › Social preview |
| `github-avatar.png` | 500×500 | GitHub organization/account avatar. The symbol stays fully visible even when cropped to a circle. |
| `logo/delayos-{16…1024}.png` | | All symbol PNGs (including 1024) |
| `logo/delayos[-ko]-lockup-*.png` | Width 1024 / 512 | Lockup PNGs to put straight into documents |
| `favicon/` | | `favicon.ico` (16/32/48), `favicon.svg`, `favicon-16/32/48.png`, `apple-touch-icon.png` (180), `icon-192.png`, `icon-512.png`, `site.webmanifest` |
| `windows/delayos.ico`, `windows/autorun.inf` | | Placed at the top level of a USB/ISO, the drive icon and name show as DelayOS in Windows Explorer. |
| `boot/syslinux-splash.png` | 640×480 | The boot menu background when booting the ISO via BIOS (in place of `syslinux/splash.png`). |

In a web page's `<head>`, include this.

```html
<link rel="icon" href="/favicon.ico" sizes="48x48">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<link rel="apple-touch-icon" href="/apple-touch-icon.png">
<link rel="manifest" href="/site.webmanifest">
```

## 9. Where it is used inside the OS

| Location | File used |
|---|---|
| Boot screen (Plymouth), login splash (ksplash), Windows switch screen | `/usr/share/plymouth/themes/delayos/logo.png` (264px = 2× of 132px, the symbol for dark backgrounds). The three dots below (`dot.png`) are unchanged. |
| Top bar logo, the dock's start button | `logo/delayos.svg` (`org.delayos.shell` `Logo.qml`) |
| Icon themes `delayos-logo`, `delayos`, `distributor-logo`, `start-here`, `start-here-kde`, `start-here-kde-plasma` | Copies of `logo/delayos.svg` |
| Icon themes `delayos-logo-symbolic`, `start-here-symbolic` | Copies of `logo/delayos-symbolic.svg` |
| `LOGO=delayos-logo` in `os-release` | `delayos-logo.svg` in hicolor |
| Installer (Calamares) | Welcome screen and in-progress screen: `delayos-on-dark.svg`. `branding.desc`: `productLogo` = `delayos-on-dark.svg`, `productIcon` = `delayos.svg`, `productWelcome` = `delayos-lockup-h-on-dark.svg` |
| First screen of the Getting Started app, Settings › About | `logo/delayos.svg` |
| `delayfetch` / fastfetch | `/usr/share/delayos/fastfetch/logo.txt` (the symbol converted to half-cell block characters, 34×17 cells, color `$1`–`$3` per band) |
| Tray icon of the Windows integration helper | `$DelayIconB64` inside `agent.ps1` (16/20/24/32px `.ico`) |

The login screen (SDDM), lock screen, recovery environment, and GRUB menu have no logo. The login and lock screens have no logo in the screen design (`docs/en/ui-spec.md`), the recovery environment is a text screen, and GRUB uses a text menu without a theme.

## 10. Regenerating

Run it where PySide6, Pillow, and the Noto Sans CJK KR font are available (a DelayOS live session is enough).

```bash
QT_QPA_PLATFORM=offscreen python3 assets-src/gen_brand.py .          # all brand files + the preview page
python3 assets-src/gen_icons.py profile/airootfs --keep              # icon theme (including logo copies)
```

`gen_brand.py` prints the list and sizes of the files it wrote. If you change the symbol shape, the Plymouth `logo.png`, the terminal logo, the tray icon, and all PNG/ICO files change with it. The banner text (`TAGLINE`) is converted to font outlines, so no font remains in the SVG.

## 8. Corners and motion (shell and apps)

Only one scale of corner radii is used (`rXs`…`rXl` in `DelayUI/Theme.qml`). No other numbers are used.

| Step | px | Used for |
|---|---|---|
| `rXs` | 6 | Checkboxes, badges, tooltips, small chips inside controls |
| `rSm` | 10 | List rows, menu items, hover highlights, small tiles, icon buttons, dock tiles |
| `rMd` | 14 | Cards and settings rows, menus, dropdown lists, notification cards |
| `rLg` | 18 | **Window corners** (KWin `[Round-Corners] Size`, Aurorae frame), dock, Control Center tiles |
| `rXl` | 24 | Popups (Start, command bar, Control Center, calendar, clipboard), dialogs, notification banners, OSD |
| Pill | height / 2 | Buttons, input fields, dropdown buttons, segments, toggles, sliders, chips, window button groups |

The desktop theme SVGs (dock frame, popup blur region, tooltip, icon selection) and the Aurorae frame are also generated with the same numbers
(the `R_XS`… constants in the generator `gen_theme.py`).

Motion changes only opacity, size, and translation (no re-layout). Durations come from `Theme.ms()` (the KDE animation speed: 40 % shorter on the low tier and in Power saver mode,
instant on potato, Gaming, and Minimal), and the target state is already visible on the frame after input. Added this time: the Start menu and Control Center growing out of the bar button, Control Center tiles rising one after another, toggles (fill fade + spring thumb), the selection pill of the mode chips moving, tiles and chips that dip slightly when pressed, the slider value bubble, menu hover (turns on instantly and fades out in 140 ms), the confirmation card, notification list movement, the KWin snap
preview (glass, `rLg`), an app window launched from the dock growing out of its icon (KWin effect `delayos_launchzoom`), and the lock screen also following the KDE speed.

Added in round 2 (2026-12-01), and the tokens: `swapMs` 150 (content that changes in place: search result rows, calendar months, folders, panels),
`slideMs` 140 (selection and keyboard highlight sliding to the next row), `staggerMs` 18 (between rows that appear or disappear one after another). Replacing result rows in Start and the command bar
and the sliding selection, keyboard highlight in menus, clipboard deletion, notification "Clear all" (pushed out one after another), calendar month change,
file manager thumbnail fade and direction-following folder transitions, dropdown open and close, the Store install button → progress pill → Open, lock screen wake-up
(the clock uses a size transform rather than font size). Keyboard focus is a single 2 px accent-color ring (`Theme.focusRing`, radius = control radius + 3) that
moves around to whichever control has focus. For the detailed list and measurements, see Round 2 in `docs/bughunt/area-b.md` and `docs/en/latency.md`.
