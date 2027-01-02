#include "common.h"
#include <algorithm>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/gfx/gfxOam.h>
#include <libtwl/gfx/gfxWindow.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/sys/sysPower.h>
#include "DsDefinitions.h"
#include "GbaColorCorrection/ColorLut.h"
#include "SystemIpc.h"
#include "GbaDisplayConfigurationService.h"
#include "GbaScalingGeometry.h"
#include "GbaPhaseLock.h"
#include "Emulator/IoRegisters.h"
#include "Emulator/ZeroCopyFitPolicy.h"
#include "ZeroCopyFitGeometry.h"
#include "ZeroCopyMotionFit.h"
#include "ZeroCopyCoherentFit.h"
#include "GbaScaledFrame.h"
#include "ScaledFrameModel.h"

extern "C" volatile u32 emu_scaledCaptureEnabled;
extern "C" volatile u32 emu_zeroCopyFitState;
extern "C" volatile u32 emu_zeroCopyMotionEnabled;
extern "C" volatile u32 emu_scaledCaptureDeadline;
extern "C" volatile u32 emu_bitmapCaptureDeadline;
extern "C" volatile u32 emu_phaseLockEnabled;

// The guest registers are write-only on hardware. Use the IO shadow,
// never a read from the physical BG1 scroll registers.
[[gnu::section(".ewram.bss")]] static GbaPhaseLockState sPhaseLock;
[[gnu::section(".ewram.bss")]] static GbaVerticalPhaseLockState sVerticalPhaseLock;
[[gnu::section(".ewram.bss")]] static GbaStretchPhaseLockState sStretchPhaseLock;
[[gnu::section(".ewram.bss")]] static bool sSampleCompleted;
[[gnu::section(".ewram.bss")]] static bool sAlignGameTop;
[[gnu::section(".ewram.bss")]] static int sFitYOffset;
[[gnu::section(".ewram.bss")]] static unsigned sFrameObjOffset;
[[gnu::section(".ewram.bss")]] static unsigned sSmoothFitStrength;

constexpr unsigned PHASE_X = 1, PHASE_FIT_Y = 2, PHASE_STRETCH_Y = 4;

// Both extended bitmap views share VRAM C. Stretch keeps their Y
// references equal, while only the local X phase is fixed.
[[gnu::always_inline]] static inline void setStretchPhaseY(unsigned phase)
{
    const unsigned ref = gba_stretchPhaseReferenceCentered(phase);
    *reinterpret_cast<vu32*>(0x0400103C) = ref;
    *reinterpret_cast<vu32*>(0x0400102C) = ref;
}

[[gnu::always_inline]] static inline void setSubBg2BitmapAffine(int stepX, int stepY, int x, int y)
{
    *reinterpret_cast<vu16*>(0x0400100C) = 0x4084;
    *reinterpret_cast<vu16*>(0x04001020) = stepX;
    *reinterpret_cast<vu16*>(0x04001022) = 0;
    *reinterpret_cast<vu16*>(0x04001024) = 0;
    *reinterpret_cast<vu16*>(0x04001026) = stepY;
    *reinterpret_cast<vu32*>(0x04001028) = static_cast<u32>(x);
    *reinterpret_cast<vu32*>(0x0400102C) = static_cast<u32>(y);
}

extern "C" [[gnu::section(".ewram.text"), gnu::noinline]]
void gba_phaseLockOnCapture(unsigned copied)
{
    const unsigned disp = emu_ioRegisters[0] | (emu_ioRegisters[1] << 8);
    const unsigned mode = disp & 7;
    const bool anchor = mode <= 1 && !(disp & 0x80) && (disp & 0x200);
    const unsigned cnt = anchor ? (emu_ioRegisters[0xA] | (emu_ioRegisters[0xB] << 8)) : 0;
    GbaPhaseSample x{};
    if (anchor)
    {
        const unsigned mask = (cnt & 0x4000) ? 511 : 255;
        const unsigned scroll = emu_ioRegisters[0x14] | (emu_ioRegisters[0x15] << 8);
        x = {scroll & mask, mask};
    }
    const unsigned flags = emu_phaseLockEnabled;
    // Apply only to the frame actually copied into C. The current sample
    // is read while the guest is paused in the physical VBlank handler.
    if (sPhaseLock.OnCapture(copied != 0, x, sSampleCompleted))
    {
        *reinterpret_cast<vu32*>(0x04001038) = sPhaseLock.Reference();
        if (flags & PHASE_FIT_Y)
            *reinterpret_cast<vu32*>(0x04001028) = sPhaseLock.Reference();
    }

    if (flags & (PHASE_FIT_Y | PHASE_STRETCH_Y))
    {
        GbaPhaseSample y{};
        if (anchor)
        {
            const unsigned mask = (cnt & 0x8000) ? 511 : 255;
            const unsigned scroll = emu_ioRegisters[0x16] | (emu_ioRegisters[0x17] << 8);
            y = {scroll & mask, mask};
        }
        if (flags & PHASE_STRETCH_Y)
        {
            if (sStretchPhaseLock.OnCapture(copied != 0, y, sSampleCompleted))
                setStretchPhaseY(sStretchPhaseLock.Reference());
        }
        else if (sVerticalPhaseLock.OnCapture(copied != 0, y, sSampleCompleted))
        {
            constexpr auto geometry = gba_getScalingGeometry(GbaScalingMode::Fit, true);
            const int reference = -gba_alignedTop(geometry.top,sAlignGameTop,GbaScalingMode::Fit)*geometry.stepY + static_cast<int>(sVerticalPhaseLock.Reference());
            *reinterpret_cast<vu32*>(0x0400103C) = static_cast<u32>(reference);
        }
    }
}

