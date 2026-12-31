#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$root"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror \
    -I"$work/code/core/arm9/source" -I"$work/code/core/common" \
    "$root/menu-test.cpp" -o "$temp/menu-test"
"$temp/menu-test"
g++ -std=c++17 -O2 -Wall -Wextra -Werror \
    -I"$work/code/core/arm9/source" "$root/phase-test.cpp" -o "$temp/phase-test"
"$temp/phase-test"
for suite in run run-scaler run-mpu run-status run-audio run-hicode; do
    bash "$root/mock-tests/$suite.sh" "$work"
done
if command -v python3 >/dev/null 2>&1; then
    python3 "$root/mock-tests/irq-route-test.py" "$work"
else
    echo "IRQ route model not run (python3 unavailable)."
fi
