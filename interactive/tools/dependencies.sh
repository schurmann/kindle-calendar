#!/bin/sh
set -eu
mkdir -p build/deps
fetch() {
    name=$1 url=$2 hash=$3
    shift 3
    archive="build/deps/$name.archive"
    if [ ! -f "$archive" ]; then
        curl --fail --location --retry 2 -o "$archive.tmp" "$url"
        mv "$archive.tmp" "$archive"
    fi
    printf '%s  %s\n' "$hash" "$archive" | sha256sum -c
    mkdir -p "build/deps/$name"
    tar -xf "$archive" --strip-components=1 -C "build/deps/$name" "$@"
}
case "${1:-common}" in
common)
    fetch lvgl https://codeload.github.com/lvgl/lvgl/tar.gz/refs/tags/v9.3.0 \
        4933becfd3603b29158a5d04138139582836ef2bc17beb6c39dccda9cb0d32e7 \
        --wildcards '*/src/*' '*/lvgl.h' '*/lv_version.h' '*/LICENCE.txt' '*/scripts/gen_json/*'
    fetch quickjs https://bellard.org/quickjs/quickjs-2025-09-13-2.tar.xz \
        996c6b5018fc955ad4d06426d0e9cb713685a00c825aa5c0418bd53f7df8b0b4
    touch build/deps/ready
    ;;
kindle)
    fetch koxtoolchain https://github.com/koreader/koxtoolchain/releases/download/2026.08/kindlepw2.tar.zst \
        84bc8b4143796ba0c9e6306aefc596ca2e2685cf9174a285bb14f36425de8104
    fetch fbink https://github.com/NiLuJe/FBInk/releases/download/v1.25.0/FBInk-v1.25.0.tar.xz \
        d598e99ed20994e08e1bb768512bc55c97cee941ffe6b1ac237aa754690e1ed5 --strip-components=1
    touch build/deps/kindle-ready
    ;;
*) exit 2 ;;
esac