GbaDisplayConfigurationService gGbaDisplayConfigurationService;

void GbaDisplayConfigurationService::SetupCaptureOam(const DisplaySettings& displaySettings)
{
    vu16* oamPtr = GFX_OAM_SUB;
    
    const int maxX = NDS_LCD_WIDTH - displaySettings.centerOffsetX - 64;
    const int maxY = NDS_LCD_HEIGHT - displaySettings.centerOffsetY - 64;

    for (int y = 0; y < maxY; y += 64)
    {
        for (int x = 0; x < maxX; x += 64)
        {
            SetupCaptureSprite(displaySettings, oamPtr, x, y);
            oamPtr += 4;
        }
    }

    // attempt to not overlap the masked part as much as possible
    int lastColumnX = ((NDS_LCD_WIDTH - (2 * displaySettings.centerOffsetX) - 64) + 7) & ~7;
    int lastRowY = ((NDS_LCD_HEIGHT - (2 * displaySettings.centerOffsetY) - 64) + 7) & ~7;

    // right column
    for (int y = 0; y < maxY; y += 64)
    {
        SetupCaptureSprite(displaySettings, oamPtr, lastColumnX, y);
        oamPtr += 4;
    }

    // bottom row
    for (int x = 0; x < maxX; x += 64)
    {
        SetupCaptureSprite(displaySettings, oamPtr, x, lastRowY);
        oamPtr += 4;
    }

    // bottom right
    SetupCaptureSprite(displaySettings, oamPtr, lastColumnX, lastRowY);
}

void GbaDisplayConfigurationService::SetupCaptureSprite(const DisplaySettings& displaySettings, vu16* oamPtr, int x, int y) const
{
    oamPtr[0] =
        GFX_OAM_ATTR0_SHAPE_64_64 |
        GFX_OAM_ATTR0_MODE_BITMAP |
        GFX_OAM_ATTR0_Y(y + displaySettings.centerOffsetY);
    oamPtr[1] =
        GFX_OAM_ATTR1_SIZE_64_64 |
        GFX_OAM_ATTR1_X(x + displaySettings.centerOffsetX);
    oamPtr[2] =
        GFX_OAM_ATTR2_BMP_ALPHA(15) |
        GFX_OAM_ATTR2_PRIORITY(1) |
        GFX_OAM_ATTR2_VRAM_OFFS((((y + 64) >> 3) << 5) + (x >> 3));
}

void GbaDisplayConfigurationService::SetupCenterAndMask(const DisplaySettings& displaySettings)
{
    u32 windowX0 = std::clamp<u32>(displaySettings.centerOffsetX, 0, NDS_LCD_WIDTH - 1);
    u32 windowY0 = std::clamp<u32>(displaySettings.centerOffsetY, 0, NDS_LCD_HEIGHT - 1);
    u32 windowX1 = std::clamp<u32>(windowX0 + displaySettings.maskWidth, 1, NDS_LCD_WIDTH);
    u32 windowY1 = std::clamp<u32>(windowY0 + displaySettings.maskHeight, 1, NDS_LCD_HEIGHT);
    if (windowX0 == 0 && windowX1 == NDS_LCD_WIDTH)
    {
        // use two windows to cover a width of 256
        gfx_setSubWindow0(0, windowY0, 255, windowY1);
        gfx_setSubWindow1(255, windowY0, 0, windowY1);
    }
    else
    {
        gfx_setSubWindow0(windowX0, windowY0, windowX1, windowY1);
        gfx_setSubWindow1(windowX0, windowY0, windowX1, windowY1);
    }

    REG_WININ_SUB = ((1 << 3) | (1 << 4)) | (((1 << 3) | (1 << 4)) << 8);
    REG_WINOUT_SUB = 0;
    REG_DISPCNT_SUB = 0x40017934;
    REG_BG3CNT_SUB = 0x4284;
    gfx_setSubBg3Affine(
        256, 0, 0, 256,
        -(displaySettings.centerOffsetX * 256),
        -(displaySettings.centerOffsetY * 256));

    SetupCaptureOam(displaySettings);
}

