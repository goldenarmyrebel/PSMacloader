#!/usr/bin/env bash
# Read-only MediaTek host fixtures, separate from Intel WPA/firmware tests.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f -- "$tmp/fixture"; rmdir -- "$tmp"' EXIT
for fixture in test_mediatek test_startup test_usb_event test_usb_startup; do
    "${CXX:-clang++}" -std=c++17 -Wall -Wextra -Werror -g \
        -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie \
        "$fixture.cpp" -o "$tmp/fixture"
    "$tmp/fixture"
    printf '%s passed\n' "$fixture"
done
