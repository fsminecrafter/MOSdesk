# Mxplorer

Mxplorer is the native web browser for Minimal-OS. It draws its own UI and
pages (it is not built on EasyUI) and has its own HTML parser, CSS engine,
layout engine and JavaScript interpreter.

## Features

- **Browser:** tabs (reorder by dragging, Ctrl+T/Ctrl+W/Ctrl+Tab), history
  (Alt+Left/Right), address bar with search, "Not secure"/lock indicator,
  link previews, page scrollbar, loading progress, error pages.
- **Look:** Material Symbols icons by Google, light and dark themes (toolbar
  button or Settings > Appearance; dark mode also darkens the window title
  bar and lets sites use their `prefers-color-scheme: dark` style). The accent
  colour follows MOSdesk Settings.
- **HTML:** HTML5-style tree building (implicit tags, raw text elements,
  character references), forms (text inputs, checkboxes, radios, selects,
  textareas, buttons, GET submission), links and in-page anchors, lists,
  tables, `<details>`, `<pre>`, presentational attributes. Pages up to 2 MiB.
- **CSS:** `<style>` and external stylesheets, full selectors (combinators,
  attributes, `:nth-child`, `:not`, `:is`, ...), specificity and
  `!important`, `@media`/`@supports`/`@layer`, custom properties, `calc()`,
  `min()`/`max()`/`clamp()`, all colour syntaxes including `light-dark()`,
  box model, borders and radii, flexbox, grid, absolute/fixed/relative
  positioning, floats (approximate), overflow clipping, opacity, text styles.
- **JavaScript:** a tree-walking ES2024-level interpreter: classes (private
  fields and `#x in obj`), closures, destructuring, spread, template literals,
  optional chaining, real generators and async/await (coroutines on their own
  small stacks, so `yield` and `await` suspend), async generators and
  `for await`, Promises, Proxy, RegExp (lookbehind, named groups, `\p{...}`),
  JSON, Date, Map/Set (hashed), Symbol, ES modules with import maps and
  `import()`, a small en-US `Intl`, and the newer built-ins (`toSorted`,
  `Object.groupBy`, Set methods, `Promise.withResolvers`, `structuredClone`,
  ...). Browser APIs: DOM, events (capture/bubble, inline handlers), custom
  elements, MutationObserver, timers, `requestAnimationFrame`, `fetch`,
  `XMLHttpRequest`, `localStorage`, cookies, `location`, `history`,
  observers, `DOMParser`, constructable stylesheets, `CSS.supports`,
  `document.currentScript`. Scripts run on their own 1 MiB stack with a
  time limit. Their heap is garbage collected (`js_gc.c`, conservative
  mark-and-sweep); it grows as needed and stops while less than 96 MiB of
  memory is free. `prelude/*.js` holds the parts written in JavaScript;
  `tools/gen_prelude.py` embeds them into `js_dom.c`.
- **Pictures and videos:** Minimal-OS `.img` pictures in `<img>` (sized
  from the file, scaled smoothly, transparency kept) and `.vid` videos in
  `<video>` (`src` or `<source>`, `controls`, `autoplay`, `loop`, `muted`,
  `poster`) with their sound. Opening a `.img` or `.vid` address shows it on
  its own page. Scripts can use `play()`, `pause()`, `currentTime`,
  `duration`, `paused`, `ended`, `muted` and `naturalWidth`/`naturalHeight`.
  Downloads may be up to 32 MiB; local videos are read from disk as they
  play. Other picture formats (PNG, JPEG, ...) still show a placeholder.
- **Local files:** type a Minimal-OS path such as
  `0:/users/me/Videos/clip.vid` (shown as `file:///0:/...`), or start the
  browser with one: `run Mxplorer 0:/users/me/page.html`. Local pages can
  use local pictures, videos, stylesheets and scripts; pages from the
  network cannot read local files.
- **Developer tools (F12, Ctrl+Shift+I, Ctrl+Shift+J):** Console with a
  JavaScript prompt, filters and history; Elements with a live DOM tree,
  element picker, box model, computed style and matched rules (`$0` in the
  console); Network with status, type, size, timing and a waterfall; Sources
  with line numbers and highlighting; Performance timings and memory.

Settings live in `0:/data/mxplorer-settings.txt` and
`0:/data/mxplorer-homepage.txt`. HTTPS sites must prove who they are: the kernel checks the
certificate (trusted issuer, host name, dates) and the server's signature. If
that fails, a page says why and nothing is loaded. "Unsafe HTTPS" in the
privacy settings skips these checks until Mxplorer closes, for tests only;
pages loaded that way are not cached. Revoked certificates are not noticed.

Not supported yet: WebP/SVG pictures, `<audio>`, canvas, web fonts, WebSockets, POST
requests (forms are sent as GET). Switching tabs reloads
the page from its cache, so script state is not kept.

## Modules

- `main.c` - window, tabs, navigation, settings, input
- `ui.c` - browser chrome, settings and error pages, theme palettes
- `devtools.c` - developer tools panel
- `html.c` - page loading, layout, painting, hit testing, forms
- `media.c` - `.img` pictures and `.vid` videos (decoding, scaling,
  playback, controls)
- `dom.c` - DOM tree and HTML parser
- `css.c` - stylesheet parser, selector matching, cascade
- `js.c`, `js_runtime.c`, `js_dom.c`, `js_typed.c` - JavaScript language,
  built-ins and browser objects; `js_gc.c` - the garbage collector
- `http.c` - HTTP/1.x with redirects (HTTPS through the kernel TLS client)
- `text.c`, `gfx.c` - text and anti-aliased drawing; `icons_data.c` is
  generated by `tools/gen_icons.py` from Material Symbols Rounded
- `devlog.c` - console and network logs
- `Resources/` - start page, Inter, Inter Bold and Roboto Mono fonts, licences

`examples/Mxplorer-Studio.c` is the old 0.2 single-file snapshot and does not
include the new engine.

## Build

From the MOSdesk directory:

```sh
./Minimal-OS-SDK/build.sh --output Mxplorer.run Mxplorer
```

Install the `Resources` directory at `0:/programs/Mxplorer/Resources` next to
the browser (the Minimal-OS Makefile does this).

## Host tests (from the Mxplorer directory)

```sh
SDK=../../Minimal-OS-SDK/include
gcc -std=gnu11 -DMX_HOST -I include -idirafter $SDK tests/html_test.c html.c \
  media.c css.c dom.c util.c text.c gfx.c icons_data.c devlog.c tests/host/js_stub.c \
  -o /tmp/html-test -lm && /tmp/html-test
```

`tests/host/build.sh [js]` builds a renderer that draws any URL or file to a
PPM image, `tests/host/jsrun.c` runs a script and prints its console, and
`tests/host/ui_preview.c` renders every browser UI state in both themes.
