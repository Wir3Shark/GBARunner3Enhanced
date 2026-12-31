# v0.17.0-hicode-qa1 — compatibility experiment

**Not a stable release.** Base tag: v0.16.4 / `6372ee4`. Upstream parent: `ecaa817`. Integrated HiCode: [`ef80000`](https://github.com/Gericom/GBARunner3/tree/ef80000aba387ff05e3b2f6d5481b8816bf5d2a4).
The upstream save-patching fix for Emerald is [e920bb8b](https://github.com/Gericom/GBARunner3/commit/e920bb8b) (see also [issue #193](https://github.com/Gericom/GBARunner3/issues/193)).

## Scope

- Upstream high-ROM instruction cache mapping, prefetch/undefined exceptions, JIT, save patching, nested-IRQ initialization, and MPU/linker layout.
- Preserve the v0.16.4 scaler, capture paths, menu behavior, settings persistence and color profiles. As in upstream, region 1 privileged instruction caching is enabled and region 4 data reads are restricted to privileged access in HiCode builds.
- Initial target link exceeded ITCM by 544 bytes. Relocate only the generic ARM undefined-instruction C fallback to privileged cached EWRAM; keep exception dispatch, fast handlers, HiCode cache maintenance, and display/audio paths in ITCM as before. This is a placement change, not a JIT algorithm change. Its timing must still be checked on DSi.
- Bring over upstream `ANUE00.json`, `BBKE00.json`, and `BPEE00.json`. There is no new Fire Emblem-specific patch.
- Host tests exercise both MPU permission variants, actual save patch routing with mocked search/SD access, and the revision-specific Emerald patch list. All existing host tests passed. Actual target timing, cache lockdown, booting and save/reload remain unverified.
- Upstream high-ROM signature search does not search across 4 KiB cache block boundaries. No new cross-boundary fix is included.

## Build

On the experimental branch, initialize the pinned libtwl submodule and run:

```sh
git submodule update --init --recursive
bash test-host.sh
bash build.sh
```

Output: `out/GBARunner3-v0.17.0-hicode-qa1.nds` plus ARM9 layout report. Alternatively, use the branch-specific GitHub Actions nightly artifact (binary and configs), if its build succeeds. Never use an artifact from a different commit as the QA binary.

## Install for controlled testing

Back up the existing executable, the entire `/_gba/` configuration directory, and saves. Use copied test ROMs/saves and preserve originals. Keep the existing BIOS and launcher. Copy the QA executable to the location normally used to launch GBARunner3. Merge the included `configs/` into `/_gba/configs/`; back up existing files before replacing them. The Emerald patch addresses are for the BPEE revision 00 header; do not rename the config to another ROM region/revision without verifying the code addresses.

Temporarily rename `/_gba/gbarunner3-menu.cfg` and `/_gba/gbarunner3.json` to backup names. Create this minimal JSON to start on the original capture path (not the Enhanced Native renderer):

```json
{
  "displaySettings": {
    "gbaScreen": "top",
    "scalingMode": "none",
    "enableCenterAndMask": true,
    "borderImage": "none",
    "gbaColorCorrection": "none",
    "enableBottomMenu": false
  }
}
```

Leave core flags at their defaults. Preserve the relevant upstream per-game configurations. Start with a clean or copied save. For each run, record the ROM game code, software revision, ROM hash, DSi model, and exact executable SHA. Use your own ROMs/BIOS; no proprietary game files are distributed here.

## Test sequence

First compare untouched upstream develop/HiCode builds if available, then v0.16.4 and this experiment. Record pass/fail independently for each ROM and setup.

| Order | Setting / game | Check |
| --- | --- | --- |
| 1 | Emerald (unmodified, then modified), menu disabled, legacy path | BIOS -> title -> new game -> save -> exit -> reload |
| 2 | Fire Emblem 6, same path | BIOS -> title -> gameplay -> save/reload |
| 3 | FireRed, Golden Sun, Castlevania, Zelda | Startup and representative gameplay on legacy then Native |
| 4 | Emerald and FE6, Native then Fit (Focus), menu disabled | Confirm capture/scaling does not regress startup |
| 5 | Native/Fit, menu enabled, closed then open | X and touch, brightness and compatible live color, persistence, audio stability |
| 6 | Harry Potter and Bruce Lee | Motion jitter, crackles, capture/bitmap glitches |
| 7 | Advance Wars; Native/Fit with applicable frames | General gameplay and bezel/exit regression |

Use separate boots for each change. If an earlier stage regresses, stop there and report it; do not combine unrelated fixes with HiCode. Distinguish a blank display with audio/game response from a total freeze. Roll back to v0.16.4 if unexpected behavior occurs.

No release until actual DSi compatibility checks and developer approval.
