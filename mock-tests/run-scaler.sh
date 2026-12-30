#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$(cd -- "$1" && pwd)"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
src="$work/code/core/arm9/source"
cp "$src/Application/GbaDisplayConfigurationService.cpp" "$temp/"
cp "$src/Application/GbaScaledFrame.cpp" "$temp/"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I"$here" -I"$src" -I"$src/Application" -I"$work/code/core/common" \
    "$here/scaler-test.cpp" "$temp/GbaDisplayConfigurationService.cpp" "$temp/GbaScaledFrame.cpp" -o "$temp/test"
"$temp/test"
