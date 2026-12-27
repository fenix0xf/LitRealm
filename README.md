# LitRealm

A fast desktop browser and converter for local INPX book libraries.
LitRealm opens an INPX collection, indexes all books, supports fast
full-text and field-operator search, shows a book inspector with an
embedded cover and annotation, and exports books natively in Original,
FB2.ZIP, EPUB 2, EPUB 3, KEPUB, KEPUB 3, TXT, or Markdown formats.

The GUI is built in C++23 with the pinned wxWidgets 3.3.4 submodule.

## Features

- Asynchronous INPX loading with progress, binary index caching, and
  drag-and-drop `.inpx` support; the UI stays responsive.
- Sorted full catalog in a virtual list with configurable columns (Author,
  Title, Series, Year, Language, Size, Rating, Format, Genre, Date),
  `Ctrl+A` selection, and localized FB2 genre names.
- Collapsible navigation panel (`Ctrl+B` / `View -> Navigation panel`)
  with Genres tree, Authors, Series, My Library, and Languages & Formats
  facets (`Click`, `Ctrl+Click` to combine, `Shift+Click` to exclude).
- Non-destructive duplicate and edition grouping (`View -> Hide duplicates`)
  with an edition switcher in the book inspector.
- Personal library annotations stored externally in `user_library.json`
  (favorites via `Ctrl+D`, reading statuses, custom shelves, personal
  ratings, and notes) without modifying read-only INPX archives.
- Search as you type with persistent recent and saved searches:
  - all clauses must match by default, with uppercase `OR` branches and
    `-` exclusions;
  - accent-insensitive: `ё/е`, `й/и`, `Brontë/Bronte` are folded;
  - punctuation is a separator: em dashes, commas, hyphens, initials;
  - press `Enter` to match 1–2 character words on word boundaries;
  - structured operators: `author:`, `title:`, `series:`, `genre:`,
    `genre_group:`, `lang:`, `ext:`, `year:`, `rate:`, `size:`, `libid:`,
    `fav:`, `status:`, `shelf:`, `urate:`, `has:note`.
- Filters: Active only, All books, Deleted only (available directly from
  the toolbar segmented control and the `View` menu).
- Book inspector with embedded cover (click for full-size preview),
  annotation, clickable author/series/genre/keyword links, user metadata
  controls, edition switcher, and file details.
- Native export formats (Original, FB2.ZIP, EPUB 2, EPUB 3, KEPUB,
  KEPUB 3, TXT, Markdown) via `File -> Save book` (`Ctrl+S`), `Save as...`,
  `Save to folder...`, the toolbar, the inspector split button, or
  double-click, with cooperative batch cancellation.
- Configurable file name template supporting `/` subdirectories,
  `[...]` conditional blocks, zero-padded `{serno:02}`..`{serno:06}`,
  optional Latin transliteration, conflict policies (`Skip`, `Overwrite`,
  `Auto-rename`), clickable variable chips, and a live preview.
- Configurable open-in-reader format and optional external reader
  executable with custom arguments (`{file}`).
- Built-in LAN OPDS 1.2 server (`File -> OPDS Server...`) with QR code,
  on-the-fly conversion, HTTP Range/ETag/HEAD/Basic Auth support, and
  headless CLI mode (`--headless-opds`).
- Portable mode: create `LitRealm.ini` or an empty `portable` marker next
  to the executable to store configuration, index caches, and
  `user_library.json` locally beside the binary.
- Settings persist the library path, output folder, export format, theme
  (`System default`, `Classic Light`, `Classic Dark`), language,
  double-click action, visible columns, column widths, and window geometry.
- Standard wxWidgets gettext catalogs across 14 UI languages (English plus
  13 shipped translations); `.pot` and a translation build script are
  included.

## Build

Requirements: CMake 4.1 or newer, Ninja, and GCC with C++23 support.
`gettext` (`msgfmt`) is optional for compiling UI translations. Both Linux
and Windows build the pinned wxWidgets 3.3.4 submodule in
`src/lib/wxWidgets` as static libraries with bundled static codecs (`zlib`,
`libpng`, `libjpeg`, `libtiff`, `libwebp`, `pcre2`).

```sh
git submodule update --init --recursive
```

### Linux (GCC)

Install Git, Ninja, GCC, and GTK 3 (`gtk3` on Arch). The first build in
each build directory compiles static wxGTK libraries; subsequent builds
reuse them. `LitRealm` links `wxWidgets`, bundled codecs, `libgcc`, and
`libstdc++` statically, leaving dynamic dependencies only on standard
Linux/GTK 3 system libraries. Install `wayland-protocols` to enable
wxGTK's Wayland session-management and toplevel-drag extensions.

```sh
cmake --preset linux-release
cmake --build --preset linux-release -j
./cmake-build-linux-release/LitRealm
```

Debug:

```sh
cmake --preset linux-debug
cmake --build --preset linux-debug -j
```

### Windows (MinGW-w64 cross-compilation & Wine)

Windows builds are cross-compiled from Linux using MinGW-w64 GCC
(`mingw-w64-gcc` on Arch, `mingw64-gcc-c++` and `mingw64-winpthreads-static`
on Fedora, or `g++-mingw-w64-x86-64-posix` on Debian/Ubuntu) via
[cmake/toolchain-mingw64.cmake](cmake/toolchain-mingw64.cmake).
Install `wine` to run the Windows unit test suite through CTest.

`LitRealm.exe` links `wxWidgets` (wxMSW), bundled codecs, `libgcc`,
`libstdc++`, and `libwinpthread` statically and embeds `winspec/manifest.xml`
and `assets/LitRealm.ico`. The resulting executable imports only standard
Windows OS DLLs and the Windows CRT (UCRT `api-ms-win-crt-*` or `msvcrt.dll`,
depending on the MinGW-w64 toolchain).

