# Publishing a preview build

1. Build the exact source revision and test it on actual hardware. Keep a backup of the preceding working build.
2. On the fork's [Releases page](https://github.com/Wir3Shark/GBARunner3Enhanced/releases), draft a new release with a version tag, for example `v0.16.4`, targeting the tested commit on `develop`. Mark experimental builds as pre-releases.
3. Attach the tested binary as `GBARunner3-v0.16.4.nds`. For a ready-to-install bundle, include the same binary named `GBARunner3.nds` and the upstream `configs/` directory under `_gba/configs/` in a ZIP.
4. Optional shareable frame assets can be distributed in a separate ZIP, retaining these exact paths:

```text
_gba/frames/native-center.bmp
_gba/frames/native-top.bmp
_gba/frames/fit-center.bmp
_gba/frames/fit-top.bmp
```

Only distribute artwork for which you have permission. Classic is built in and needs no download. Do not commit generated binaries or frame artwork to the core source tree; never attach a game ROM, BIOS, or personal save.

The original upstream release workflow is retained. If enabled, it builds the source on a published release and attaches a separate `GBARunner3.zip` asset with a binary and configs; inspect its result and test before recommending that build.

Include the hardware tested, changes, known issues and install instructions in the release notes.
