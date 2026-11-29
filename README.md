# LitRealm

A fast desktop browser for local INPX libraries. The alpha
opens an INPX collection, indexes all books, supports incremental full-text
search over metadata, shows a detailed book card with an embedded cover, and
exports the selected FB2 book to a configured folder.

The GUI is built with wxWidgets and generated from `src/ui/LitRealm.fbp` with
wxFormBuilder 4.2.1.

## Features

- Asynchronous INPX loading with progress; the UI stays responsive.
- Sorted full catalog in a virtual list (all books, no per-row widgets).
- Search as you type:
  - all words must match (AND), order does not matter;
  - accent-insensitive: `ё/е`, `й/и`, `Brontë/Bronte` are folded;
  - punctuation is a separator: em dashes, commas, hyphens, initials;
  - all matches are available in the virtual list.
- Filters: Active only, All, Deleted only (the last two require
  `Show deleted books`).
- Detailed card with authors, title, series, genres, date, language, rating,
  keywords, file, source archive, size, LIBID, deleted flag, collection.
- Cover extracted directly from the selected FB2 and shown asynchronously.
- Save extracted book with `File -> Save book` (`Ctrl+S`), the toolbar, the
  card button, or a double-click.
- Configurable file name template, e.g.
  `{author}-{title}-{libid}` plus the real extension; defaults are safe and
  the template editor shows all variables and a live preview.
- Settings persist the library path, output folder, language,
  deleted-book visibility, and window geometry.
- Standard wxWidgets gettext catalogs; English source strings, `.pot` and a
  translation build script are included.

## Build

Requirements: CMake 4.1 or newer and a C++23 compiler. `gettext` (`msgfmt`)
is optional for compiling UI translations; wxFormBuilder 4.2.1 is needed
only to change the `.fbp` UI files.

### Linux (Arch)

Install Git, Ninja, GTK 3 (`gtk3` on Arch), and the compiler toolchain.
LitRealm builds the pinned wxWidgets 3.3.4 submodule in `src/lib/wxWidgets`
as static wxGTK libraries.
The first build in each build directory also compiles wxWidgets; subsequent
builds reuse it. No system wxWidgets package is required, but GTK and other
system libraries are still linked dynamically. Install `wayland-protocols`
to enable wxGTK's Wayland session-management and toplevel-drag extensions.

```sh
git submodule update --init --recursive
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/LitRealm
```

Debug:

```sh
cmake -S . -B cmake-build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug -j
```

### Windows (MSVC)

Windows is not verified yet. The code uses `_wfopen` for Unicode archive
paths and a wxWidgets `html` component; build with a static wxWidgets 3.2.9
as described in `CMakeLists.txt`.

## Run

Open a library from `File -> Open...`, or pass its path as the first command
line argument:

```sh
./build/LitRealm /path/to/library.inpx
```

The INPX directory must contain the matching `.zip` archives. The last opened
library is restored on the next start. Use `Settings` to set the output
folder and the save file name template.

### Search behavior

A query is split into Unicode letter/digit tokens. Tokens shorter than three
code points (initials, `—`, `С.`) are ignored; at least one usable token is
required. All usable tokens must be present in the normalized metadata text.
Two-letter tokens such as the genre code `sf` are intentionally not searchable
in this alpha.

### Save behavior

The default template is `{author}-{title}-{libid}`; the real extension
(`.fb2` or `.fb2.zip`) is appended automatically. Available variables are
listed in the settings dialog with a preview. Existing files are overwritten,
so re-saving a book is idempotent.

## Tests

```sh
cmake --build build --target litrealm_tests -j
./build/litrealm_tests
ctest --test-dir build --output-on-failure
```

The real-INPX tests read a collection named by `LITREALM_TEST_INPX` and are
reported as skipped when it is unset or missing:

```sh
LITREALM_TEST_INPX=~/books/library/library.inpx ./build/litrealm_tests
```

They verify the full load, exact
search consistency, diacritic/punctuation search regressions, cover extraction
(UTF-8 and windows-1251), export from a large archive, and streamed ZIP access.

## UI regeneration

```sh
cd src/ui
wxformbuilder -g LitRealm.fbp -l C++
```

Generated files under `src/ui/gen/` are committed. `MainFrame`,
`SettingsDialog`, `BookListCtrl`, and the services are hand-written derived
code.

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
- No built-in FB2 reader, annotations, reviews, author/series/genre trees,
  groups, network catalogs, or metadata editing.
- Covers are extracted on selection without a persistent cache.
- Search is substring-based, not morphological stemming.
- Exact diacritic search is not available; the search index is folded.
- INPX variants with `FOLDER`, non-numeric LIBID, 7z archives, or non-FB2
  books are not supported.
- Windows build and high-DPI appearance are not verified yet.

## License

MIT; see `LICENSE.md`.