[[gnu::section(".ewram.bss")]] static ZeroCopyMotionState sZeroCopyMotion;
[[gnu::section(".ewram.bss")]] static ZeroCopyMotionState sZeroCopyMotionY;

// Only the horizontal words change. Y, PB and PC were initialized once.
// 6 columns x 5 rows, at most 120 halfword OAM writes on an OBJ frame
// whose phase actually changed. No per-frame framebuffer access.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void programZeroCopyMotionColumns(unsigned phase, bool restoreRows=false)
{
    vu16* const oam=GFX_OAM_SUB;
    vu16* const obj=oam+4*sFrameObjOffset;
    unsigned i=0;
    for(const auto& row : kZeroCopyFitRows)
    {
        for(const auto& col : kZeroCopyMotionColumns[phase])
        {
            const unsigned shape=col.size==64 ? GFX_OAM_ATTR0_SHAPE_64_32 :
                (col.size==32 ? GFX_OAM_ATTR0_SHAPE_32_32 : GFX_OAM_ATTR0_SHAPE_16_32);
            const unsigned size=col.size==64 ? GFX_OAM_ATTR1_SIZE_64_32 :
                (col.size==8 ? GFX_OAM_ATTR1_SIZE_8_32 :
                 (col.size==32 ? GFX_OAM_ATTR1_SIZE_32_32 : GFX_OAM_ATTR1_SIZE_16_32));
            obj[4*i] = shape | GFX_OAM_ATTR0_DOUBLE_AFFINE | GFX_OAM_ATTR0_MODE_BITMAP |
                GFX_OAM_ATTR0_Y(row.center-row.size+sFitYOffset);
            obj[4*i+1] = size | GFX_OAM_ATTR1_MTX(i) | GFX_OAM_ATTR1_X(col.center-col.size);
            obj[4*i+2] = GFX_OAM_ATTR2_BMP_ALPHA(15) | GFX_OAM_ATTR2_PRIORITY(1) |
                GFX_OAM_ATTR2_VRAM_OFFS((row.source>>3)*32+(col.source>>3));
            oam[16*i+3] = col.Step();
            if(restoreRows) oam[16*i+15]=row.step;
            ++i;
        }
    }
}

// Share twelve affine matrices among up to eighty narrower sprites.
// Program the layout only when crossing a phase band, not on every
// vertical scroll step. No framebuffer reads/writes or DMA.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void programZeroCopyVertical(unsigned layout)
{
    vu16* const oam=GFX_OAM_SUB;
    vu16* const obj=oam+4*sFrameObjOffset;
    const auto* rows=layout==16 ? kZeroCopyVerticalMiddleRows : kZeroCopyVerticalLateRows;
    const unsigned rowCount=layout==16 ? 10 : 6;
    const int px[3]={240,241,256};
    const int py[4]={241,239,256,227};
    for(unsigned y=0;y<4;++y)
        for(unsigned x=0;x<3;++x)
        {
            const unsigned m=y*3+x;
            oam[16*m+3]=px[x];
            oam[16*m+15]=py[y];
        }
    unsigned i=0;
    for(unsigned j=0;j<rowCount;++j)
    {
        const auto& row=rows[j];
        for(const auto& col:kZeroCopyVerticalColumns)
        {
            // DS supports 16x16, 32x16, 16x32, 32x32.
            const unsigned shape=col.size==row.size ? 0 : (col.size>row.size ? 0x4000 : 0x8000);
            const unsigned size=col.size==16 && row.size==16 ? 0x4000 : 0x8000;
            obj[4*i]=shape | GFX_OAM_ATTR0_DOUBLE_AFFINE | GFX_OAM_ATTR0_MODE_BITMAP |
                GFX_OAM_ATTR0_Y(int(row.center)+kZeroCopyFitTop-row.size+sFitYOffset);
            obj[4*i+1]=size | GFX_OAM_ATTR1_MTX(gba_zeroCopyVerticalMatrix(col,row)) |
                GFX_OAM_ATTR1_X(col.center-col.size);
            obj[4*i+2]=GFX_OAM_ATTR2_BMP_ALPHA(15) | GFX_OAM_ATTR2_PRIORITY(1) |
                GFX_OAM_ATTR2_VRAM_OFFS((row.source>>3)*32+(col.source>>3));
            ++i;
        }
    }
}

