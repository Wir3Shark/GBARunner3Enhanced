#!/usr/bin/env bash
set -euo pipefail
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd -- "$1" && pwd)"
src="$root/code/core/arm9/source"
temp="$(mktemp -d)"
trap 'rm -rf -- "$temp"' EXIT
# Exercise the actual patch functions without compiling unrelated target
# save-file/IPC code. The extracted source must exist in this exact form.
python3 - "$src" "$temp" "$root" <<'PY'
import json, pathlib, sys
src, temp, root=map(pathlib.Path,sys.argv[1:])
s=(src/'Save/Save.cpp').read_text()
start=s.index('#ifdef GBAR3_HICODE_CACHE_MAPPING\n\nstatic u32* searchHiCode')
end=s.index('static void loadSaveClusterMap',start)
(temp/'save-patch-under-test.inc').write_text(s[start:end])
cfg=json.loads((root/'configs/BPEE00.json').read_text())
assert [int(a,16) for a in cfg['runSettings']['jitPatchAddresses']] == [
    0x08000208,0x08000214,0x08000258,0x0800034C,
    0x08000358,0x08000378,0x08000384,0x08000394]
print('PASS: upstream BPEE00 revision-specific JIT patch list')
PY
g++ -std=c++17 -Wall -Wextra -Werror -DGBAR3_HICODE_CACHE_MAPPING \
    -I"$temp" -I"$here" -I"$src" "$here/hicode-save-test.cpp" -o "$temp/test"
"$temp/test"
