#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
image=devkitpro/devkitarm:20241104
engine="${CONTAINER_ENGINE:-docker}"
if ! command -v "$engine" >/dev/null 2>&1; then
    echo "Container engine not available: $engine. Install Docker or set CONTAINER_ENGINE=podman." >&2
    exit 1
fi
if command -v gcc >/dev/null 2>&1 && command -v g++ >/dev/null 2>&1; then
    bash "$root/test-host.sh"
else
    echo "Host tests not run (native GCC/G++ missing); install them to run test-host.sh." >&2
fi
# No host path bind mounts: docker cp also works when Hermes uses a
# separate container engine/daemon that cannot see the agent filesystem.
# The source contains no prebuilt NDS; build in an entirely new container.
cid=""
work="$(mktemp -d)"
cleanup() {
    if [[ -n "$cid" ]]; then "$engine" rm -f "$cid" >/dev/null 2>&1 || true; fi
    rm -rf -- "$work"
}
trap cleanup EXIT
cid="$("$engine" create --workdir /src "$image" bash -c '
    set -euo pipefail
    make -C /src/code -j1
    elf=/src/code/core/arm9/arm9.elf
    bin=/src/code/core/arm9/arm9.bin
    tool=/opt/devkitpro/devkitARM/bin/arm-none-eabi
    {
        echo "ARM9 core sections:"
        "${tool}-size" -A "$elf"
        echo "Core boot image bytes:"
        wc -c "$bin"
        echo "ARM9 memory boundary symbols:"
        "${tool}-nm" -n "$elf" | grep -E " (__heap_start|__heap_end|__bss_start|__bss_end|__ewram_start|__ewram_end|__ewram_lma|__ewram_bss_start|__ewram_bss_end|__itcm_start|__itcm_end|__dtcm_start|__dtcm_end)$"
    } | tee /tmp/arm9-layout.txt
')"
"$engine" cp "$root/code" "$cid:/src/code"
"$engine" start -a "$cid"
exit_code="$("$engine" inspect --format '{{.State.ExitCode}}' "$cid")"
if [[ "$exit_code" != 0 ]]; then
    echo "Container build failed: exit $exit_code" >&2
    exit 1
fi
binary="$work/GBARunner3-v0.17.0-smooth-fit-qa1.nds"
"$engine" cp "$cid:/src/code/bootstrap/GBARunner3.nds" "$binary"
test -s "$binary"
mkdir -p "$root/out"
"$engine" cp "$cid:/tmp/arm9-layout.txt" "$root/out/arm9-layout.txt"
cp "$binary" "$root/out/GBARunner3-v0.17.0-smooth-fit-qa1.nds"
sha256sum "$root/out/GBARunner3-v0.17.0-smooth-fit-qa1.nds"
echo "Built: $root/out/GBARunner3-v0.17.0-smooth-fit-qa1.nds"
