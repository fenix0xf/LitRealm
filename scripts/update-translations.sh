#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

pot="assets/i18n/litrealm.pot"

case "${1:-help}" in
pot)
    shopt -s nullglob
    sources=(src/main.cpp src/ui/*.cpp src/ui/gen/*.cpp)
    mkdir -p "$(dirname "$pot")"
    xgettext \
        --language=C++ \
        --from-code=UTF-8 \
        --keyword=_ \
        --add-comments=TRANSLATORS \
        --package-name=LitRealm \
        --package-version=0.1 \
        --output="$pot" \
        "${sources[@]}"
    sed -i 's/charset=CHARSET/charset=UTF-8/' "$pot"
    ;;
merge)
    for po in assets/i18n/*/LC_MESSAGES/*.po; do
        [ -e "$po" ] || continue
        msgmerge --update "$po" "$pot"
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
