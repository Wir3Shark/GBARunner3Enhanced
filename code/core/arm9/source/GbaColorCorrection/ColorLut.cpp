#include "common.h"
#include <algorithm>
#include "ColorLut.h"
#include "GammaLut.h"
#include "cp15.h"

// Based on https://gist.github.com/profi200/bfa7be60b3eecb8c43f59000f626c743

u16 gColorLut[COLOR_LUT_SIZE];

// When the 2d engine converts from 5 to 6 bit, the lsb bit will always be zero (i.e. 31 -> 62)
static constexpr u32 rgb8ToRgb5(u32 value8)
{
    u32 value5 = (value8 * 63 + 255) / (255 * 2);
    if (value5 > 31)
    {
        return 31;
    }
    return value5;
}

// Convert RGB8 to RGB6 (for the 6-bit green)
static constexpr u32 rgb8ToRgb6(u32 value8)
{
    return (value8 * 63 + 128) / 255;
}

// LUT generation only; retain the hot palette lookup table in VRAM A.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void applyColorMatrix(const fix32<12> matrix[3][3],
                             fix32<12> r, fix32<12> g, fix32<12> b,
                             fix32<12>& outR, fix32<12>& outG, fix32<12>& outB)
{
    fix32<12> newR = (matrix[0][0] * r + matrix[0][1] * g + matrix[0][2] * b);
    fix32<12> newG = (matrix[1][0] * r + matrix[1][1] * g + matrix[1][2] * b);
    fix32<12> newB = (matrix[2][0] * r + matrix[2][1] * g + matrix[2][2] * b);

    // We need to clamp specifically at this step or else color will get ruined
    outR = std::clamp(newR.Int(), 0, 255);
    outG = std::clamp(newG.Int(), 0, 255);
    outB = std::clamp(newB.Int(), 0, 255);
}

// Convert corrected RGB8 channels to RGB555 values (with the extra green bit)
static constexpr u16 packToRGB5(fix32<12> r, fix32<12> g, fix32<12> b)
{
    u16 r5 = rgb8ToRgb5(r.Int());
    u16 g6 = rgb8ToRgb6(g.Int()); // 6-bit green
    u16 b5 = rgb8ToRgb5(b.Int());

    return (b5 << 10) | ((g6 >> 1) << 5) | r5 | (g6 << 15); // bit 15 = extra green bit
}

