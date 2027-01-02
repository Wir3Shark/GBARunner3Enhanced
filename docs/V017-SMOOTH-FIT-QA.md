# Smooth Fit QA1 — experimental DSi display filter

Baseline: develop `d67257b4467a7ac05945cc719890cda62c1edb59` (hardware-tested HiCode checkpoint). This is a separate experiment, not a stable release.

## Installation and selection

1. Back up your working `.nds`, existing JSON and `/_gba/gbarunner3-menu.cfg` (keep all game saves).
2. Replace the executable with the QA binary from this branch. Existing game-specific configs and BIOS are unchanged.
3. Launch a game. In Advanced page 1, select **FIT**, **SMOOTH**, Coherent Fit **OFF**, and **FRAME NONE**. Resume or confirm Exit, then relaunch.
4. The menu selection persists across restarts in the existing menu settings file.
5. Strength defaults to 2 (Balanced). In the follow-up QA build, tap **SMOOTH STRENGTH** on Advanced page 1 to cycle LIGHT, BALANCED and STRONG. This row is inactive outside FIT + SMOOTH. Close the menu and relaunch to apply. If no strength has been selected in the menu, the JSON `smoothFitStrength` (1–3) supplies the value. A saved menu selection overrides JSON; back up/remove the menu preferences file to restore JSON inheritance. The older QA1 build supports JSON only.

If starting with JSON (merge these keys into your existing config, don't replace all settings):

```json
{
  "displaySettings": {
    "gbaScreen": "top",
    "scalingMode": "fit",
    "antiShimmerMode": "smooth",
    "smoothFitStrength": 2,
    "enableCoherentFit": false,
    "enableBottomMenu": true,
    "enableBottomMenuTouch": true,
    "scaledFrame": "none"
  }
}
```

If the menu settings file overrides Fit or Smooth, select the values in the menu and relaunch, or back up and temporarily rename that settings file. To compare with the menu disabled, keep the Fit/Smooth JSON above and set `enableBottomMenu` false, then restart. Menu-disabled Smooth uses the same capture/rendering path; menu-disabled legacy Seamless deliberately retains its previous fallback.

## Design

Both affine backgrounds sample the same RGB555 image (VRAM C). The existing D-to-C 80 KiB capture copy is retained; there is no additional copy within the Seamless-style path, camera tracking, HBlank IRQ, temporal phase flip, CPU resampling, or audio change. Compared with zero-copy Off/Focus/Coherent Fit, this mode incurs that existing copy, and consumes both affine BGs. Smooth consequently does not render a custom or classic bezel. Native/Stretch bypass it.

The fixed viewport is 256x170, step X=240, Y=241 (8.8 fixed point). Both taps cover every source pixel. Strength controls offsets around reference 128 on each axis; the diagonal taps are blended 50:50 by hardware. This is not bilinear interpolation. The implementation is independently written, inspired by [GameYob's historical DS smooth scaling](https://github.com/Stewmath/GameYob/blob/45599fbb2f08b2f8042e7f9f47578ef078f2e889/platform/ds/arm9/source/gbgfx.cpp#L445-L475) and [Drenn's explanation](https://gbatemp.net/threads/gameyob-a-gameboy-emulator-for-ds.343407/page-24).

| Strength | Sample separation |
|---|---|
| 1 Light | 1/8 source pixel |
| 2 Balanced (default) | 1/4 source pixel |
| 3 Strong | 1/2 source pixel |

Host tests verify register words, bank choice, alignment, bounds and coverage, mode cycling and persistence, and preserve prior host checks. The independent `python3 mock-tests/smooth-fit-model.py` model measures apparent rectangle centroid motion (11520 cases per direction, not a hardware or subjective quality benchmark). RMS errors in output pixels:

| Mode | Horizontal | Vertical | Diagonal |
|---|---:|---:|---:|
| Nearest (same viewport/step) | 0.2739 | 0.3177 | 0.4194 |
| Existing Seamless | 0.2437 | 0.2737 | 0.3664 |
| Smooth Light | 0.2117 | 0.2354 | 0.3165 |
| Smooth Balanced | 0.1562 | 0.1891 | 0.2452 |
| Smooth Strong | 0.1784 | 0.2097 | 0.2753 |

Balanced is the best of these tested candidates by this metric, not a proven real-screen improvement.

## Hardware test matrix

Keep clock, color and capture deadline unchanged. Start with Balanced. Compare the same saved scene in Native, Fit/Focus + Coherent, legacy Fit/Seamless (menu enabled) and Fit/Smooth:

- Pokémon FireRed/Emerald: walk horizontally, vertically and diagonally; watch floors, walls, character and text.
- Harry Potter: same movement as before; listen for audio pops with menu closed and open.
- Castlevania: HP bar, backgrounds and black-screen/line regressions.
- Zelda / Golden Sun: fine text, scrolling, audio.
- Fire Emblem 6 and Emerald startup: ensure HiCode compatibility remains intact.

Check stationary HUD/text sharpness, visible tearing/white lines, audio, opening and closing the menu, saving/exit, and top/center alignment. If Smooth is too soft, test Light; if not better, revert. Do not promote Stable or replace the HiCode checkpoint until hardware results are reviewed.

Rollback: restore your previous executable and your backed-up menu settings file (older builds may reject a saved phase mode of 3). Game saves and per-game configs are not modified by this feature.