// Opt-in zero-copy callback before guest VBlank DMA. The shared initial
// arm also samples once, with freshly reset state (stationary phase). nextCapture is C (presenting OBJ D) or D
// (presenting BG C). No new phase processing on the tested Off path.
extern "C" [[gnu::section(".ewram.text"), gnu::noinline]]
void gba_zeroCopyMotionOnCapture(unsigned nextCapture)
{
    const unsigned disp=emu_ioRegisters[0] | (emu_ioRegisters[1]<<8);
    const bool anchor=(disp&7)<=1 && !(disp&0x80) && (disp&0x200);
    const unsigned cnt=anchor ? (emu_ioRegisters[0xA] | (emu_ioRegisters[0xB]<<8)) : 0;
    const unsigned mask=anchor ? ((cnt&0x4000)?511:255) : 0;
    const unsigned scroll=(emu_ioRegisters[0x14] | (emu_ioRegisters[0x15]<<8)) & mask;
    const unsigned maskY=anchor ? ((cnt&0x8000)?511:255) : 0;
    const unsigned scrollY=(emu_ioRegisters[0x16] | (emu_ioRegisters[0x17]<<8)) & maskY;
    unsigned phase=sZeroCopyMotion.Sample(scroll,mask);
    unsigned phaseY=sZeroCopyMotionY.Sample(scrollY,maskY);
    // Commit to the most recently moving axis (X wins ties/diagonals).
    // Preserve the proven horizontal layout; avoid compounding deviations
    // from two independent motion phases or using local seam windows.
    if(sZeroCopyMotionY.idle>sZeroCopyMotion.idle) phase=0;
    else phaseY=0;
    if(nextCapture==ZERO_COPY_FIT_CAPTURE_C)
    {
        const unsigned layout=phaseY ? gba_zeroCopyVerticalLayout(phaseY) : phase;
        const unsigned oldLayout=sZeroCopyMotion.objPhase;
        if(layout==oldLayout) return;
        if(layout<16) programZeroCopyMotionColumns(layout,oldLayout>=16);
        else programZeroCopyVertical(layout);
        const unsigned oldCount=gba_zeroCopyLayoutCount(oldLayout);
        for(unsigned i=gba_zeroCopyLayoutCount(layout);i<oldCount;++i)
            GFX_OAM_SUB[4*(i+sFrameObjOffset)]=GFX_OAM_ATTR0_HIDDEN;
        sZeroCopyMotion.objPhase=layout;
    }
    else if(nextCapture==ZERO_COPY_FIT_CAPTURE_D)
    {
        if(phase!=sZeroCopyMotion.bgPhase)
        {
            *reinterpret_cast<vu32*>(0x04001038)=gba_zeroCopyMotionReference(phase);
            sZeroCopyMotion.bgPhase=phase;
        }
        if(phaseY!=sZeroCopyMotionY.bgPhase)
        {
            *reinterpret_cast<vu32*>(0x0400103C)=kZeroCopyFitBgY-sFitYOffset*kZeroCopyFitBgStep+gba_zeroCopyMotionReference(phaseY);
            sZeroCopyMotionY.bgPhase=phaseY;
        }
    }
}

