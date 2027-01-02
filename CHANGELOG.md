# Changelog

## Next QA — AGB Vivid and Smooth strength menu

- Expose Smooth strength (Light / Balanced / Strong) in the next-launch Scaling page; persist explicitly selected values without changing the 512-byte settings record size. Keep the row inactive outside Fit + Smooth.
- Add experimental AGB Vivid (`agb001vivid`) using the existing AGB-001 correction matrix and up to 25% gamut-limited output RGB chroma boost. Gamma 0 restores full whites.
- Preserve the legacy Vivid and all other color profile IDs and LUT outputs. No gameplay rendering or audio changes.
- Host-tested; DSi/DSi XL appearance and live selection require hardware QA. Thanks to ROMANREIGNS599 for the AGB-001 saturation/brightness feedback.

## v0.17.0-smooth-fit-qa1 — Isolated display experiment

- Add opt-in SMOOTH anti-shimmer with static same-frame hardware blending in Fit.
- Preserve Off, Focus, Coherent Fit and legacy Seamless, including their capture routes.
- JSON strength 1/2/3 (light/balanced/strong); default 2. Native and Stretch ignore Smooth.
- Use the existing copied-frame path with the menu on or off; no extra copies within that path. Smooth has no bezel in this QA build.
- Based on the hardware-tested HiCode checkpoint; no audio or CPU-core changes. Host checks passed; hardware validation pending.

## v0.17.0-hicode-qa1 — Development compatibility checkpoint

- Port upstream HiCode ROM execution and save-patching changes at commit ef80000, based on v0.16.4.
- Incorporate upstream game configs for BPEE00, ANUE00 and BBKE00.
- Preserve the existing menu, capture, scaling and color algorithms.
- All 41 host-test checks passed; devkitARM target compilation succeeded after relocating only the generic ARM undefined-instruction C fallback to cached EWRAM (initial ITCM overflow was 544 bytes).
- DSi QA, 2027-01-01: Emerald reached the title screen; FireRed progressed through the previously freezing Marowak reveal; Harry Potter menu-open sound drops were no longer observed. Menu and bezel functionality worked in tested scenarios.
- Fit motion jitter remains. Broader compatibility, save/reload and individual Fire Emblem 6 results still require documented testing.
- Preserve the exact tested source and QA binary at commit `c160e40` ([build](https://github.com/Wir3Shark/GBARunner3Enhanced/actions/runs/52975769735)); use this checkpoint as the base for future isolated experiments.
- Do not publish as a stable release. See [QA guide](docs/V017-HICODE-QA.md).

## v0.16.4 — Development preview

- The main menu now focuses on live changes: brightness, compatible color profile and CPU clock, with credits at the bottom.
- Moved alignment and frame selection to Advanced page 1 because both need a game relaunch.
- Preserved clock and battery status, X toggle, touch controls, exit behavior and persistent settings.
- No renderer, bezel, audio or color algorithm changes relative to v0.16.3.

### Earlier enhancements included in this import

- v0.16.3: static lower bezels, top/center alignment, custom BMP support and reorganized Advanced settings.
- v0.16.2: experimental Coherent Fit, X toggle in touch-first mode.
- v0.16.1: reduced idle and open-menu overhead, dirty-row rendering and touch-first controls.
- Earlier development builds: Native/Fit/Stretch scaling, motion/vertical phase experiments, color presets and menu controls, audio/capture investigations, persistence, and streamlined startup.

Known issues and current preview status are tracked in the README.
