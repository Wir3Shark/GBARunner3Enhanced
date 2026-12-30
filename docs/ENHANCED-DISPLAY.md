# Enhanced GBARunner3 v0.16.4 — Live Menu QA

Enhanced GBARunner3 by Wir3Shark. Original GBARunner3 by Gericom and contributors.
Source-only QA release, based on v0.16.3; no game-specific timing changes.

## Quick menu
- X opens/closes the bottom menu; touch selects options. X/Y navigation remains
  only in the existing explicit debug override or when touch is unavailable.
- Brightness, color profile (tile/VRAM path only), and CPU clock are live controls.
  Clock and battery status retain their previous behavior.
- Advanced opens restart-required settings. Credits are at the bottom of the
  main page, above Exit and Resume.
- Alignment, frame, scaling, Anti-Shimmer and Coherent Fit apply on next game
  launch, not while a capture is active. Resume or confirmed Exit saves choices.

Advanced has three pages:
1. SCALING - EXPERIMENTAL: Native/Fit/Stretch, Anti-Shimmer, Coherent Fit,
   Alignment (Center/Top), Frame (None/Classic/Custom).
2. PREFERENCES: touch, touch wake, clock/battery, BIOS intro.
3. PERFORMANCE: JIT and four cache options.

Diagnostics, capture guard, completed-frame sampling and ARM9 priority
overrides are not exposed. The old diagnostic JSON fields still work; stale
saved diagnostic overrides are ignored. RESET clears visible Advanced flag
overrides, not layout choices.

The existing Vivid color profile remains unchanged in this release: it is
a neutral RGB chroma boost, not an enhanced AGB-001 profile.

## Config excerpt
Keep the existing other settings. Example (displaySettings fields):
```json
{
  "gbaScreen": "top",
  "scalingMode": "fit",
  "antiShimmerMode": "focus",
  "enableCoherentFit": false,
  "enableBottomMenu": true,
  "enableBottomMenuTouch": true,
  "enableBottomMenuTouchWake": false,
  "enableBottomMenuButtonNavigation": false,
  "gameAlignment": "top",
  "scaledFrame": "classic"
}
```
Defaults CENTER/NONE preserve v0.16.2. The 1024-byte two-slot menu config
can override JSON choices. New layout fields inherit JSON until selected.
To restore JSON, back up or rename only /_gba/gbarunner3-menu.cfg, not saves.

## Layout and frame art
Native is 240x160 at x=8; TOP puts it at y=2, leaving 30 rows below.
Fit Off/Focus is 170 rows high; TOP leaves 20 rows below. Optional
Coherent Fit is 169 high; TOP leaves 21. Center keeps the old position.
Stretch fills the screen, so alignment and frame do not change it.
The legacy menu-enabled Seamless Fit uses both affine backgrounds for
blending; it supports alignment but does not draw a frame.

CLASSIC is a black lower bezel with simple original block lettering.
CUSTOM reads these full-screen 256x192, bottom-up, uncompressed, indexed
8-bit BMPs with a 256-entry palette:
- /_gba/frames/native-top.bmp
- /_gba/frames/native-center.bmp
- /_gba/frames/fit-top.bmp
- /_gba/frames/fit-center.bmp

Only the lower band is used; top and side margins remain black. Missing or
malformed art falls back to Classic. Frame changes need a relaunch.

## Design and provenance
GBARunner2's original frame support (commit 0c697a9661dc77dc2d83ff169c6d43145125c407;
gbaBoot.vram.cpp) loads a preconverted palette, tilemap and tiles at boot,
then draws BG0 behind a native BG3 game viewport. Its H/I mapping cannot be
ported directly: GBARunner3 stores its BIOS and ROM-block cache table there.
The new frame keeps the same static-hardware principle without those banks.
Native uses BG2 in C's unused tail. Zero-copy Fit stores identical RGB555
art in the unused tail of C and D, using BG2 on C and four non-affine
bitmap OBJs on D. Window 1 confines them to lower scanlines; the last column
is black. No frame copies, extra runtime IRQ callbacks, extra per-frame
VRAM mapping changes or menu-side image decoding. Reserved frame sprites
are first in OAM and are outside the gameplay scanlines. Frame off keeps
the existing renderer and capture swap schedule. The hardware fetch timing,
bitmap sprites and clipping still require DSi QA.

## Build
Run `bash test-host.sh` for host-side tests. Build the .nds via
`bash build.sh` using Docker (devkitpro/devkitarm:20241104); output in out/.
The build also reports ARM9 section sizes. No prebuilt .nds included.
37 host test groups passed for this snapshot (see [host test results](HOST-TEST-RESULTS.txt)).
Host tests are not a substitute for a devkitARM build or running on a DSi.
See the [project README](../README.md) for installation and compatibility information.
