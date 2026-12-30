#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
core="$(cd -- "$1/code/core" && pwd)"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -I"$here/audio" \
    -I"$core/common" -I"$core/arm9/source" -I"$core/arm7/source/Sound" \
    "$here/audio/checkpoint-test.c" "$core/arm9/source/Peripherals/CaptureAudio.c" \
    "$core/arm7/source/Sound/GbaSound7.c" "$core/arm7/source/Sound/GbaTimer.c" \
    -o "$temp/audio"
"$temp/audio"