// Zero-copy full-rate presentation: no CPU or DMA frame copy.
// The physical VBlank handler alternates C/BG3 and D/bitmap OBJ.
// Off retains static OAM; Focus optionally adjusts the horizontal phase.
[[gnu::section(".ewram.text"), gnu::noinline]]
void GbaDisplayConfigurationService::SetupZeroCopyFit(bool motion, bool coherent)
{
    REG_DISPCAPCNT = 0;
    REG_DISPCNT_SUB = 0x10000; // black backdrop until first capture completes
    mem_setVramCMapping(MEM_VRAM_C_LCDC);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);
    GFX_PLTT_BG_SUB[0] = 0;
    REG_BLDCNT_SUB = 0;
    REG_MOSAIC_SUB = 0;
    _phaseLockMode = GbaPhaseLockMode::Off;
    emu_phaseLockEnabled = 0;
    gfx_setSubWindow0(kZeroCopyFitLeft, kZeroCopyFitTop+sFitYOffset,
        kZeroCopyFitLeft+kZeroCopyFitWidth, kZeroCopyFitTop+kZeroCopyFitHeight+sFitYOffset);
    gfx_setSubWindow1(kZeroCopyFitLeft, kZeroCopyFitTop+sFitYOffset,
        kZeroCopyFitLeft+kZeroCopyFitWidth, kZeroCopyFitTop+kZeroCopyFitHeight+sFitYOffset);
    REG_WININ_SUB = 0x1818; // BG3 and OBJ enabled only in viewport
    REG_WINOUT_SUB = 0;
    REG_BG3CNT_SUB = 0x4084; // direct bitmap at offset 0, 256x256
    gfx_setSubBg3Affine(kZeroCopyFitBgStep, 0, 0, kZeroCopyFitBgStep,
                        kZeroCopyFitBgX, kZeroCopyFitBgY-sFitYOffset*kZeroCopyFitBgStep);

    // Disable inherited OAM entries, then set one affine matrix per
    // sprite. OAM attr3 words are the interleaved PA/PB/PC/PD entries.
    vu16* const oam=GFX_OAM_SUB;
    vu16* const obj=oam+4*sFrameObjOffset;
    for (unsigned i=0; i<128; ++i)
    {
        oam[i*4] = GFX_OAM_ATTR0_HIDDEN;
        oam[i*4+1] = 0;
        oam[i*4+2] = 0;
        oam[i*4+3] = 0;
    }
    if (motion && coherent)
    {
        _phaseLockMode = GbaPhaseLockMode::Focus;
        // Same capture banks, mode bits and IRQ as normal zero copy.
        // Both views use the same fixed source-pixel map. No phase
        // callback, guest register reads, OAM writes or copy per frame.
        gfx_setSubWindow0(kCoherentFitLeft,kCoherentFitTop+sFitYOffset,
            kCoherentFitLeft+kCoherentFitWidth,kCoherentFitTop+kCoherentFitHeight+sFitYOffset);
        gfx_setSubWindow1(kCoherentFitLeft,kCoherentFitTop+sFitYOffset,
            kCoherentFitLeft+kCoherentFitWidth,kCoherentFitTop+kCoherentFitHeight+sFitYOffset);
        gfx_setSubBg3Affine(kCoherentFitStepX,0,0,kCoherentFitStepY,
            kCoherentFitRefX-kCoherentFitLeft*kCoherentFitStepX,
            kCoherentFitRefY-(kCoherentFitTop+sFitYOffset)*kCoherentFitStepY);

        // Five X coefficients and two Y coefficients share ten matrices.
        // Every source rectangle is aligned to 8 pixels and uses legal
        // 32x32, 64x32, 32x64 or 64x64 normal-affine OBJ shapes.
        for (unsigned y=0;y<2;++y)
            for (unsigned x=0;x<5;++x)
            {
                unsigned m=y*5+x;
                oam[16*m+3]=kCoherentFitPa[x];
                oam[16*m+15]=kCoherentFitPd[y];
            }
        unsigned n=0;
        // Row-major OAM priority masks the overlapping margin of the
        // later OBJ. The matching model verifies actual register words.
        for (const auto& row : kCoherentFitRows)
            for (const auto& col : kCoherentFitColumns)
            {
                const unsigned shape=col.size==row.size ? GFX_OAM_ATTR0_SHAPE_SQUARE :
                    (col.size>row.size ? GFX_OAM_ATTR0_SHAPE_LONG : GFX_OAM_ATTR0_SHAPE_TALL);
                const unsigned size=col.size==32 && row.size==32 ? GFX_OAM_ATTR1_SIZE_2 : GFX_OAM_ATTR1_SIZE_3;
                obj[4*n]=shape | GFX_OAM_ATTR0_AFFINE | GFX_OAM_ATTR0_MODE_BITMAP |
                    GFX_OAM_ATTR0_Y(kCoherentFitTop+sFitYOffset+row.center-row.size/2);
                obj[4*n+1]=size | GFX_OAM_ATTR1_MTX(row.matrix*5+col.matrix) |
                    GFX_OAM_ATTR1_X(kCoherentFitLeft+col.center-col.size/2);
                obj[4*n+2]=GFX_OAM_ATTR2_BMP_ALPHA(15) | GFX_OAM_ATTR2_PRIORITY(1) |
                    GFX_OAM_ATTR2_VRAM_OFFS((row.source>>3)*32+(col.source>>3));
                ++n;
            }
        REG_DISPCAPCNT = 0x00320000;
        emu_zeroCopyFitState = ZERO_COPY_FIT_INITIAL;
        return;
    }
    unsigned n=0;
    for (const auto& row : kZeroCopyFitRows)
    {
        for (const auto& col : kZeroCopyFitColumns)
        {
            const unsigned shape=col.size==64 ? GFX_OAM_ATTR0_SHAPE_64_32 :
                (col.size==32 ? GFX_OAM_ATTR0_SHAPE_32_32 : GFX_OAM_ATTR0_SHAPE_16_32);
            const unsigned size=col.size==64 ? GFX_OAM_ATTR1_SIZE_64_32 :
                (col.size==32 ? GFX_OAM_ATTR1_SIZE_32_32 : GFX_OAM_ATTR1_SIZE_16_32);
            // Affine double-size uses a 2w x 2h bounding box; its center
            // is at x+w, y+h. Source centers are w/2, h/2.
            obj[4*n] = shape | GFX_OAM_ATTR0_DOUBLE_AFFINE |
                GFX_OAM_ATTR0_MODE_BITMAP | GFX_OAM_ATTR0_Y(row.center-row.size+sFitYOffset);
            obj[4*n+1] = size | GFX_OAM_ATTR1_MTX(n) |
                GFX_OAM_ATTR1_X(col.center-col.size);
            obj[4*n+2] = GFX_OAM_ATTR2_BMP_ALPHA(15) |
                GFX_OAM_ATTR2_PRIORITY(1) |
                GFX_OAM_ATTR2_VRAM_OFFS((row.source>>3)*32+(col.source>>3));
            oam[16*n+3] = col.step;
            oam[16*n+7] = 0;
            oam[16*n+11] = 0;
            oam[16*n+15] = row.step;
            ++n;
        }
    }
    if(motion)
    {
        _phaseLockMode=GbaPhaseLockMode::Focus;
        sZeroCopyMotion={};
        sZeroCopyMotionY={};
        gfx_setSubWindow0(0,kZeroCopyFitTop+sFitYOffset,kZeroCopyMotionWidth,kZeroCopyFitTop+kZeroCopyFitHeight+sFitYOffset);
        gfx_setSubWindow1(0,kZeroCopyFitTop+sFitYOffset,kZeroCopyMotionWidth,kZeroCopyFitTop+kZeroCopyFitHeight+sFitYOffset);
        gfx_setSubBg3Affine(kZeroCopyFitBgStep,0,0,kZeroCopyFitBgStep,0,kZeroCopyFitBgY-sFitYOffset*kZeroCopyFitBgStep);
        programZeroCopyMotionColumns(0);
        emu_zeroCopyMotionEnabled=1;
    }
    REG_DISPCAPCNT = 0x00320000; // arm C in first physical VBlank
    emu_zeroCopyFitState = ZERO_COPY_FIT_INITIAL;
}

