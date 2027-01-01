# MOSdesk

MOSdesk is a user-space desktop environment for [Minimal-OS](https://github.com/fsminecrafter/Minimal-OS). It renders the desktop as layered ARGB8888 surfaces, tracks dirty regions for efficient redraws, and exposes reusable text-rendering libraries for other Minimal-OS programs.

The project is split into a desktop implementation, the Minimal-OS SDK toolchain, and the underlying OS sources used to build and package the system.


<video src="https://github.com/fsminecrafter/MOSdesk/raw/main/mosdesk_demo.mp4" controls muted width="100%">
  <a href="mosdesk_demo.mp4">Watch the MOSdesk demo (mosdesk_demo.mp4)</a>
</video>

https://github.com/user-attachments/assets/f69558d4-2eb4-4ade-a4f1-567f23482287

## Features

- Composites desktop layers and window surfaces with dirty-rectangle updates
- Keeps desktop shortcut positions across restarts, with optional grid snapping
- Shows only Home and System on the desktop by itself; everything else comes from the user's Desktop folder. "Add to desktop" (right-click an app in the launcher or anything in Files) puts a `.lnk` shortcut there
- Files can copy or move an item into any folder through a "Copy to... / Move to..." folder picker
- Files has Back/Forward history, a Places sidebar, a clickable path, sortable Name / Kind / Size / Modified columns, type-to-filter, hidden files (Ctrl+H), cut/copy/paste and full keyboard control (arrows, Enter, F2, Delete, Ctrl+T terminal here, Ctrl+E open in Code); source files open in Code ([screenshot](docs/screenshots/files.png))
- Held keys repeat in every window (mosWM sends the repeats; `SYSCALL_WINDOW_KEY_IS_REPEAT` tells them apart), and AltGr types the layout's third characters (`{ [ ] } \ @` on Nordic keyboards) in the terminal, Code and easyui text fields
- Windows that open bigger than the screen are shrunk to fit
- Alt+Tab (Shift reverses) switches between windows, the one used last first; Alt+F4 closes one; the Windows key opens the menu. Typing in the open menu searches all programs, also the command-line ones it does not list; arrows and Enter open one
- The panel has room for every window: buttons shrink to icons, then the rest go behind a "+N" button. Programs that set no window icon get the one in their `.run` file
- All built-in apps share one look: a toolbar, a start page that says what the app opens and lists files it finds, file dialogs, the theme's colours and smooth text
- Code writes, builds and corrects a program in one window: **Ctrl+Shift+N** makes a project (window app, C, C++ or Java), **F5** builds and runs it, and what it prints appears in the panel below, where you also type its input. Compiler errors are underlined in the text with their message, and F8 goes to the next one. **Ctrl+Shift+F** searches all files, **F12** (or Ctrl+click) goes to a definition and Alt+Left back. The arrow next to Run has the other choices ([screenshot](docs/screenshots/code.png))
- One clipboard for text: easyui text fields, Edit, Code, the Terminal and Mxplorer's address bar copy to and paste from it; copying something in Files also puts its path there. In the Terminal, drag over text to select it: Ctrl+C then copies (without a selection it still cancels), Ctrl+V pastes one line and never runs it
- Open programs that nobody uses cost next to no processor time: they sleep until something happens
- Settings > Display: resolution, refresh rate, scale (100 % or 200 %; automatic from 1800 lines up) and, with several screens, which one is the main screen and where each one stands. A new resolution counts at once in QEMU and with the NVIDIA display driver (`root gpu nvidia display`), with 15 seconds to keep it; on other PCs from the next start
- Several screens: windows move and maximise per screen, and each one has its own scale
- The terminal shows what a program prints while it runs, and Ctrl+C cancels it. `&` at the end of a command (`clock &`) only starts it. Closing the terminal window ends the program running in it
- What you type while a program runs in the Terminal goes to that program when you press Enter; Ctrl+D ends its input. `gcc`, `g++`, `msdk`, `javac` and `java` work there: `msdk new myapp`, then `msdk --run myapp`
- Message, warning, error and crash pop-ups (`mos_dialog`): programs show them with the SDK's `popup.h`, and `popup <message|warning|error|crash> "Title" text` does in the terminal
- When a program crashes, a pop-up says what went wrong and offers to open it again
- The terminal scrolls with the wheel, a draggable scrollbar, PgUp/PgDn and Shift+Up/Down, and keeps a scrolled-back view in place while output arrives
- Offers a "2000s Aero" window style next to the modern one (Settings > Appearance > Window style): blurred, accent-tinted glass frames and panel, Windows 7 style caption buttons and a start orb; easyui apps follow it
- Animates windows opening (Fade in, Blocks, Matrix) and closing (Fade out, Katana, Matrix), chosen in Settings > Animations along with the speed; a Preview button plays them. Minimizing shrinks windows into the panel, menus slide in, and hover highlights, switches and buttons fade and slide (Interface animations can be turned off)
- easyui apps follow the window style and color theme: the Modern look is tinted by the theme, and under Liquid Glass apps are dark frosted glass with mosWM's blurred glass showing behind them
- Includes six coordinated color themes and eight photo wallpapers selectable in Settings > Appearance, with fill, crop, stretch, and rotation controls
- Renders smooth, anti-aliased OpenType/TrueType text (Inter, bundled) through the reusable `ttrend` / `ttrend_outline` libraries, with the bitmap font as a fallback
- Produces SDK `.slib` bundles that can be consumed by other freestanding programs
- Packages the desktop as a Minimal-OS deliver package (`.mpkg`) for installation

## Repository layout

- `mosdesk/` — MOSdesk Settings client, reusable file-type icon library, preview, and packaging metadata
- `mosdesk/apps/` — built-in apps shipped with MOSdesk (see [Built-in apps](#built-in-apps))
- `mosWM/` — the MOSdesk desktop, compositor, cursor, and protected application window API
- `Minimal-OS-SDK/` — toolchain and build utilities for freestanding C/C++ programs and `.slib` bundles
- `Minimal-OS/` — Minimal-OS source tree used by the SDK and runtime
- `msdk` — convenience wrapper for invoking the SDK toolchain

## Prerequisites

Before building MOSdesk, initialize the SDK and OS submodules and install the required toolchain:

```sh
git submodule update --init --recursive
cd Minimal-OS-SDK
./install-toolchain.sh
./install.sh
```

Then reload your shell or source your profile so `MSDK`/`msdk` are available on `PATH`.

For more details about the SDK, see [Minimal-OS-SDK/README.md](Minimal-OS-SDK/README.md).

## Build MOSdesk

From the repository root:

```sh
./mosdesk/build.sh
```

The build creates the MOSdesk Settings window client, exported text-rendering
libraries, the built-in apps, and the required mosWM desktop shell. It
produces `mosdesk/dist/mosdesk.mpkg` and `mosWM/dist/mosWM.mpkg`.

## Built-in apps

Apps in `mosdesk/apps/` are built and delivered with MOSdesk. Each one is
installed into `0:/programs` with a `mos_` prefix:

| Source | Built as | What it is |
| --- | --- | --- |
| `mosdesk/apps/archives.c` | `0:/programs/mos_archives.run` | Archives: looks into zip, tar, tar.gz and gz files, unpacks them, and makes zip files ("Compress to ZIP" in the menu of a file or folder) |
| `mosdesk/apps/calc.c` | `0:/programs/mos_calc.run` | Calculator (easyui): whole calculations like `1+3+5/4` with the usual order of operations; make the window bigger for scientific keys (trig, logs, powers, roots, factorials) |
| `mosdesk/apps/clock.c` | `0:/programs/mos_clock.run` | Clock with the date, and a stopwatch |
| `mosdesk/apps/code/` | `0:/programs/mos_code.run` | Code editor (easyui), a small VS Code: tabs, folder sidebar, syntax colours (C/C++, Java, Python, shell, Lua, JavaScript/JSON, Markdown, Makefile), find/replace, auto-indent, undo. F5 builds and runs C and C++ with the compiler in `0:/gcc`, and Java with the one in `0:/java` (Minimal-OS built with `JAVA=1`), the output is in a panel and errors are shown in the text; run as `mos_code.run [file-or-folder ...]`; uses the bundled JetBrains Mono font ([screenshot](docs/screenshots/code.png)) |
| `mosdesk/apps/cube.c` | `0:/programs/mos_cube.run` | 3D cube with FarcadeGL: built-in lighting or an FGSL shader (L / S keys) |
| `mosdesk/apps/edit.c` | `0:/programs/mos_edit.run` | Text editor with file dialogs, find and replace, undo; asks before it drops your changes |
| `mosdesk/apps/golf.c` | `0:/programs/mos_golf.run` | Mini golf |
| `mosdesk/apps/installer.c` | `0:/programs/mos_installer.run` | Installs Minimal-OS on a disk (easyui) |
| `mosdesk/apps/paint.c` | `0:/programs/mos_paint.run` | Paint: brushes, colours, fill, undo; opens PNG, JPEG, GIF, BMP and IMG, saves PNG, BMP and IMG |
| `mosdesk/apps/photos.c` | `0:/programs/mos_photos.run` | Photos: shows PNG, JPEG, GIF, BMP and IMG pictures and the others in their folder |
| `mosdesk/apps/snake.c` | `0:/programs/mos_snake.run` | Snake (arrow keys, Space starts and pauses), keeps the best score |

To add an app, drop `<name>.c` (or a `<name>/` folder with a `main.c`) into
`mosdesk/apps/` and run `./mosdesk/build.sh`. For each app the build runs the
same thing you would by hand:

```sh
./Minimal-OS-SDK/build.sh --output mos_edit.run mosdesk/apps/edit.c
# or, with the SDK on PATH:
msdk --output mos_edit.run mosdesk/apps/edit.c
```

The desktop and Start menu list them without the prefix (`mos_edit.run` shows
as "Edit"). Apps can include `../settings.h` to find the user's folders.

`mos_edit` (MOS Edit) is a text editor built on the SDK's `easyui`. Double
clicking a text file (`.txt`, `.md`, `.c`, `.h`, `.log`, `.cfg`, ...) on the
desktop or in Files opens it there, and new documents are saved to the
user's `Documents` folder by default.

## Users and folders

On first launch MOSdesk asks for a username (letters, digits, `-` and `_`,
up to 31 characters). Everything that belongs to the user goes in their home
folder, which is created together with its standard folders:

```text
0:/users/<username>/
    Documents/
    Pictures/
    Desktop/      anything in here is shown on the desktop
```

Home on the desktop, in Files and in the Start menu opens
`0:/users/<username>`. The home and its three folders cannot be renamed or
deleted from the shell, and missing folders are recreated at startup.
Desktops set up before usernames existed ask for one once, after sign-in.

## Icons

MOSdesk ships a 16-icon, 64x64 pixel-art set (folder, drive, document, PDF,
image, audio, video, code, archive, settings, network, pointer, home,
computer, appearance, mouse). The art is defined in
`mosdesk/tools/icons/icons.py` and compiled into `mosWM/file_icon_data.h`
(palette + run-length encoded, ~20 KB). `moswm_draw_file_icon_sized()` draws any
size; 64 is pixel-perfect and other sizes are area-averaged.

```sh
python3 mosdesk/tools/icons/generate_icons.py   # regenerates the header, the
                                                # SVG sprite and icons/pixel/*.png
```

## Wallpapers

The packaged QOI versions arebounded to 1600 pixels on their longest edge
for desktop rendering. To generate more, install Pillow and run:

```sh
python3 -m pip install Pillow
python3 mosWM/tools/generate_wallpapers.py
```

In MOSdesk, open Settings > Appearance (or right-click the desktop and choose
Change wallpaper) and click a theme or photo to apply it. The same page has
the accent colours and the fill, crop, stretch, and rotate controls; it
scrolls with the mouse wheel or its scrollbar. The converter also writes the
small previews that page shows.

## Cursor showcase

```sh
./mosdesk/tools/host_preview/cursors.sh [outdir]
```

Builds the real mosWM cursor loader on the host and writes
`posy_cursor_states.png` (all 14 states), `posy_cursor_in_context.png`
(real compositor frames), `posy_cursor_animated.gif` (busy / working) and
`posy_cursor_source_128.png` (the 128 px source art). Needs gcc and Pillow.

## Scripted desktop session (images + mp4/gif)

```sh
./mosdesk/tools/host_preview/anim.sh [outdir]
```

Drives the real mosWM compositor and Settings client with scripted keyboard and
mouse input and writes PNG stills plus `mosdesk_demo.mp4` and `.gif` (ffmpeg
needed for the video). The repo-root `mosdesk_demo.mp4` is this script's output.
The session covers:

1. First run: choose a username, set a password, land on the desktop
2. Start menu with the System entries and the six built-in apps
3. Files: Home, Documents and Pictures, then opening a photo as the wallpaper
4. Desktop right-click menu, Change wallpaper
5. Settings: Minimal-OS theme, photo wallpapers, photo fit, pointer fill, Debug page
6. Window drag, maximize, restore and close
7. A restart: wrong then right password at sign-in, with the settings kept

The host build lists the built-in apps but cannot run them (they need the
Minimal-OS SDK), so they appear with the generic app icon and are not launched.
The host stubs use a stand-in password hash for the same reason, and the
taskbar clock is a fixed host stub. To update the video, run the script and copy
`mosdesk_demo.mp4` from the output folder to the repo root.

## Preview MOSdesk

To view the desktop layout in a browser without building or booting Minimal-OS:

```sh
./mosdesk/preview.sh
```

Open `/mosdesk/preview.html` on port 8000 in the Codespaces Ports panel. This
browser preview recreates the desktop appearance; it does not run the
Minimal-OS executable.

## Build mosWM

`mosWM` is the desktop shell and window manager. Build its desktop package with:

```sh
./mosWM/build.sh
```

This produces `mosWM/dist/mosWM.run` and the installable
`mosWM/dist/mosWM.mpkg`. Installing the package places its executable, default
cursor, and `mosWM.service` module definition in the OS. The service starts the
desktop after the boot disk is mounted. MOSdesk Settings is opened from the
Start menu and saves desktop preferences for future sessions. Its default
pointer is the Posy cursor pack; the previous single-pointer cursor is
available as Classic. Attribution is included in the package.

On the first MOSdesk launch, mosWM creates `0:/users/` and shows a one-time
setup: it asks for a username (creating `0:/users/<username>` with
`Documents`, `Pictures` and `Desktop`), then whether to enable password
sign-in. Choosing no enables automatic
sign-in; choosing yes sets the desktop password. Password sign-in is a
MOSdesk desktop gate, not an OS-level account or filesystem security boundary.
Settings includes Appearance (accent and wallpaper), Display, Mouse, Cursor, Login,
Desktop, and Debug pages. Debug switches on an FPS meter and a per-stage
frame profiler that mosWM draws in the top-right corner of the screen.

The standalone manager can also be started manually from the Minimal-OS
terminal:

```text
run 0:/programs/mosWM/mosWM.run
```

The OS service manager starts the registered desktop as a supervised user
process. If the program or service definition is absent, service discovery
skips it and the built-in terminal remains available. Applications can use the
SDK's [`window.h`](Minimal-OS-SDK/include/window.h)
API to create and manage their own windows. Kernel-enforced ownership prevents
unrelated applications from accessing window state, input events, or frame
buffers. See [mosWM/README.md](mosWM/README.md) for the API and behavior.

## Build artifacts

After a successful build, the following files are produced in `mosdesk/dist/`:

- `mosdesk.run` — the desktop executable
- `ttrend_raster.slib` — raster text renderer library bundle
- `ttrend_outline.slib` — OpenType/TrueType (CFF and glyf) anti-aliased text renderer bundle
- `mosdesk.mpkg` — deliver package for Minimal-OS installation; it installs
  at `0:/`, with MOSdesk in `programs/mosdesk/` and the built-in apps in
  `programs/`
- `mosdesk/` — unpacked package directory used to assemble the final package

MOSdesk links the two text renderers into its programs; the `.slib` files are for other programs, which load them with the SDK's [`slib.h`](https://github.com/fsminecrafter/Minimal-OS-SDK/blob/main/docs/libraries.md).

## Smooth text

`ttrend_outline` parses `.otf`/`.ttf` fonts in memory and rasterises glyphs with
exact-area coverage in integer fixed point (no floating point, no libm, no
malloc while drawing), 1/4-pixel glyph positioning and a small coverage cache.
`ttrend_font_load_path()` now accepts outline fonts too; `ttrend_font_is_vector()`
tells which kind was loaded. mosWM and MOSdesk Settings load `Inter-Regular.otf`
and `Inter-Medium.otf` (Latin subsets, SIL OFL 1.1, see `Inter-LICENSE.txt`) and
fall back to the bitmap font if the files are missing. Not implemented: hinting,
kerning/GPOS, CID-keyed CFF and variable fonts.

Host tests (no SDK needed):

```sh
cc -I mosdesk/libraries/ttrend_outline/include \
   mosdesk/libraries/ttrend_outline/tests/outline_render_test.c \
   mosdesk/libraries/ttrend_outline/src/ttrend_outline.c -o /tmp/outline_test
/tmp/outline_test mosdesk/fonts/Inter-Regular.otf /tmp/preview.ppm
```

## Notes

MOSdesk is designed to run as a user-space component within Minimal-OS rather than as a traditional desktop environment on a host OS. The build process expects the Minimal-OS SDK and supporting OS infrastructure to be present in the repository checkout.