```sh
cmake --preset win64-release
cmake --build --preset win64-release -j
```

Debug (or configure manually without presets using
`-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake`):

```sh
cmake --preset win64-debug
cmake --build --preset win64-debug -j
```

### Release Archives

To build both Release presets (`linux-release` and `win64-release`), run their
unit test suites, verify clean version metadata and stripped local source paths,
and package standalone archives ready for GitHub Releases:

```sh
./scripts/build-release.py
```

Requirements: a clean working tree (including submodules), at least one git tag
on `HEAD`, Python 3, `git`, `cmake`, `ninja`, `gettext` (`msgfmt`, required so
all UI translation catalogs are compiled), `7z`, the Linux GCC/GTK 3 and
MinGW-w64 toolchains (`gcc`/`g++`/`windres`), and `ctest` + `wine`/`wine64`
(unless `--skip-tests` is passed). Output files
(`LitRealm-<version>-linux-x86_64.tar.gz`,
`LitRealm-<version>-windows-x86_64.7z`, `SHA256SUMS.txt`, and an Arch Linux
`PKGBUILD` rendered from `packaging/arch/litrealm-bin/PKGBUILD.in`) are written
to the gitignored `cmake-build-releases/<version>/` directory (optional flags:
`--clean`, `--skip-tests`, `-j/--jobs`).

On Arch Linux, install the packaged `litrealm-bin` release directly from that
output directory (reuses the local `.tar.gz` and verifies its SHA-256):

```sh
cd cmake-build-releases/<version>
makepkg -si
```

## Run

Open a library from `File -> Open...`, or pass its path as the first command
line argument:

```sh
./cmake-build-linux-release/LitRealm /path/to/library.inpx
```

The INPX directory must contain the matching `.zip` archives. The last opened
library is restored on the next start. You can also drag and drop a `.inpx`
file onto the main window. Use `Settings` to set the output folder, save
file name template, conflict policy, and external reader.

### Headless OPDS server

LitRealm can serve an INPX library over OPDS 1.2 without starting a GUI or
requiring a display server:

```sh
./cmake-build-linux-release/LitRealm --headless-opds /path/to/library.inpx \
  --opds-host 0.0.0.0 --opds-port 8085 [--opds-user user --opds-pass pass]
```

Connect e-readers to `http://<host>:<port>/opds` (or launch the OPDS server
from `File -> OPDS Server...` in the GUI, which also displays a QR code).
OPDS 1.2 Basic Auth runs over plain HTTP for trusted LAN networks, and
GUI credentials are stored in the local configuration file.

### Search behavior

A query is split into Unicode letter/digit tokens. While typing, plain-text
tokens shorter than three code points (initials, `—`, `С.`) are ignored;
press `Enter` to match 1–2 character words on word boundaries. Clauses are
combined with AND by default, with uppercase `OR` between branches and `-`
to exclude. Structured operators (`genre:`, `genre_group:`, `lang:`,
`size:`, `libid:`, `fav:`, `status:`, `shelf:`, `urate:`, `has:note`, etc.)
work immediately (see `Help -> Search syntax and shortcuts`).

### Save behavior

The default template is `{author}-{title}-{libid}`; the target format
extension (`.fb2`, `.fb2.zip`, `.epub`, `.kepub.epub`, `.txt`, `.md`) is
appended automatically. Templates support `/` subdirectories, `[...]`
optional blocks (omitted when their variables are empty), `{serno:02}`..`{serno:06}`,
and optional Latin transliteration. Existing target files follow the
configured conflict policy (`Skip`, `Overwrite`, or `Auto-rename`).

## Tests

Linux:

```sh
cmake --build --preset linux-debug --target litrealm_tests -j
ctest --preset linux-debug
```

Windows (cross-compiled via MinGW-w64 and executed under Wine):

```sh
cmake --build --preset win64-debug --target litrealm_tests -j
ctest --preset win64-debug
```

Release test presets (`linux-release`, `win64-release`) are also available.
The real-INPX tests read a collection named by `LITREALM_TEST_INPX` and are
reported as skipped when it is unset or missing:

```sh
LITREALM_TEST_INPX=~/books/library/library.inpx ./cmake-build-linux-debug/litrealm_tests
```

They verify the full load, exact
search consistency, diacritic/punctuation search regressions, cover extraction
(UTF-8 and windows-1251), export from a large archive, and streamed ZIP access.

## Translations

Source strings are English and wrapped in `_()`. Catalogs use the standard
layout:

```
assets/i18n/<lang>/LC_MESSAGES/litrealm.mo
```

See `assets/i18n/README.md` and `scripts/update-translations.sh`
(`pot`, `merge`, `build`). The CMake build compiles `.po` files to `.mo` into
the build assets directory when `msgfmt` is available. The language setting
takes effect after a restart.

## Known limitations

- Memory use is about 1.05 GiB for a 710k-book collection.
- No built-in FB2 reader, reviews, or INPX metadata editing.
- Covers are extracted on selection without a persistent disk cache (OPDS
  keeps an in-memory cover/book LRU cache while running).
- Search is substring-based, not morphological stemming.
- Exact diacritic search is not available; the search index is folded.
- INPX variants with unpacked directories in `FOLDER` (only relative `.zip`
  archives are supported), non-numeric LIBID, 7z archives, or non-FB2
  book preview/conversion are not supported.
- Native Windows GUI and high-DPI appearance are not verified yet
  (Windows cross-compilation and unit tests are verified under MinGW-w64
  and Wine).

## License

MIT; see `LICENSE.md`.
