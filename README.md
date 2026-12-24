# LitRealm

A fast desktop browser and converter for local INPX book libraries.
LitRealm opens an INPX collection, indexes all books, supports fast
full-text and field-operator search, shows a book inspector with an
embedded cover and annotation, and exports books natively in Original,
FB2.ZIP, EPUB 2, EPUB 3, KEPUB, KEPUB 3, TXT, or Markdown formats.

The GUI is built in C++23 with the pinned wxWidgets 3.3.4 submodule.

## Features

- Asynchronous INPX loading with progress; the UI stays responsive.
- Sorted full catalog in a virtual list (all books, no per-row widgets).
- Search as you type:
  - all words must match (AND), order does not matter;
  - accent-insensitive: `ё/е`, `й/и`, `Brontë/Bronte` are folded;
  - punctuation is a separator: em dashes, commas, hyphens, initials;
  - all matches are available in the virtual list.
- Filters: Active only, All books, Deleted only (available directly from
  the toolbar segmented control and the `View` menu).
- Book inspector with embedded cover (click for full-size preview),
  annotation, clickable author/series/genre/keyword links, and file details.
- Native export formats (Original, FB2.ZIP, EPUB 2, EPUB 3, KEPUB,
  KEPUB 3, TXT, Markdown) via `File -> Save book` (`Ctrl+S`), `Save as...`,
  the toolbar, the inspector split button, or double-click.
- Configurable file name template, e.g.
  `{author}-{title}-{libid}` plus the target format extension, with
  clickable variable chips and a live preview.
- Settings persist the library path, output folder, export format, theme
  (`System default`, `Classic Light`, `Classic Dark`), language,
  double-click action, column widths, and window geometry.
- Standard wxWidgets gettext catalogs; English source strings, `.pot` and a
  translation build script are included.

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
`LitRealm-<version>-windows-x86_64.7z`, and `SHA256SUMS.txt`) are written to
the gitignored `cmake-build-releases/<version>/` directory (optional flags:
`--clean`, `--skip-tests`, `-j/--jobs`).

## Run

Open a library from `File -> Open...`, or pass its path as the first command
line argument:

```sh
./cmake-build-linux-release/LitRealm /path/to/library.inpx
```

The INPX directory must contain the matching `.zip` archives. The last opened
library is restored on the next start. Use `Settings` to set the output
folder and the save file name template.

### Search behavior

A query is split into Unicode letter/digit tokens. Plain-text tokens shorter than
three code points (initials, `—`, `С.`) are ignored; at least one usable token or
field filter is required. All clauses must match the normalized metadata text.
Short codes are searchable via structured operators such as `genre:sf` or `lang:ru`
(see `Help -> Search syntax and shortcuts`).

### Save behavior

The default template is `{author}-{title}-{libid}`; the target format
extension (`.fb2`, `.fb2.zip`, `.epub`, `.kepub.epub`, `.txt`, `.md`) is
appended automatically. Available variables are shown as clickable chips
in the settings dialog with a live preview. Existing target files are
skipped instead of overwritten.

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
- No built-in FB2 reader, reviews, author/series/genre trees,
  groups, network catalogs, or metadata editing.
- Covers are extracted on selection without a persistent cache.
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
