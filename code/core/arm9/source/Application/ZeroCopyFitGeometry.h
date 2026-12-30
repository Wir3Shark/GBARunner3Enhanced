#pragma once

// Static nearest-neighbor layout, with a centered 254x170 viewport.
// Bank C uses affine BG3, bank D 30 double-size affine bitmap OBJs.
// Slightly reducing the viewport (one pixel on each side, one row total)
// greatly improves agreement between the independent 8.8 affine samplers.
// Source windows partition every native 240x160 pixel and are 8-aligned.
// No new per-frame work, matrix updates, blending, or phase callbacks.
struct ZeroCopyAxisTile
{
    int source;
    int size;
    int center;
    int step;
};
inline constexpr int kZeroCopyFitLeft=1;
inline constexpr int kZeroCopyFitWidth=254;
inline constexpr int kZeroCopyFitTop=11;
inline constexpr int kZeroCopyFitHeight=170;
inline constexpr int kZeroCopyFitBgStep=241;
inline constexpr int kZeroCopyFitBgX=239-kZeroCopyFitLeft*kZeroCopyFitBgStep;
inline constexpr int kZeroCopyFitBgY=-kZeroCopyFitTop*kZeroCopyFitBgStep;

inline constexpr ZeroCopyAxisTile kZeroCopyFitColumns[]={
    {0,64,33+kZeroCopyFitLeft,241},
    {64,32,84+kZeroCopyFitLeft,240},
    {96,16,110+kZeroCopyFitLeft,256},
    {112,32,135+kZeroCopyFitLeft,240},
    {144,64,186+kZeroCopyFitLeft,241},
    {208,32,237+kZeroCopyFitLeft,240},
};
inline constexpr ZeroCopyAxisTile kZeroCopyFitRows[]={
    {0,32,17+kZeroCopyFitTop,240},
    {32,32,51+kZeroCopyFitTop,241},
    {64,32,85+kZeroCopyFitTop,240},
    {96,32,119+kZeroCopyFitTop,241},
    {128,32,153+kZeroCopyFitTop,240},
};
inline constexpr unsigned kZeroCopyFitColumnsCount=sizeof(kZeroCopyFitColumns)/sizeof(kZeroCopyFitColumns[0]);
inline constexpr unsigned kZeroCopyFitRowsCount=sizeof(kZeroCopyFitRows)/sizeof(kZeroCopyFitRows[0]);
static_assert(kZeroCopyFitColumnsCount*kZeroCopyFitRowsCount<=32);
