#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
src="$(cd -- "$1" && pwd)/code/core/arm9/source"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
cp "$src/MemoryProtectionConfiguration.cpp" "$temp/"
for mode in legacy hicode; do
    flags=()
    if [[ "$mode" == hicode ]]; then flags+=(-DGBAR3_HICODE_CACHE_MAPPING); fi
    g++ -std=c++17 -Wall -Wextra -Werror "${flags[@]}" -I"$here" -I"$src" \
        "$here/mpu-test.cpp" "$temp/MemoryProtectionConfiguration.cpp" -o "$temp/test"
    "$temp/test"
done
