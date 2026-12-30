# GBARunner3 Enhanced

An experimental fork of [GBARunner3](https://github.com/Gericom/GBARunner3), maintained by **Wir3Shark**. GBARunner3 is a GBA hypervisor for Nintendo DS-family hardware. This fork focuses on improving the presentation and everyday experience on DSi, while retaining the original core and avoiding game-specific timing hacks.

**Current development version: v0.16.4 (preview).** The source has passed host regression tests. A devkitARM build and physical DSi confirmation of this exact version are still required before calling it a stable release.

## What's included

- Native (240×160), aspect-ratio Fit and experimental Stretch display modes.
- Experimental Anti-Shimmer modes (Off, Focus, Seamless) and optional Coherent Fit for improving movement and HUD stability.
- Centered or top-aligned gameplay with a larger lower bezel; built-in Classic or custom BMP frames.
- Lightweight, touch-first in-game bottom menu: press X to open or close it. Adjust brightness, compatible color profiles and CPU clock while playing.
- Clock and battery status, an Advanced menu for restart-required display and core settings, and persistent menu preferences.
- Existing color presets plus Vivid, a neutral chroma-enhancing profile. Vivid is not currently based on the AGB-001 correction profile.

## Screenshots

Photographs taken on a real Nintendo DSi, showing the in-game menu and experimental display settings.

| Quick menu | Fit with custom bezel | Stretch |
| --- | --- | --- |
| ![Quick menu on DSi](docs/screenshots/quick-menu.webp) | ![Fit and custom bezel on DSi](docs/screenshots/fit-custom-frame.webp) | ![Stretch and scaling options on DSi](docs/screenshots/stretch-mode.webp) |


## Compatibility and known limitations

Hardware testing so far has primarily been on DSi. These are observations from the preceding test builds, not a comprehensive game compatibility list or certification of this exact version.

| Area | Status |
| --- | --- |
| Native display, core gameplay, touch controls, settings persistence and exit/recovery | Working in the tested scenarios on earlier builds; retest v0.16.4 |
| Castlevania | Previous HUD wobble, shimmer and black-background regression no longer observed in user testing |
| Pokémon | Playable; slight unevenness of scrolling backgrounds during movement remains |
| Harry Potter | Playable; occasional visible shimmer and minor audio crackles remain, including in Native mode when the menu is enabled |
| Menu performance | Improved idle path and touch rendering; capture/audio contention still needs hardware investigation |
| X/Y navigation | X toggles the menu. Y is disabled in the normal touch-first path. Button fallback and explicit debug navigation remain available; prior button navigation caused visible lines and audio drops |
| Scaling and bezels | Experimental; compatibility across tile/VRAM and bitmap/FIFO rendering needs broader testing |
| Color | Live switching is tile/VRAM-only; AGB-001 with enhanced chroma and bright whites at gamma 0 is a planned improvement |
| Other hardware / games | More testing needed; not claiming identical behavior across DS, DSi XL, or other models |

Our priority is global performance and compatibility: improvements should not correct one title at the expense of another. Native mode with the menu disabled is the best baseline for reproducing rendering or audio issues.

## Install and try

1. Get a tested `GBARunner3.nds` from the [Releases page](https://github.com/Wir3Shark/GBARunner3Enhanced/releases) when a binary release is available, or build the source below.
2. Back up your existing GBARunner3 binary, settings and saves. Launch the new binary through your usual compatible loader, or replace the GBARunner3 executable that your existing setup points to. The provided binary can be renamed `GBARunner3.nds` for loaders that expect that filename.
3. Keep your existing `/_gba/` setup and any per-game configs. Supply your own BIOS at `/_gba/bios.bin` and your own game files. Game ROMs and BIOS files are not included.
4. To enable the bottom menu and get a native-resolution baseline, merge the following fields into the existing `/_gba/gbarunner3.json` (do not discard unrelated settings):

```json
{
  "displaySettings": {
    "gbaScreen": "top",
    "scalingMode": "native",
    "antiShimmerMode": "focus",
    "enableCoherentFit": false,
    "enableBottomMenu": true,
    "enableBottomMenuTouch": true,
    "enableBottomMenuTouchWake": false,
    "enableBottomMenuButtonNavigation": false,
    "enableBottomMenuStatusExtras": true,
    "gameAlignment": "center",
    "scaledFrame": "none"
  }
}
```

Press **X** in-game to open or close the menu. Use touch to select controls. Brightness, compatible color profiles and CPU clock can change on the go.

Advanced page 1 contains scaling, anti-shimmer, Coherent Fit, alignment and frame. Pages 2 and 3 contain preferences and performance settings. These apply on the next game launch. Resume or confirmed Exit saves settings. The separate `/_gba/gbarunner3-menu.cfg` may override JSON settings; back up or rename only that file to return to JSON defaults.

## Custom bezels

Put the optional frame files in the following paths on your SD card:

```text
/_gba/frames/
├── native-center.bmp
├── native-top.bmp
├── fit-center.bmp
└── fit-top.bmp
```

All four files should be 256×192 pixels, bottom-up, uncompressed 8-bit indexed BMPs, with a 256-entry palette. Only the lower band is drawn. The correct file is automatically chosen based on the active scaling and alignment.

Select **Advanced → Alignment → Top or Center** and **Frame → Custom**, then relaunch the game. Classic is the built-in fallback if a custom BMP is missing or malformed. Native Top leaves a 30-pixel lower band; Fit Top leaves 20 pixels (21 for Coherent Fit). Stretch fills the display, and legacy menu-enabled Seamless Fit does not draw a bezel. See [display details](docs/ENHANCED-DISPLAY.md).

## Build from source

Clone with the original libtwl submodule:

```sh
git clone --recurse-submodules https://github.com/Wir3Shark/GBARunner3Enhanced.git
cd GBARunner3Enhanced
bash test-host.sh
bash build.sh
```

The host tests use GCC/G++ and Python 3. The build helper uses Docker with `devkitpro/devkitarm:20241104` (or set `CONTAINER_ENGINE=podman`). Successful target compilation produces `out/GBARunner3-v0.16.4.nds` and an ARM9 memory layout report. Alternatively, use a compatible devkitARM installation and `make -C code -j1`; the result is `code/bootstrap/GBARunner3.nds`.

See [changelog](CHANGELOG.md) for this preview's changes and [release packaging](docs/RELEASING.md) for distribution instructions. Host tests model geometry, input, settings and timing paths but do not replace physical hardware testing.

## Report an issue

Open an [issue](https://github.com/Wir3Shark/GBARunner3Enhanced/issues) with your hardware model, build version, title and region, scale, Anti-Shimmer mode, frame and menu settings, and whether the issue occurs when the menu is disabled, enabled but closed, or open. Include reproducible steps and comparison videos if possible. Do not attach ROMs, BIOS files or personal saves.

## Credits

- **Gericom and contributors** — original [GBARunner3](https://github.com/Gericom/GBARunner3), its architecture, and libtwl.
- **Wir3Shark** — Enhanced fork and hardware testing.
- **[u/lukewarmpork](https://www.reddit.com/r/SBCGaming/comments/1oci7c0/made_a_holographic_game_boy_advanced_logo_good/)** — original holographic logo artwork used in the optional frame pack, shared by its creator under CC0. The underlying Game Boy Advance logo belongs to Nintendo.
- hunterk and Pokefan531 — original color profile values, credited in the inherited color-correction source.

The upstream Git history and libtwl submodule are preserved. Existing copyright and license notices remain with their respective code. This is an independent experimental fork, not an official upstream release.
