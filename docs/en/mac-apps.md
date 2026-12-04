# Mac Apps

This document explains what happens when you open a Mac app file (`.dmg`, `.pkg`, `.app`) in DelayOS, and what works and what does not.

## Know this first

**Mac apps do not run as they are on DelayOS.** Stated without exaggeration:

- There is no way to run a macOS app with a GUI (apps that use Cocoa, SwiftUI, or Metal) on Linux. Windows programs have Wine/Proton, but Mac apps have no compatibility layer of that caliber.
- [Darling](https://www.darlinghq.org/) runs only **some command-line programs** for macOS. Apps with a GUI almost never work, and the project itself says it is experimental.
- Running macOS itself in a virtual machine is permitted by the Apple software license agreement **only on Apple hardware**. So DelayOS neither includes a macOS virtual machine nor installs one automatically.

So DelayOS's "Mac apps" feature does not pretend to run Mac apps. It works out what kind of app a file is and tells you **the best way to use that app on this PC right now**.

## How to use it

1. **Double-click the file.** Opening a `.dmg` or `.pkg` file brings up the "Mac Apps" window (Korean: "Mac 앱"). An extracted `.app` folder or a `.zip` can be opened from the terminal with `delay-macapps path`.
2. The window shows the app name, version, and icon, and lists the options in the order below.

| Order | Situation | What the window shows |
|---|---|---|
| 1 | A Linux version of the same app exists | An "Install ○○ for Linux" button. It installs the same way as the DelayOS Store (Flathub or the DelayOS repository, Korean included). If already installed, "Open" |
| 2 | DelayOS already has the same feature | Terminal, window snapping, command bar, extracting archives, etc. Nothing extra to install |
| 3 | The vendor distributes a Linux version directly | Open the official download page |
| 4 | There is no Linux version but there are apps to use instead | A list of alternative apps with install buttons (e.g. Photoshop → GIMP, Krita) |
| 5 | A Windows version exists | Open the vendor's official page. Double-clicking the downloaded `.exe` runs it in the Windows app engine (Wine/Proton) (e.g. KakaoTalk) |
| 6 | A web version exists | "Open web version" (e.g. Figma, Notion) |
| 7 | A command-line Mac program | A Darling install/run button (experimental, see below) |
| 8 | None of the above | A notice that it is macOS-only and cannot be run, and a Store search button |

3. For an app not in the list, it looks in the Store (Flathub and the repository) for an app with **the same name**. Only when the name is exactly the same does it show it as a "Linux version", along with a notice that it might be a different app. If there are only similar names, it shows them separately as "Apps with a similar name".

## Finding the apps you used on Mac

**DelayOS Store › Mac Apps** (or Settings › App support › Mac Apps › "Find the apps you used on Mac", command `delay-store --mac`) has a lookup table for 116 commonly used Mac apps (Korean UI: Store › Mac 앱, 설정 › 앱 지원 › Mac 앱 › "Mac에서 쓰던 앱 찾기"). You can search by name and install with one click. The categories are Browsers, Messengers and Meetings, Development, Music and Video, Photos and Design, Documents and Productivity, Security and Files, Remote and Virtualization, System Tools, and Games.

A few examples:

| Mac app | On DelayOS |
|---|---|
| Chrome, Firefox, VS Code, Discord, Slack, Zoom, Spotify, Telegram, Obsidian, 1Password, Bitwarden, Postman, Unity Hub, Blender, OBS, VLC, Steam | Install the Linux version of the same app |
| iTerm2 / Terminal | DelayOS Terminal |
| Rectangle / Magnet | Built-in window snapping (drag to an edge, Meta+arrow keys) |
| Alfred / Raycast | Command bar (Meta+Space) |
| Docker Desktop | Docker Engine (runs without a virtual machine on Linux) |
| Photoshop / Illustrator / Lightroom | GIMP·Krita / Inkscape / darktable (Adobe apps do not work in the Windows app engine either) |
| Final Cut Pro / Logic Pro | Kdenlive·DaVinci Resolve / Ardour·REAPER |
| Word / Excel / PowerPoint, Pages / Numbers / Keynote | Office for the web·iCloud, or LibreOffice·ONLYOFFICE |
| Figma, Notion, ChatGPT, Claude | Web version |
| KakaoTalk, LINE, Battle.net | Run the Windows version in the Windows app engine |
| Xcode | No replacement (iOS/macOS builds require a Mac) |
| League of Legends, VALORANT | Not possible on DelayOS (kernel anti-cheat). If this PC has Windows, Store › Windows Games |

## Darling (command-line programs, experimental)

- It is not installed by default. Pressing "Install Darling (experimental)" in the window opens a terminal and installs `darling-bin` from the AUR (`yay -S darling-bin`). The download is large, and it is not a package that DelayOS verifies or maintains.
- If installed, "Run with Darling" passes the file to `darling shell …` in a terminal. Inside Darling, Linux files appear under `/Volumes/SystemRoot/…`.
- Apps with a GUI do not run even with Darling. This button appears only for files that look like command-line tools (Mach-O executables, `.dmg`/`.pkg` that contain no app).

## How files are read (safely)

- Everything is **read-only** and needs no administrator rights. It does not mount disk images and does not run the Mac programs inside.
- `.dmg`: `7z` (the 7zip package) reads the list of HFS+/APFS volumes in the image, and extracts only the first `.app`'s `Contents/Info.plist` and icon (`.icns`).
- `.pkg`: it is an xar archive, so `bsdtar` (libarchive) reads only `Distribution`/`PackageInfo`.
- `.app` folders and `.zip`: `Info.plist` is read directly.
- For icons, the PNG chunk inside the `.icns` is extracted and kept in `~/.cache/delayos/macapps/`. Apps that only have old-style (RLE) icons show a generic icon.
- If the inside cannot be read, such as an encrypted image, it judges by the file name alone and shows that fact in the window.

## Limitations

- It is not a feature for running Mac apps. For Mac-only apps (Xcode, Final Cut Pro, Logic Pro, Sketch, etc.), there is no way other than using a replacement app.
- Data inside the app (project files, settings) is not migrated. For apps that sync via an account, just log in to the Linux version.
- A Windows-version notice means "it may run in the Windows app engine", not a guarantee. Games with kernel anti-cheat and Adobe apps do not work.
- The lookup table is a human-maintained list (`/usr/share/delayos/apps/macapps/macapps.json`). Apps not in the list depend on name search, so they may not be found or, rarely, a different app with only the same name may be shown.
- Items installed from the AUR (JetBrains Toolbox, Cursor, Darling) are installed with `yay` in a terminal and are not one-click installs from the Store.
- The "Mac app window (a frame with traffic-light buttons)" in spec §10.4 was not built, because there is no Mac app that can be run.

## For developers

| Item | Location |
|---|---|
| Executable | `/usr/bin/delay-macapps FILE` (`--json FILE` prints only the analysis result) |
| Code | `/usr/share/delayos/apps/macapps/` (`macback.py`, `macapps.json`, `qml/main.qml`) |
| Store page | `/usr/share/delayos/apps/store/qml/MacPage.qml` (`delay-store --mac`) |
| Desktop file | `/usr/share/applications/org.delayos.MacApps.desktop` (NoDisplay, MIME handler) |
| MIME | `application/x-apple-diskimage`, `application/vnd.apple.installer+xml` (`*.pkg`, `/usr/share/mime/packages/delayos-macapps.xml`), `application/x-xar`, `application/x-mach-binary` |
| Icon | `delayos-macapps` (does not use the Apple logo) |

Lookup table entry format:

```json
{ "name": "Adobe Photoshop", "cat": "사진 및 디자인",
  "ids": ["com.adobe.Photoshop"],            // CFBundleIdentifier, a trailing * means prefix match
  "names": ["photoshop"],                    // other names used when matching by file name
  "linux": [{ "source": "flathub|repo|aur", "pkg": "…" }],   // the Linux version of the same app
  "builtin": { "label": "버튼 글자", "argv": ["…"] },          // built-in DelayOS feature (label = button text)
  "link": "the vendor's Linux download page",
  "alt": [{ "source": "flathub", "pkg": "org.gimp.GIMP", "name": "GIMP" }],
  "win": "the vendor's Windows download page", "web": "web version URL",
  "note": "description to show in the window" }
```

(The `cat` value "사진 및 디자인" is the Korean category name "Photos and Design", and "버튼 글자" means "button text".)

Include only Flathub IDs and package names that actually exist (when adding, verify with `https://flathub.org/api/v2/appstream/<id>` and a repository search).
