#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

pot="assets/i18n/litrealm.pot"

case "${1:-help}" in
pot)
    shopt -s nullglob
    sources=(src/main.cpp src/books_cover.cpp src/ui/*.cpp src/ui/*.hpp
             src/books_common.hpp src/books_export.cpp
             src/catalog_facets.cpp src/catalog_facets.hpp
             src/user_library.cpp src/user_library.hpp
             src/opds/*.cpp src/opds/*.hpp
             src/inpx/book_source.hpp src/inpx/inpx_loader.hpp src/inpx/zip_reader.hpp)
    app_version="$(tr '\n' ' ' < CMakeLists.txt | sed -n 's/.*project([[:space:]]*LitRealm[^)]*VERSION[[:space:]]\+\([0-9][0-9.]*\).*/\1/p')"
    if [ -z "$app_version" ]; then
        echo "error: failed to read LitRealm VERSION from CMakeLists.txt" >&2
        exit 1
    fi
    package_version="${app_version%%.*}.x"
    mkdir -p "$(dirname "$pot")"
    xgettext \
        --language=C++ \
        --from-code=UTF-8 \
        --keyword=_ \
        --keyword=wxPLURAL:1,2 \
        --keyword=wxGETTEXT_IN_CONTEXT:1c,2 \
        --keyword=wxTRANSLATE \
        --add-comments=TRANSLATORS \
        --package-name=LitRealm \
        --package-version="$package_version" \
        --output="$pot" \
        "${sources[@]}"
    sed -i 's/charset=CHARSET/charset=UTF-8/' "$pot"
    ;;
merge)
    for po in assets/i18n/*/LC_MESSAGES/*.po; do
        [ -e "$po" ] || continue
        msgmerge --backup=none --update "$po" "$pot"
    done
    ;;
build)
    for po in assets/i18n/*/LC_MESSAGES/*.po; do
        [ -e "$po" ] || continue
        msgfmt -o "${po%.po}.mo" "$po"
    done
    ;;
*)
    echo "usage: $0 {pot|merge|build}" >&2
    exit 2
    ;;
esac
