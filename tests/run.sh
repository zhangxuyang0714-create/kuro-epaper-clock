#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
dest=$(mktemp -d)
trap 'rm -rf "$dest"' EXIT
inc=(-Imain)
for dir in components/*; do inc+=("-I$dir"); done
common=(gcc -std=c99 -O2 -Wall -Wextra -Werror "${inc[@]}" components/*/*.c)
"${common[@]}" tests/test_kuro_all.c -lm -o "$dest/unit"
"$dest/unit"
"${common[@]}" tests/test_kuro_app_e2e.c main/kuro_app.c -lm -o "$dest/app"
"$dest/app"
