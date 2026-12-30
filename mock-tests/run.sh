#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
work="$(cd -- "$1" && pwd)"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
src="$work/code/core/arm9/source"
cp "$src/Application/"{GbaBottomMenu,GlobalMenuSettings}.cpp "$temp/"
cp "$src/GbaColorCorrection/"{ColorLut,ColorProfiles,GammaLut}.cpp "$temp/"
cp "$src/Peripherals/Graphics/RegDispCnt.c" "$temp/"
gcc -std=gnu2x -O2 -Wall -Wextra -Werror -Wno-int-to-pointer-cast -Wno-unused-parameter \
    -I"$here" -I"$src" -c "$temp/RegDispCnt.c" -o "$temp/regs.o"
g++ -DGBAR3_TEST -std=c++20 -O2 -Wall -Wextra -Werror -Wno-deprecated-copy -Wno-unused-parameter -I"$here" -I"$src" -I"$src/Application" -I"$src/GbaColorCorrection" \
    -I"$work/code/core/common" "$here/test.cpp" "$temp/GbaBottomMenu.cpp" "$temp/GlobalMenuSettings.cpp" "$here/persistence-io.cpp" "$temp/ColorLut.cpp" "$temp/ColorProfiles.cpp" "$temp/GammaLut.cpp" "$temp/regs.o" -o "$temp/test"
"$temp/test" buttons
"$temp/test" touch
"$temp/test" touch button-debug
"$temp/test" touch pending-save
"$temp/test" touch no-extras
"$temp/test" touch wake
"$temp/test" buttons wake
"$temp/test" buttons legacy-priority
"$temp/test" touch fifo-exit
"$temp/test" touch advanced
"$temp/test" buttons advanced

g++ -DGBAR3_TEST -std=c++20 -O2 -Wall -Wextra -Werror -I"$here" -I"$src" -I"$src/Application"     "$here/persistence-test.cpp" "$here/persistence-io.cpp" "$temp/GlobalMenuSettings.cpp" -o "$temp/persist"
"$temp/persist"
