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

Requirements: CMake 4.1 or newer and a C++23 compiler. `gettext` (`msgfmt`)
is optional for compiling UI translations. Both Linux and Windows build
against the pinned wxWidgets 3.3.4 submodule in `src/lib/wxWidgets`.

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

Windows builds against the same pinned `src/lib/wxWidgets` (3.3.4) static
submodule as Linux (`git submodule update --init --recursive`), using
`_wfopen` for Unicode archive paths and static MSVC runtime (`/MT` / `/MTd`).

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
- INPX variants with `FOLDER`, non-numeric LIBID, 7z archives, or non-FB2
  books are not supported.
- Windows build and high-DPI appearance are not verified yet.

## License

MIT; see `LICENSE.md`.