void GbaDisplayConfigurationService::SetupScaling(const DisplaySettings& displaySettings)
{
    // Keep D in LCDC for capture; C is the permanent sub-engine bitmap.
    // Capture and presentation never contend for the same bank.
    REG_DISPCAPCNT = 0;
    mem_setVramDMapping(MEM_VRAM_D_LCDC);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    // The 96 unused rows remain transparent (the capture copy only
    // writes 160). FOCUS Fit uses this guard outside the viewport.
    // This is a one-time startup clear, not an extra per-frame copy.
    for (unsigned i = 0; i < (256 * 256 / 2); ++i)
    {
        reinterpret_cast<vu32*>(0x06200000)[i] = 0;
    }

    _phaseLockMode = static_cast<GbaPhaseLockMode>(std::min<unsigned>(displaySettings.enablePhaseLock, 3));
    emu_phaseLockEnabled = 0;
    sPhaseLock.Reset();
    sVerticalPhaseLock.Reset();
    sStretchPhaseLock.Reset();
    sSampleCompleted = displaySettings.phaseLockSampleCompletedFrame;
    RestoreScaledViewport(displaySettings.scalingMode);

    // First physical VBlank arms the capture; later VBlanks present it.
    REG_DISPCAPCNT = 0x00330000; // 256x192, bank D, offset 0, source A
    emu_scaledCaptureDeadline = std::clamp<unsigned>(displaySettings.captureVBlankDeadline, 192, 220);
    emu_bitmapCaptureDeadline = std::min(
        std::clamp<unsigned>(displaySettings.captureVBlankDeadline, 192, 220),
        std::clamp<unsigned>(displaySettings.bitmapCaptureVBlankDeadline, 192, 220));
    emu_scaledCaptureEnabled = 1;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void GbaDisplayConfigurationService::RestoreScaledViewport(GbaScalingMode mode)
{
    const bool focus = _phaseLockMode == GbaPhaseLockMode::Focus &&
        (mode == GbaScalingMode::Fit || mode == GbaScalingMode::Stretch);
    const bool focusFit = focus && mode == GbaScalingMode::Fit;
    const bool focusStretch = focus && mode == GbaScalingMode::Stretch;
    const bool smoothFit = _phaseLockMode == GbaPhaseLockMode::Smooth && mode == GbaScalingMode::Fit;
    const bool seamless = smoothFit || (_phaseLockMode == GbaPhaseLockMode::Seamless &&
        (mode == GbaScalingMode::Fit || mode == GbaScalingMode::Stretch));
    auto geometry = gba_getScalingGeometry(mode, focus || seamless);
    const int centerTop=geometry.top;
    geometry.top=gba_alignedTop(centerTop,sAlignGameTop,mode);
    GFX_PLTT_BG_SUB[0] = 0;
    REG_BLDCNT_SUB = 0;
    REG_MOSAIC_SUB = 0;
    if (focus)
    {
        // Only the player-sized region uses the fixed phase; the rest
        // retains the camera-locked BG3 view. Both share VRAM C.
        const int y0 = focusFit ? GBA_FOCUS_FIT_Y0+geometry.top-centerTop : GBA_FOCUS_STRETCH_Y0;
        const int y1 = focusFit ? GBA_FOCUS_FIT_Y1+geometry.top-centerTop : GBA_FOCUS_STRETCH_Y1;
        gfx_setSubWindow0(GBA_FOCUS_X0, y0, GBA_FOCUS_X1, y1);
        gfx_setSubWindow1(GBA_FOCUS_X0, y0, GBA_FOCUS_X1, y1);
    }
    else if (geometry.width == 256)
    {
        gfx_setSubWindow0(0, geometry.top, 255, geometry.top + geometry.height);
        gfx_setSubWindow1(255, geometry.top, 0, geometry.top + geometry.height);
    }
    else
    {
        gfx_setSubWindow0(geometry.left, geometry.top,
                          geometry.left + geometry.width, geometry.top + geometry.height);
        gfx_setSubWindow1(geometry.left, geometry.top,
                          geometry.left + geometry.width, geometry.top + geometry.height);
    }
    const unsigned flags = (focus ? PHASE_X : 0u) |
        (focusFit ? PHASE_FIT_Y : 0u) |
        (focusStretch ? PHASE_STRETCH_Y : 0u);
    const unsigned changed = flags ^ emu_phaseLockEnabled;
    // Preserve horizontal phase when changing between Fit and Stretch.
    if (changed & PHASE_X) sPhaseLock.Reset();
    if (changed & PHASE_FIT_Y) sVerticalPhaseLock.Reset();
    if (changed & PHASE_STRETCH_Y) sStretchPhaseLock.Reset();
    emu_phaseLockEnabled = flags;

    REG_WININ_SUB = focus ? 0x0404 : (seamless ? 0x2C2C : 0x0808);
    REG_WINOUT_SUB = focus ? 8 : 0;
    REG_BG3CNT_SUB = 0x4084;
    const int xRef = geometry.ReferenceX() + (focus ? static_cast<int>(sPhaseLock.Reference()) : 0);
    if (seamless)
    {
        // Same complete source image in both layers. No camera anchor,
        // local rectangle, moving sampling phase, CPU resampling or DMA.
        auto refs = smoothFit ? gba_getSmoothFitReferences(sSmoothFitStrength) : gba_getSeamlessReferences(mode);
        refs.y0 -= (geometry.top-centerTop)*geometry.stepY;
        refs.y1 -= (geometry.top-centerTop)*geometry.stepY;
        setSubBg2BitmapAffine(geometry.stepX, geometry.stepY, refs.x0, refs.y0);
        gfx_setSubBg3Affine(geometry.stepX, 0, 0, geometry.stepY, refs.x1, refs.y1);
        *reinterpret_cast<vu16*>(0x04001052) = 0x0808; // equal alpha weights
        REG_BLDCNT_SUB = 0x0844; // BG2 first, BG3 second
        REG_DISPCNT_SUB = 0x00016C05;
    }
    else if (focusFit)
    {
        // Fixed central Y sampling; the X phase is identical in both
        // views. Outside the rectangle Y follows the camera.
        const int yRef = geometry.ReferenceY() + static_cast<int>(sVerticalPhaseLock.Reference());
        const int fixedY = geometry.ReferenceY() + static_cast<int>(gba_phaseReferenceY(GBA_FOCUS_FIT_PHASE));
        setSubBg2BitmapAffine(geometry.stepX, geometry.stepY, xRef, fixedY);
        gfx_setSubBg3Affine(geometry.stepX, 0, 0, geometry.stepY, xRef, yRef);
        REG_DISPCNT_SUB = 0x00016C05;
    }
    else if (focusStretch)
    {
        // Fixed central X sampling; the centered Y transform is
        // identical in both views and follows the camera.
        const int yRef = gba_stretchPhaseReferenceCentered(sStretchPhaseLock.Reference());
        setSubBg2BitmapAffine(geometry.stepX, geometry.stepY,
            gba_phaseReferenceX(GBA_FOCUS_STRETCH_PHASE), yRef);
        gfx_setSubBg3Affine(geometry.stepX, 0, 0, geometry.stepY, xRef, yRef);
        REG_DISPCNT_SUB = 0x00016C05;
    }
    else
    {
        gfx_setSubBg3Affine(geometry.stepX, 0, 0, geometry.stepY, xRef, geometry.ReferenceY());
        REG_DISPCNT_SUB = 0x00016804;
    }
}

void GbaDisplayConfigurationService::SetupGbaScreen(const DisplaySettings& displaySettings)
{
    if (displaySettings.gbaScreen == GbaScreen::Top)
    {
        if (displaySettings.UsesDisplayCapture())
            sys_setMainEngineToBottomScreen();
        else
            sys_setMainEngineToTopScreen();
        sysipc_setTopBacklight(true);
        sysipc_setBottomBacklight(false);
    }
    else
    {
        if (displaySettings.UsesDisplayCapture())
            sys_setMainEngineToTopScreen();
        else
            sys_setMainEngineToBottomScreen();
        sysipc_setTopBacklight(false);
        sysipc_setBottomBacklight(true);
    }

    gba_resetScaledFrame();
    sFrameObjOffset=0;
    sSmoothFitStrength=displaySettings.smoothFitStrength;
    sAlignGameTop=displaySettings.gbaScreen==GbaScreen::Top && displaySettings.alignGameTop;
    sFitYOffset=gba_alignedTop(kZeroCopyFitTop,sAlignGameTop,GbaScalingMode::Fit)-kZeroCopyFitTop;
    emu_scaledCaptureEnabled = 0;
    emu_zeroCopyFitState = ZERO_COPY_FIT_OFF;
    emu_zeroCopyMotionEnabled = 0;
    emu_phaseLockEnabled = 0;
    // Fit Off/Focus use the tested zero-copy renderer even with the
    // quick menu enabled. Preserve the old menu-enabled Seamless
    // fallback and all other existing modes. SMOOTH always uses the
    // existing copied-frame path, regardless of the bottom menu setting.
    if (displaySettings.scalingMode == GbaScalingMode::Fit &&
        displaySettings.gbaScreen == GbaScreen::Top &&
        displaySettings.enablePhaseLock != static_cast<unsigned>(GbaPhaseLockMode::Smooth) &&
        (!displaySettings.enableBottomMenu || displaySettings.enablePhaseLock != 2))
    {
        sFrameObjOffset=displaySettings.scaledFrame?4:0;
        SetupZeroCopyFit(displaySettings.enablePhaseLock == 1, displaySettings.enableCoherentFit);
        const bool coherent=displaySettings.enablePhaseLock==1 && displaySettings.enableCoherentFit;
        gba_setupScaledFrame(displaySettings,kZeroCopyFitTop+sFitYOffset+
            (coherent?kCoherentFitHeight:kZeroCopyFitHeight),true);
    }
    else if (displaySettings.UsesScaling())
    {
        SetupScaling(displaySettings);
        if(displaySettings.scalingMode==GbaScalingMode::Native)
            gba_setupScaledFrame(displaySettings,gba_alignedTop(16,sAlignGameTop,GbaScalingMode::Native)+160,false);
    }
    else
    {
        REG_DISPCAPCNT = 0x00360000;
        if (displaySettings.enableCenterAndMask)
        {
            SetupCenterAndMask(displaySettings);
        }
    }
}

void GbaDisplayConfigurationService::SetupColorCorrection(const DisplaySettings& displaySettings)
{
    const ColorProfile* colorSetting = cprof_getColorProfile(displaySettings.gbaColorCorrection);
    const auto gammaSetting = displaySettings.gbaDisplayGamma;

    if (colorSetting)
    {
        clut_initColorCorrection(colorSetting, gammaSetting);
    }
    else
    {
        clut_disableColorCorrection();
    }
}

void GbaDisplayConfigurationService::SetupGbaScreenBrightness(const DisplaySettings& displaySettings)
{
    if (displaySettings.UsesDisplayCapture())
    {
        REG_MASTER_BRIGHT = 0x8000 | 16;
        REG_MASTER_BRIGHT_SUB = 0x8000 | (16 - displaySettings.gbaScreenBrightness);
    }
    else
    {
        REG_MASTER_BRIGHT = 0x8000 | (16 - displaySettings.gbaScreenBrightness);
        REG_MASTER_BRIGHT_SUB = 0x8000 | 16;
    }
}

void GbaDisplayConfigurationService::ApplyDisplaySettings(const DisplaySettings& displaySettings)
{
    SetupGbaScreen(displaySettings);
    SetupColorCorrection(displaySettings);
    SetupGbaScreenBrightness(displaySettings);
}
