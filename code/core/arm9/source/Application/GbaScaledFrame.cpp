#include "common.h"
#include <memory>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/gfx/gfxWindow.h>
#include <libtwl/gfx/gfxOam.h>
#include "Emulator/ZeroCopyFitPolicy.h"
#include <libtwl/mem/memVram.h>
#include "Fat/File.h"
#include "GbaScaledFrame.h"
#include "ScaledFrameModel.h"

extern "C" volatile u32 emu_zeroCopyBgMode;

[[gnu::section(".ewram.text"), gnu::noinline]]
void gba_resetScaledFrame()
{
    emu_zeroCopyBgMode=ZERO_COPY_FIT_BG_MODE;
}

// Read only the lower-band rows of an 8-bit indexed full-screen BMP.
// No FAT calls from gameplay or menu input. On malformed/missing files
// use the built-in frame. Every BMP palette entry expands to opaque RGB555.
[[gnu::section(".ewram.text"), gnu::noinline]]
static bool loadFrame(const char* path,unsigned rows,u8* pixels,u16* palette)
{
    auto file=std::make_unique<File>();
    if(file->Open(path,FA_READ|FA_OPEN_EXISTING)!=FR_OK)return false;
    u8 h[54];
    if(!file->ReadExact(h,sizeof(h)) || !gba_frameBmpHeader(h,sizeof(h)))return false;
    const u32 offset=frameLe32(h+10);
    if(offset>file->GetSize() || file->GetSize()-offset<256u*192u)return false;
    if(file->Seek(54)!=FR_OK)return false;
    for(unsigned i=0;i<256;++i)
    {
        u8 p[4];
        if(!file->ReadExact(p,4))return false;
        palette[i]=gba_framePaletteColor(p);
    }
    if(file->Seek(offset)!=FR_OK)return false;
    for(unsigned i=0;i<rows;++i)
    {
        u8* p=pixels+(rows-i-1)*256;
        if(!file->ReadExact(p,256))return false;
    }
    return true;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void gba_setupScaledFrame(const DisplaySettings& settings,int bottom,bool zeroCopy)
{
    const unsigned rows=gba_frameRows(bottom);
    if(!settings.scaledFrame || !rows ||
        !gba_frameSupported(settings.scalingMode,settings.gbaScreen==GbaScreen::Top,zeroCopy))return;
    auto pixels=std::make_unique<u8[]>(kFrameCapacity);
    u16 palette[256]{};
    const char* path=settings.scalingMode==GbaScalingMode::Native?
        (settings.alignGameTop?"/_gba/frames/native-top.bmp":"/_gba/frames/native-center.bmp"):
        (settings.alignGameTop?"/_gba/frames/fit-top.bmp":"/_gba/frames/fit-center.bmp");
    if(settings.scaledFrame!=2 || !loadFrame(path,rows,pixels.get(),palette))
        gba_drawClassicFrame(pixels.get(),palette,rows);
    // Both capture banks leave 32 KiB unused after 256x192 RGB555.
    // Put the exact same opaque pixels at source row 192 in each.
    // H/I must remain LCDC: they hold BIOS and the SD ROM cache table.
    auto* c=reinterpret_cast<vu16*>((zeroCopy?0x06840000u:0x06200000u)+kFrameBankOffset);
    auto* d=reinterpret_cast<vu16*>(0x06860000u+kFrameBankOffset);
    for(unsigned i=0;i<kFrameCapacity;++i)
    {
        u16 word=0x8000|palette[pixels[i]];
        c[i]=word;
        if(zeroCopy)d[i]=word;
    }
    *reinterpret_cast<vu16*>(0x0400100C)=kFrameBgOnC;
    *reinterpret_cast<vu16*>(0x04001020)=256;
    *reinterpret_cast<vu16*>(0x04001022)=0;
    *reinterpret_cast<vu16*>(0x04001024)=0;
    *reinterpret_cast<vu16*>(0x04001026)=256;
    *reinterpret_cast<vu32*>(0x04001028)=0;
    *reinterpret_cast<vu32*>(0x0400102C)=static_cast<u32>(-bottom*256);
    if(zeroCopy)
    {
        // Game occupies WIN0. WIN1 exposes only the bottom strip; the
        // final column remains black (DS window end is exclusive).
        gfx_setSubWindow1(0,bottom,255,192);
        REG_WININ_SUB=0x1418;
        REG_WINOUT_SUB=0;
        // Four non-affine 64x32 sprites, first in OAM to guarantee they
        // render before any overhanging game sprite on bezel scanlines.
        // Matrix words (attr3) remain untouched. No overlap on game rows.
        for(unsigned i=0;i<4;++i)
        {
            GFX_OAM_SUB[4*i]=GFX_OAM_ATTR0_SHAPE_64_32|GFX_OAM_ATTR0_MODE_BITMAP|GFX_OAM_ATTR0_Y(bottom);
            GFX_OAM_SUB[4*i+1]=GFX_OAM_ATTR1_SIZE_64_32|GFX_OAM_ATTR1_X(i*64);
            GFX_OAM_SUB[4*i+2]=GFX_OAM_ATTR2_BMP_ALPHA(15)|GFX_OAM_ATTR2_VRAM_OFFS(768+i*8);
        }
        emu_zeroCopyBgMode=ZERO_COPY_FIT_BG_MODE|0x401; // BG2 + BG3, mode 5 on C only
    }
    else
    {
        REG_WINOUT_SUB=4;
        REG_DISPCNT_SUB=(REG_DISPCNT_SUB|0x401);
    }
}
