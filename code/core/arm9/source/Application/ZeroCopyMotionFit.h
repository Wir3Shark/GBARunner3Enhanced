#pragma once
#include "ZeroCopyFitGeometry.h"

// Opt-in motion geometry. Exact 17:16 horizontal magnification permits a
// phase reference from 0..225 without cropping any native source pixels.
inline constexpr int kZeroCopyMotionWidth=255;
inline constexpr unsigned kZeroCopyMotionHoldFrames=6;
struct ZeroCopyMotionColumn
{
    unsigned char source, size, center;
    signed char stepOffset;
    [[gnu::always_inline]] constexpr int Step() const { return 240+stepOffset; }
};
static_assert(sizeof(ZeroCopyMotionColumn)==4);
inline constexpr ZeroCopyMotionColumn kZeroCopyMotionColumns[16][6]={
    {{0,32,17,0}, {32,64,68,1}, {96,32,119,0}, {128,64,170,1}, {192,32,221,0}, {224,16,247,16}}, // phase 0
    {{0,32,17,0}, {32,16,43,16}, {48,32,68,0}, {80,64,119,1}, {144,32,170,0}, {176,64,221,1}}, // phase 1
    {{0,64,34,0}, {64,8,73,16}, {72,8,81,16}, {80,64,119,0}, {144,64,187,1}, {208,32,238,0}}, // phase 2
    {{0,64,34,0}, {64,64,102,1}, {128,8,140,1}, {136,8,149,16}, {144,64,187,0}, {208,32,238,1}}, // phase 3
    {{0,8,4,1}, {8,64,42,1}, {72,32,93,-1}, {104,64,144,1}, {168,64,212,-1}, {232,8,251,16}}, // phase 4
    {{0,8,4,1}, {8,64,42,1}, {72,32,93,-1}, {104,64,144,1}, {168,64,212,0}, {232,8,251,16}}, // phase 5
    {{0,8,4,1}, {8,64,42,1}, {72,32,93,-1}, {104,64,144,1}, {168,64,212,0}, {232,8,251,16}}, // phase 6
    {{0,8,4,1}, {8,64,42,1}, {72,32,93,0}, {104,64,144,1}, {168,64,212,0}, {232,8,251,16}}, // phase 7
    {{0,8,4,1}, {8,64,42,1}, {72,32,93,0}, {104,64,144,1}, {168,64,212,0}, {232,8,251,16}}, // phase 8
    {{0,8,4,16}, {8,64,42,0}, {72,64,110,1}, {136,32,161,0}, {168,64,212,1}, {232,8,250,1}}, // phase 9
    {{0,8,4,16}, {8,64,42,0}, {72,32,93,1}, {104,64,144,0}, {168,64,212,1}, {232,8,250,1}}, // phase 10
    {{0,8,4,16}, {8,64,42,0}, {72,32,93,1}, {104,64,144,0}, {168,64,212,1}, {232,8,250,1}}, // phase 11
    {{0,64,33,1}, {64,64,101,-1}, {128,8,140,16}, {136,8,148,1}, {144,64,186,1}, {208,32,237,-1}}, // phase 12
    {{0,64,33,1}, {64,64,101,0}, {128,8,140,16}, {136,8,148,1}, {144,64,186,1}, {208,32,237,-1}}, // phase 13
    {{0,16,8,16}, {16,32,33,-1}, {48,64,84,1}, {112,32,135,-1}, {144,64,186,1}, {208,32,237,-1}}, // phase 14
    {{0,16,8,16}, {16,32,33,0}, {48,64,84,1}, {112,32,135,0}, {144,64,186,1}, {208,32,237,0}}, // phase 15
};
[[gnu::always_inline]] constexpr unsigned gba_zeroCopyMotionReference(unsigned phase) { return 15*phase; }

// Track only small camera steps. Large scroll jumps and
// invalid/text-disabled anchors restore the sharp stationary phase.
// Wrap works for both 256 and 512 pixel text background dimensions.
struct ZeroCopyMotionState
{
    unsigned previous=0;
    unsigned mask=0;
    unsigned idle=0;
    unsigned bgPhase=0;
    unsigned objPhase=0;
    [[gnu::always_inline]] constexpr unsigned Sample(unsigned scroll, unsigned newMask)
    {
        if(!newMask || newMask!=mask)
            idle=0;
        else
        {
            const unsigned half=(newMask+1)/2;
            const int delta=static_cast<int>((scroll-previous+half)&newMask)-static_cast<int>(half);
            if(delta)
                idle=(delta>=-8 && delta<=8) ? kZeroCopyMotionHoldFrames : 0;
            else if(idle)
                --idle;
        }
        previous=scroll;
        mask=newMask;
        return idle ? ((0u-scroll)&15u) : 0u;
    }
};

// Vertical motion uses two alternate row tilings. Keep the known-good
// 30-sprite layout for phases 0..4 and horizontal/idle frames. The other
// tilings use narrower columns (legal 32x16 / 16x16 OBJ shapes).
inline constexpr ZeroCopyMotionColumn kZeroCopyVerticalColumns[8]={
    {0,32,17,0},{32,16,43,16},{48,32,68,0},{80,32,102,1},
    {112,32,136,0},{144,32,170,1},{176,32,204,0},{208,32,238,1}
};
inline constexpr ZeroCopyMotionColumn kZeroCopyVerticalMiddleRows[10]={
    {0,16,8,1},{16,16,25,1},{32,16,42,1},{48,16,59,1},{64,16,76,1},
    {80,16,93,1},{96,16,110,1},{112,16,127,1},{128,16,144,1},{144,16,161,1}
};
inline constexpr ZeroCopyMotionColumn kZeroCopyVerticalLateRows[6]={
    {0,16,8,16},{16,32,33,-1},{48,32,67,1},
    {80,32,101,-1},{112,32,135,1},{144,16,161,-13}
};
// Horizontal phase ids 0..15 are deliberately unchanged.
[[gnu::always_inline]] constexpr unsigned gba_zeroCopyVerticalLayout(unsigned phase)
{
    return phase<5 ? 0 : (phase<12 ? 16 : 17);
}
[[gnu::always_inline]] constexpr unsigned gba_zeroCopyLayoutCount(unsigned layout)
{
    return layout==16 ? 80 : (layout==17 ? 48 : 30);
}
[[gnu::always_inline]] constexpr unsigned gba_zeroCopyVerticalMatrix(const ZeroCopyMotionColumn& col, const ZeroCopyMotionColumn& row)
{
    const unsigned x=col.stepOffset==0?0:(col.stepOffset==1?1:2);
    const unsigned y=row.stepOffset==1?0:(row.stepOffset==-1?1:(row.stepOffset==16?2:3));
    return y*3+x;
}