// Increase chroma around weighted RGB luma; constrain one common gain
// to the RGB gamut rather than clipping individual channels. This keeps
// gray/white/black neutral, and preserves luma before RGB555/6 rounding.
[[gnu::section(".ewram.text"), gnu::noinline]]
static u16 boostOutputChroma(int r, int g, int b)
{
    const int y = (77*r + 150*g + 29*b + 128) >> 8;
    const int hi = std::max({r,g,b}), lo = std::min({r,g,b});
    int gain = 320; // up to +25% saturation
    if (hi > y) gain = std::min(gain, ((255-y)*256)/(hi-y));
    if (lo < y) gain = std::min(gain, (y*256)/(y-lo));
    return packToRGB5(y + (r-y)*gain/256, y + (g-y)*gain/256, y + (b-y)*gain/256);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static u16 applyVivid(int r, int g, int b, int gammaIndex)
{
    // Preserve the legacy neutral Vivid output exactly.
    if (gammaIndex > 0)
    {
        r = gGammaLut.Decode(gGammaLut.Encode(r), gammaIndex);
        g = gGammaLut.Decode(gGammaLut.Encode(g), gammaIndex);
        b = gGammaLut.Decode(gGammaLut.Encode(b), gammaIndex);
    }
    return boostOutputChroma(r, g, b);
}

// LUT generation happens at launch or in bounded menu slices, never on
// the guest palette-store hot path. Keep its code out of tight VRAM A.
[[gnu::section(".ewram.text"), gnu::noinline]]
static u16 applyColorCorrection(const u16 rgb5, const ColorProfile* preset, int gammaIndex)
{
    // Extract RGB channels
    int r5 = (rgb5 & 0x1F);
    int g5 = (rgb5 >> 5) & 0x1F;
    int b5 = (rgb5 >> 10) & 0x1F;

    // Scale from 5 bits to 8 bits (0–255)
    int r8 = (r5 * 255) / 31;
    int g8 = (g5 * 255) / 31;
    int b8 = (b5 * 255) / 31;

    if (preset->vivid) return applyVivid(r8, g8, b8, gammaIndex);

    // Convert to non-linear gamma (encode)
    fix32<12> rLin = gGammaLut.Encode(r8);
    fix32<12> gLin = gGammaLut.Encode(g8);
    fix32<12> bLin = gGammaLut.Encode(b8);

    // Apply luminance
    // AGB Vivid at gamma 0 normalizes the white point instead of dimming
    // the entire palette by the original AGB-001 optical luminance factor.
    const fix32<12> luminance = preset->correctedVivid && gammaIndex == 0
        ? fix32<12>(1) : preset->luminance;
    rLin = (rLin * luminance);
    gLin = (gLin * luminance);
    bLin = (bLin * luminance);

    // Avoid tiny fixed-point row-sum differences tinting neutral colors.
    if (preset->correctedVivid && r5 == g5 && g5 == b5)
    {
        const int neutral = gGammaLut.Decode(rLin.Int(), gammaIndex);
        return packToRGB5(neutral, neutral, neutral);
    }

    // Apply color correction matrix
    fix32<12> outR, outG, outB;
    applyColorMatrix(preset->matrix, rLin, gLin, bLin, outR, outG, outB);

    // Convert to linearized gamma (decode).
    outR = gGammaLut.Decode(outR.Int(), gammaIndex);
    outG = gGammaLut.Decode(outG.Int(), gammaIndex);
    outB = gGammaLut.Decode(outB.Int(), gammaIndex);

    // Work on the already corrected/gamma-mapped RGB channels, using a
    // common chroma gain around weighted output luma. No second gamma pass.
    if (preset->correctedVivid)
        return boostOutputChroma(outR.Int(), outG.Int(), outB.Int());

    // Denormalize and convert to RGB8.
    return packToRGB5(outR, outG, outB);
}

// Generate LUT using using the selected color profile and gamma index
[[gnu::section(".ewram.text"), gnu::noinline]]
void clut_initColorCorrection(const ColorProfile* preset, int gammaIndex)
{
    for (u32 i = 0; i < COLOR_LUT_SIZE; ++i)
    {
        gColorLut[i] = applyColorCorrection(i, preset, gammaIndex);
    }
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void clut_disableColorCorrection()
{
    for (u32 i = 0; i < COLOR_LUT_SIZE; ++i)
    {
        gColorLut[i] = i;
    }
}

// The two ARM palette stores load the LUT base directly from these
// mutable ITCM data words (initialized to gColorLut at startup).
extern "C" {
    extern const u16* volatile memu_paletteLut16;
    extern const u16* volatile memu_paletteLut32;
    extern u16 gShadowPalette[512];
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void clut_buildColorCorrectionRange(u16* destination, const ColorProfile* preset,
    int gammaIndex, unsigned first, unsigned end)
{
    for (unsigned i = first; i < end; ++i)
        destination[i] = preset ? applyColorCorrection(i, preset, gammaIndex) : i;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void clut_activateColorCorrectionLut(u16* lut)
{
    // Same ARM9, IRQ context: no guest palette stores run while both bases
    // and the main palette are updated. No DMA or new instruction patching.
    memu_paletteLut16 = lut;
    memu_paletteLut32 = lut;
    auto* palette = reinterpret_cast<vu16*>(0x05000000);
    for (unsigned i = 0; i < 512; ++i)
        palette[i] = lut[gShadowPalette[i] & 0x7FFF];
    dc_drainWriteBuffer();
}
