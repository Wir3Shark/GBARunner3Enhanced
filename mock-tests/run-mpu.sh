#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
src="$(cd -- "$1" && pwd)/code/core/arm9/source"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
cp "$src/MemoryProtectionConfiguration.cpp" "$temp/"
g++ -std=c++17 -Wall -Wextra -Werror -I"$here" -I"$src" \
    "$here/mpu-test.cpp" "$temp/MemoryProtectionConfiguration.cpp" -o "$temp/test"
"$temp/test"
