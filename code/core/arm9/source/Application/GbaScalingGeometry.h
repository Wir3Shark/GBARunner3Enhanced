#pragma once
#include "Application/Settings/Enums/GbaScalingMode.h"

// The DS affine BG parameters map destination pixels back to source pixels
// in 8.8 fixed point. Every displayed pixel must remain in the native
// 240x160 capture, even though the capture has a 256-pixel stride.
struct GbaScalingGeometry
{
    int stepX;
    int stepY;
    int top;
    int height;
    int left;
    int width;

    constexpr int ReferenceX() const { return -left * stepX; }

    constexpr int ReferenceY() const { return -top * stepY; }
};

constexpr GbaScalingGeometry gba_getScalingGeometry(GbaScalingMode mode, bool verticalLock = false)
{
    switch (mode)
    {
        case GbaScalingMode::Fit:
            // A symmetric 170-row viewport allows an exact 16:17
            // vertical sampling pattern for every phase with step 241.
            return verticalLock ? GbaScalingGeometry{240,241,11,170,0,256}
                                : GbaScalingGeometry{240,240,10,171,0,256};
        case GbaScalingMode::Stretch: return { 240, verticalLock ? 213 : 214, 0, 192, 0, 256 };
        default:                       return { 256, 256, 16, 160, 8, 240 };
    }
}

// Two uniform nearest-neighbor sample grids. They disagree only at the
// inserted output columns/rows. At intersections blend a diagonal pair;
// all original 240x160 pixels appear exactly once without interpolation.
struct GbaSeamlessReferences { int x0, x1, y0, y1; };
constexpr GbaSeamlessReferences gba_getSeamlessReferences(GbaScalingMode mode)
{
    const auto g = gba_getScalingGeometry(mode, true);
    return {127, 128, g.ReferenceY() + (mode == GbaScalingMode::Fit ? 120 : 128),
                      g.ReferenceY() + (mode == GbaScalingMode::Fit ? 135 : 171)};
}

// Experimental same-frame two-tap filter, with static centered sample
// references. Strength 1/2/3 separates the samples by 1/8, 1/4,
// or 1/2 source pixel respectively. The two taps form a diagonal
// (not a four-tap bilinear filter). No temporal alternation.
constexpr GbaSeamlessReferences gba_getSmoothFitReferences(unsigned strength)
{
    const auto g = gba_getScalingGeometry(GbaScalingMode::Fit, true);
    const int half = strength == 1 ? 16 : strength == 3 ? 64 : 32;
    return {128-half, 128+half, g.ReferenceY()+128-half, g.ReferenceY()+128+half};
}
