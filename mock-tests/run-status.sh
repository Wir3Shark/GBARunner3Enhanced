#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$(cd -- "$1" && pwd)"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
cp "$work/code/core/arm7/source/IpcServices/"{SystemIpcService.cpp,SystemIpcService.h} "$temp/"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Wno-int-to-pointer-cast -I"$temp" -I"$here/arm7" -I"$work/code/core/arm7/source" -I"$work/code/core/common" \
    "$here/arm7/status-test.cpp" "$temp/SystemIpcService.cpp" -o "$temp/status"
"$temp/status"
