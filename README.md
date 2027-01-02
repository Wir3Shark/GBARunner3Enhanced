# GBARunner3 Enhanced

An experimental fork of [GBARunner3](https://github.com/Gericom/GBARunner3), maintained by **Wir3Shark**. GBARunner3 is a GBA hypervisor for Nintendo DS-family hardware. This fork focuses on improving the presentation and everyday experience on DSi, while retaining the original core and avoiding game-specific timing hacks.

**Current development baseline: v0.17.0-hicode-qa1 (experimental preview).** Upstream HiCode execution and save patching have been integrated. Host regression tests and the devkitARM build passed, and initial physical DSi testing showed improved compatibility and menu audio stability. The v0.16.4 release remains available as a rollback point. See [hardware QA results](docs/V017-HICODE-QA.md). [Download the tested QA build](https://github.com/Wir3Shark/GBARunner3Enhanced/actions/runs/52975769735/artifacts/18333154696) from its [GitHub Actions run](https://github.com/Wir3Shark/GBARunner3Enhanced/actions/runs/52975769735) (GitHub sign-in may be required; this is not a stable release).

## Caution

This is experimental homebrew, provided as-is and without guarantees. Use it at your own risk and back up your saves and settings before use. Stop using it if your console behaves abnormally or overheats. The maintainer is not responsible for lost data, crashes, or damage to your console, including hardware failure.

## What's included

- Native (240×160), aspect-ratio Fit and experimental Stretch display modes.
- Experimental Anti-Shimmer modes (Off, Focus, Seamless, Smooth) and optional Coherent Fit for improving movement and HUD stability.
- Centered or top-aligned gameplay with a larger lower bezel; built-in Classic or custom BMP frames.
- Lightweight, touch-first in-game bottom menu: press X to open or close it. Adjust brightness, compatible color profiles and CPU clock while playing.
- Clock and battery status, an Advanced menu for restart-required display and core settings, and persistent menu preferences.
- Existing color presets plus neutral Vivid and experimental AGB Vivid, a brighter, chroma-enhanced AGB-001 profile.
- Upstream HiCode ROM execution, JIT and save-patching improvements, including the upstream Pokémon Emerald fix.

## Screenshots

Photographs taken on a real Nintendo DSi, showing the in-game menu and experimental display settings.

| Quick menu | Fit with custom bezel | Stretch |
| --- | --- | --- |
| ![Quick menu on DSi](docs/screenshots/quick-menu.webp) | ![Fit and custom bezel on DSi](docs/screenshots/fit-custom-frame.webp) | ![Stretch and scaling options on DSi](docs/screenshots/stretch-mode.webp) |


## Compatibility improvements (v0.17.0 HiCode QA1)

Initial developer testing on a DSi:

- Pokémon Emerald: now boots to the title screen instead of a white screen after the BIOS intro.
- Pokémon FireRed: the previously freezing Marowak reveal in Pokémon Tower now progresses to the battle dialogue in the tested encounter.
- Harry Potter: noticeably reduced audio issues; the previously observed sound drops when opening the menu were no longer noticed in this test.
- Existing menu and bezel features continue to work in the tested scenarios.

These are observations from the tested build, not a comprehensive compatibility certification. Fire Emblem 6, modified ROMs, save/reload across titles and broader hardware coverage still need individually documented results.

## Known limitations

| Area | Limitation |
| --- | --- |
| Pokémon | Slight motion jitter during background scrolling. |
| Harry Potter | Fit motion jitter remains; menu-open audio drops were not observed in initial HiCode QA, but audio stability requires broader testing. |
| Display scaling | Fit scrolling is still less smooth than Native. Fit, Stretch and anti-shimmer modes remain experimental; behavior may vary by game. |
| In-game menu | May affect performance in some titles. |
| Color profiles | Live switching is not supported in all rendering modes. |
| Compatibility | Primarily tested on DSi; other hardware and games require further testing. |

For troubleshooting, compare with Native mode and the menu disabled.

## Install and try

1. Get the [tested v0.17.0 HiCode QA ZIP](https://github.com/Wir3Shark/GBARunner3Enhanced/actions/runs/52975769735/artifacts/18333154696), use the previous preview from the [Releases page](https://github.com/Wir3Shark/GBARunner3Enhanced/releases), or build the source below.
2. Back up your existing GBARunner3 binary, settings and saves. Launch the new binary through your usual compatible loader, or replace the GBARunner3 executable that your existing setup points to. The provided binary can be renamed `GBARunner3.nds` for loaders that expect that filename.
3. Keep your existing `/_gba/` setup. For HiCode QA, merge the included `_gba/configs/` files into the SD card's `/_gba/configs/` directory after backing up existing files; do not overwrite unrelated per-game configurations. Supply your own BIOS at `/_gba/bios.bin` and your own game files. Game ROMs and BIOS files are not included.
4. To enable the bottom menu and get a native-resolution baseline, merge the following fields into the existing `/_gba/gbarunner3.json` (do not discard unrelated settings):

```json
{
  "displaySettings": {
    "gbaScreen": "top",
    "gbaDisplayGamma": 0,
    "scalingMode": "native",
    "antiShimmerMode": "focus",
    "enableCoherentFit": false,
    "smoothFitStrength": 2,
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

Press **X** in-game to open or close the menu. Use touch to select controls. Brightness, compatible color profiles and CPU clock can change on the go. Gamma is configured in JSON only: `gbaDisplayGamma` ranges from 0 (brightest) to 4 (darkest) when color correction is enabled. Select VIVID for the original neutral saturation profile or AGB VIVID for the AGB-001-based profile (`gbaColorCorrection`: `agb001vivid`). AGB Vivid retains the existing correction matrix, adds up to 25% output chroma around weighted RGB luma with gamut limiting, and normalizes whites at gamma 0. This approximates luma and hue preservation in RGB, not calibrated panel luminance. The added work is limited to LUT generation; live color switching retains its existing rendering-path limitations.

Advanced page 1 contains scaling, anti-shimmer, Coherent Fit, alignment, frame and Smooth Strength (Light/Balanced/Strong, active only for Fit + Smooth). Strength changes apply at the next launch and are saved with the existing menu preferences. Smooth is an opt-in Fit-only two-tap filter inspired by GameYob; see the [Smooth Fit QA guide](docs/V017-SMOOTH-FIT-QA.md) for the experiment, strength settings, and rollback. Pages 2 and 3 contain preferences and performance settings. These apply on the next game launch. Resume or confirmed Exit saves settings. The separate `/_gba/gbarunner3-menu.cfg` may override JSON settings; back up or rename only that file to return to JSON defaults.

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

Select **Advanced → Alignment → Top or Center** and **Frame → Custom**, then relaunch the game. Classic is the built-in fallback if a custom BMP is missing or malformed. Native Top leaves a 30-pixel lower band; Fit Top leaves 20 pixels (21 for Coherent Fit). Stretch fills the display, and legacy menu-enabled Seamless Fit and experimental Smooth Fit do not draw a bezel. See [display details](docs/ENHANCED-DISPLAY.md).

## Build from source

Clone with the original libtwl submodule:

```sh
git clone --recurse-submodules https://github.com/Wir3Shark/GBARunner3Enhanced.git
cd GBARunner3Enhanced
bash test-host.sh
bash build.sh
```

The host tests use GCC/G++ and Python 3. The build helper uses Docker with `devkitpro/devkitarm:20241104` (or set `CONTAINER_ENGINE=podman`). Successful target compilation produces `out/GBARunner3-v0.17.0-hicode-qa1.nds` and an ARM9 memory layout report. Alternatively, use a compatible devkitARM installation and `make -C code -j1`; the result is `code/bootstrap/GBARunner3.nds`.

See [changelog](CHANGELOG.md) for this preview's changes and [release packaging](docs/RELEASING.md) for distribution instructions. Host tests model geometry, input, settings and timing paths but do not replace physical hardware testing.

## Report an issue

Open an [issue](https://github.com/Wir3Shark/GBARunner3Enhanced/issues) with your hardware model, build version, title and region, scale, Anti-Shimmer mode, frame and menu settings, and whether the issue occurs when the menu is disabled, enabled but closed, or open. Include reproducible steps and comparison videos if possible. Do not attach ROMs, BIOS files or personal saves.

## Credits

- **Gericom and contributors** — original [GBARunner3](https://github.com/Gericom/GBARunner3), its architecture, and libtwl.
- **Wir3Shark** — Enhanced fork and hardware testing.
- **ChatGPT (OpenAI)** — AI-assisted development, code review, regression tests and documentation.
- **[u/lukewarmpork](https://www.reddit.com/r/SBCGaming/comments/1oci7c0/made_a_holographic_game_boy_advanced_logo_good/)** — original holographic logo artwork used in the optional frame pack, shared by its creator under CC0. The underlying Game Boy Advance logo belongs to Nintendo.
- hunterk and Pokefan531 — original color profile values, credited in the inherited color-correction source.

The upstream Git history and libtwl submodule are preserved. Existing copyright and license notices remain with their respective code. This is an independent experimental fork, not an official upstream release.
