#include "common.h"
#include <string.h>
#include <stddef.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/mem/memExtern.h>
#include "Emulator/IoRegisters.h"
#include <libtwl/sys/sysPower.h>
#include "cp15.h"
#include "BottomMenuShared.h"
#include "BottomMenuStatus.h"
#include "SystemIpc.h"
#include "GbaBottomMenu.h"
#include "GbaPhaseLock.h"
#include "BottomMenuModel.h"
#include "GlobalMenuSettings.h"
#include "GbaColorCorrection/ColorLut.h"
#include "arm9Clock.h"

#pragma GCC optimize("Oz")

extern "C" volatile u32 emu_bottomMenuEnabled;
extern "C" volatile u32 emu_bottomMenuFifoActive;

// ARM7 updates only input. ARM9 updates only request, in a different line.
extern "C" {
[[gnu::section(".ewram.bss"), gnu::aligned(32)]] BottomMenuShared gba_bottomMenuShared;
// Dispatcher checks these with IRQs disabled. Bit 0: ongoing work;
// bit 1: menu visible (check status changes in addition to input).
[[gnu::section(".ewram.bss")]] volatile u32 emu_bottomMenuWorkFlags;
[[gnu::section(".ewram.bss")]] volatile u32 emu_bottomMenuLastInput;
[[gnu::section(".ewram.bss")]] volatile u32 emu_bottomMenuLastStatus;
}
static_assert(offsetof(BottomMenuShared, input) == 32 && offsetof(BottomMenuShared, status) == 36);
static GbaScalingMode sMode;
// Renderer selection is fixed for this launch. Switching capture-bank
// ownership mid-frame would invalidate the currently displayed image.
[[gnu::section(".ewram.bss")]] static GbaScalingMode sLaunchMode;
[[gnu::section(".ewram.bss")]] static GbaPhaseLockMode sPhaseMode, sLaunchPhase;
static unsigned sBrightness;
static bool sTouchConsumed;
static bool sOpen;
static bool sOpenRequested;
static bool sStaticMenu;
static bool sTouchEnabled;
[[gnu::section(".ewram.bss")]] static bool sButtonNavigation;
static unsigned sTouchFlags;
static unsigned sStatusWord;
static MenuAction sFocus;
static bool sIsDsi;
static bool sEnhancedClock;
static bool sConfirmExit;
static bool sExitPending;
static bool sExitSent;
// Store these out of VRAM A; no extra state is needed in tile gameplay.
[[gnu::section(".ewram.bss")]] static bool sFifoPriorityEnabled;
[[gnu::section(".ewram.bss")]] static bool sFifoPriorityHeld;
[[gnu::section(".ewram.bss")]] static u16 sFifoPreviousPriority;
[[gnu::section(".ewram.bss")]] static AdvancedPreferences sAdvanced;
[[gnu::section(".ewram.bss")]] static unsigned sAdvancedBase, sAdvancedPage, sAdvancedFocus;
[[gnu::section(".ewram.bss")]] static LayoutPreferences sLayout;
[[gnu::section(".ewram.bss")]] static bool sAlignTop, sLaunchAlignTop, sCoherent, sLaunchCoherent;
[[gnu::section(".ewram.bss")]] static unsigned sFrame, sLaunchFrame;
[[gnu::section(".ewram.bss")]] static unsigned sSmoothStrength, sLaunchSmoothStrength, sSmoothOverride;

// The original table remains active while a second one is built in
// bounded VBlank slices. No allocation/generation in the idle menu.
static GbaColorCorrection sColorActive;
static GbaColorCorrection sColorTarget;
static unsigned sColorGamma;
static unsigned sColorBuilt;
static u16* sActiveColorLut;
extern "C" u16 __dsi_color_lut[];

// Main RAM pixels feed the physical main-display FIFO. Keep VRAM C/D
// exclusively for the scaled game even while the menu is visible.
struct alignas(32) MenuSurface
{
    u32 pixels[256 * 192 / 2]; // packed 16-bit RGB pixels; DMA format unchanged
};
static MenuSurface* sSurface;
static_assert(sizeof(MenuSurface) <= 0x19000);
extern "C" u8 __dsi_menu_surface[];
// Only DMA pixels need uncached RAM. Keep logical maps in cached core RAM.
[[gnu::section(".ewram.bss")]] static u16 sMap[32 * 24], sPrevious[32 * 24];
[[gnu::section(".ewram.bss")]] static u32 sDirtyRows;
#ifdef GBAR3_TEST
extern "C" {
unsigned gba_menuTestLayoutBuilds, gba_menuTestPairsVisited;
const u16* gba_menuTestMap() { return sMap; }
}
#endif
// Bank B is unused by GBA tile modes 0-2. Modes 3-5 use it for
// the emulated bitmap, so we track validity and relinquish it first.
static unsigned sVramPixels;
static constexpr unsigned kFramePixels = 256 * 192;
static constexpr unsigned kStagePixels = 2048; // 4 KiB per VBlank
static vu32* const sVramBMainBg = reinterpret_cast<vu32*>(0x06040000);
static vu32* const sVramBLcdc = reinterpret_cast<vu32*>(0x06820000);

static constexpr u32 kMenuFifoDmaControl = 0xA6400004; // mode 4, repeat, 32bit, dst fixed, 4 words
static vu32* const sFifoDma = reinterpret_cast<vu32*>(0x040000B0); // physical ARM9 DMA0 (highest priority)

// Original compact 5x7 bitmap alphabet. Tile 0 is a blank, then A-Z, 0-9,
// plus and minus. Every glyph uses opaque foreground and background pixels.
[[gnu::section(".ewram")]] static constexpr u8 sGlyphs[][7] = {
    {0,0,0,0,0,0,0},
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14}, {7,2,2,2,18,18,12},
    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
    {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
    {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30},
    {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
    {0,4,4,31,4,4,0}, {0,0,0,31,0,0,0},
    {0,16,8,4,8,16,0}, {1,1,2,4,8,16,16},
    {0,4,4,0,4,4,0}, {4,4,4,4,4,0,4}, {14,17,1,2,4,0,4}, {0,0,0,0,0,0,4}
};

static constexpr unsigned kBatteryGlyphBase = 45;
// Four separated 2x5 charge bars in the same 16x7 icon.
[[gnu::section(".ewram")]] static constexpr u8 sBatteryGlyphs[][7] = {
    {0x7F,0x43,0x40,0x41,0x40,0x41,0x7F}, // unknown
    {0xFC,0x84,0x86,0x86,0x06,0x04,0xFC},
    {0x7F,0x40,0x40,0x40,0x40,0x40,0x7F}, // empty
    {0xFC,0x04,0x06,0x06,0x06,0x04,0xFC},
    {0x7F,0x70,0x70,0x70,0x70,0x70,0x7F}, // 1 bar
    {0xFC,0x04,0x06,0x06,0x06,0x04,0xFC},
    {0x7F,0x76,0x76,0x76,0x76,0x76,0x7F}, // 2 bars
    {0xFC,0x04,0x06,0x06,0x06,0x04,0xFC},
    {0x7F,0x76,0x76,0x76,0x76,0x76,0x7F}, // 3 bars
    {0xFC,0xC4,0xC6,0xC6,0xC6,0xC4,0xFC},
    {0x7F,0x76,0x76,0x76,0x76,0x76,0x7F}, // 4 bars
    {0xFC,0xDC,0xDE,0xDE,0xDE,0xDC,0xFC},
    {0x7F,0x41,0x43,0x47,0x41,0x43,0x7F}, // charging
    {0xFC,0x84,0x06,0xC6,0x86,0x04,0xFC},
};
static_assert(sizeof(sGlyphs)/sizeof(sGlyphs[0]) == kBatteryGlyphBase);

static unsigned glyphIndex(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
    if (c >= '0' && c <= '9') return c - '0' + 27;
    if (c == '+') return 37;
    if (c == '-') return 38;
    if (c == '>') return 39;
    if (c == '/') return 40;
    if (c == ':') return 41;
    if (c == '!') return 42;
    if (c == '?') return 43;
    if (c == '.') return 44;
    return 0;
}

static constexpr u16 rgb(unsigned r, unsigned g, unsigned b)
{
    return r | (g << 5) | (b << 10);
}

static constexpr u16 sColors[4][2] = {
    { rgb(1,1,1), rgb(27,27,27) },
    { rgb(3,3,3), rgb(27,27,27) },
    { rgb(21,2,3), rgb(31,31,31) },
    { rgb(5,5,5), rgb(29,29,29) }
};

// Expand two monochrome glyph nibbles to four aligned 32-bit RGB stores.
// 4 palettes x 16 patterns x 8 bytes = 512 bytes. No runtime pixel math
// or new DMA; the exact original colors and bit order are preserved.
struct GlyphNibble { u32 a,b; };
struct GlyphTable { GlyphNibble entry[4][16]; };
[[gnu::section(".ewram.bss")]] static GlyphTable sGlyphTable;
[[gnu::section(".ewram.text"), gnu::noinline]]
static void initGlyphTable()
{
    for (unsigned p=0;p<4;++p)
        for (unsigned n=0;n<16;++n)
            sGlyphTable.entry[p][n] = {
                u32(sColors[p][(n>>3)&1]) | (u32(sColors[p][(n>>2)&1]) << 16),
                u32(sColors[p][(n>>1)&1]) | (u32(sColors[p][n&1]) << 16)};
}
static_assert(sizeof(sGlyphTable)==512);

[[gnu::section(".ewram.text"), gnu::noinline]]
static void paintMenu()
{
    const unsigned rows = sDirtyRows;
    if (!rows) return;
    sDirtyRows = 0;
    bool dirty = false;
    // Traverse only touched rows, still compare each pair before writing.
    // The two tile halves share a 32-byte cache line on each scanline.
    for (unsigned row=0; row<24; ++row)
    {
        if (!(rows & (1u<<row))) continue;
        for (unsigned pair=row*32; pair<(row+1)*32; pair+=2)
        {
#ifdef GBAR3_TEST
            ++gba_menuTestPairsVisited;
#endif
            bool pairDirty = false;
            for (unsigned i=pair; i<pair+2; ++i)
            {
                const u16 entry = sMap[i];
                if (entry == sPrevious[i]) continue;
                sPrevious[i] = entry;
                pairDirty = true;
                const unsigned glyphId = entry & 0x3FF;
                const bool battery = glyphId >= kBatteryGlyphBase;
                const u8* glyph = battery ? sBatteryGlyphs[glyphId-kBatteryGlyphBase] : sGlyphs[glyphId];
                const auto* lut = sGlyphTable.entry[entry >> 12];
                u32* dst = sSurface->pixels + row*8*128+(i%32)*4;
                for (unsigned y=0;y<8;++y)
                {
                    const int glyphY = i<64 ? static_cast<int>(y+row*8)-4 : static_cast<int>(y);
                    const unsigned bits = glyphY>=0 && glyphY<7 ?
                        static_cast<unsigned>(glyph[glyphY]) << (battery ? 0 : 2) : 0;
                    const auto left=lut[bits>>4], right=lut[bits&15];
                    dst[0]=left.a; dst[1]=left.b;
                    dst[2]=right.a; dst[3]=right.b;
                    if (sStaticMenu)
                    {
                        vu32* vram=sVramBLcdc+(dst-sSurface->pixels);
                        vram[0]=left.a; vram[1]=left.b;
                        vram[2]=right.a; vram[3]=right.b;
                    }
                    dst+=128;
                }
            }
            if (!pairDirty) continue;
            dirty = true;
            if (sStaticMenu)
            {
                const uintptr_t base=reinterpret_cast<uintptr_t>(sVramBLcdc)+
                    row*8*256*sizeof(u16)+(pair%32)*8*sizeof(u16);
                for (unsigned y=0;y<8;++y)
                    dc_flushRange(reinterpret_cast<const void*>(base+y*256*sizeof(u16)),32);
            }
        }
    }
    if (dirty)
    {
        if (!sStaticMenu && !sOpen)
            dc_flushRange(sSurface->pixels,sizeof(sSurface->pixels));
        dc_drainWriteBuffer();
    }
}

#ifdef GBAR3_TEST
extern "C" bool gba_menuTestRasterMatches()
{
    for (unsigned i=0;i<32*24;++i)
    {
        const u16 entry=sPrevious[i];
        const unsigned glyphId=entry&0x3ff;
        const bool battery=glyphId>=kBatteryGlyphBase;
        const u8* glyph=battery ? sBatteryGlyphs[glyphId-kBatteryGlyphBase] : sGlyphs[glyphId];
        const u16* colors=sColors[entry>>12];
        for(unsigned y=0;y<8;++y)
        {
            const int glyphY=i<64 ? static_cast<int>(y+(i/32)*8)-4 : static_cast<int>(y);
            const unsigned bits=glyphY>=0 && glyphY<7 ? unsigned(glyph[glyphY])<<(battery?0:2) : 0;
            for(unsigned x=0;x<8;++x)
            {
                const unsigned pixel=((i/32)*8+y)*256+(i%32)*8+x;
                const u16 actual=u16(sSurface->pixels[pixel/2] >> ((pixel&1)*16));
                if (actual!=colors[(bits>>(7-x))&1]) return false;
            }
        }
    }
    return true;
}
#endif

// The main-memory FIFO has a tight feed deadline. Give ARM9 priority
// for the visible bitmap-menu session only. Never change the bus mode or
// cartridge ownership, and restore the actual previous priority bit.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void acquireFifoPriority()
{
    if (!sFifoPriorityEnabled || sFifoPriorityHeld) return;
    sFifoPreviousPriority = REG_EXMEMCNT & EXMEMCNT_MAIN_MEM_PRIO_ARM7;
    mem_setMainMemoryPriority(EXMEMCNT_MAIN_MEM_PRIO_ARM9);
    sFifoPriorityHeld = true;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void releaseFifoPriority()
{
    if (!sFifoPriorityHeld) return;
    mem_setMainMemoryPriority(sFifoPreviousPriority);
    sFifoPriorityHeld = false;
}

// Never disable a foreign DMA: confirm control, source, and destination.
static bool ownsFifoDma()
{
    return sFifoDma[2] == kMenuFifoDmaControl &&
        sFifoDma[0] == static_cast<u32>(reinterpret_cast<uintptr_t>(sSurface->pixels)) &&
        sFifoDma[1] == 0x04000068;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static bool armMenuFifo()
{
    const unsigned line = *reinterpret_cast<vu16*>(0x04000006);
    if (line < 192 || line > 250) return false;
    if (sFifoDma[2] & 0x80000000u)
    {
        if (!ownsFifoDma()) return false;
        // Explicitly reload the internal source pointer even if hardware
        // has left our repeat DMA enabled. Only do so during physical VBlank.
        sFifoDma[2] = 0;
    }
    sFifoDma[0] = static_cast<u32>(reinterpret_cast<uintptr_t>(sSurface->pixels));
    sFifoDma[1] = 0x04000068;
    sFifoDma[2] = kMenuFifoDmaControl;
    return true;
}

extern "C" [[gnu::section(".ewram.text")]] void gba_bottomMenuArmVBlank()
{
    if (sOpen && !sStaticMenu) armMenuFifo();
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, unsigned pal)
{
    sDirtyRows |= ((1u << h) - 1u) << y;
    for (unsigned j = y; j < y + h; ++j)
        for (unsigned i = x; i < x + w; ++i)
            sMap[j * 32 + i] = pal << 12;
}
static void print(unsigned x, unsigned y, const char* str, unsigned pal)
{
    sDirtyRows |= 1u << y;
    while (*str && x < 32)
        sMap[y * 32 + x++] = glyphIndex(*str++) | (pal << 12);
}

// Each adjustment row shares the same label, two 32+ px touch buttons
// and a 13-character value field. Keep status text local to its row.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawAdjustRow(unsigned row, const char* label, const char* value)
{
    fill(1,row,30,3,1);
    print(2,row+1,label,1);
    fill(9,row,4,3,3); print(11,row+1,"-",3);
    print(13 + (13 - strlen(value)) / 2,row+1,value,1);
    fill(26,row,5,3,3); print(28,row+1,"+",3);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawColorStatus()
{
    fill(13,kColorRow+2,13,1,1);
    if (!sStaticMenu)
        print(15,kColorRow+2,"TILE ONLY",1);
    else if (sColorTarget != sColorActive)
    {
        char progress[] = "APPLY 0/8";
        progress[6] = static_cast<char>('0' + sColorBuilt / (COLOR_LUT_SIZE / 8));
        print(15,kColorRow+2,progress,2);
    }
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawStatusBar()
{
    fill(0,0,32,2,3);
    // Production title bar: diagnostics hidden except actionable errors.
    char time[] = "--:--";
    const unsigned clockCode = menuClockCode(sStatusWord);
    if (clockCode)
    {
        const unsigned minutes = clockCode - 1;
        const unsigned hour = minutes / 60, minute = minutes % 60;
        time[0] = '0' + hour / 10;
        time[1] = '0' + hour % 10;
        time[3] = '0' + minute / 10;
        time[4] = '0' + minute % 10;
    }
    for (unsigned row = 0; row < 2; ++row)
    {
        print(0,row,"GBARUNNER3",3);
        if (sTouchFlags & MENU_INPUT_TOUCH_CAL_BAD)
            print(14,row,"TCH ERR",3);
        if (gba_bottomMenuShared.options & MENU_STATUS_EXTRAS)
        {
            print(24,row,time,3);
            const unsigned base = kBatteryGlyphBase + menuBatteryCode(sStatusWord) * 2;
            sMap[row * 32 + 30] = (3 << 12) | base;
            sMap[row * 32 + 31] = (3 << 12) | (base + 1);
        }
    }
}

[[gnu::always_inline]] static inline bool buttonNavigationAllowed()
{
    return sButtonNavigation || !sTouchEnabled || (sTouchFlags & MENU_INPUT_TOUCH_CAL_BAD);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawFooter()
{
    fill(0,23,32,1,3);
    print(7,23,buttonNavigationAllowed() ? "Y SELECT  X APPLY" : "TOUCH  X CLOSE",3);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawActionButtons(const char* left, const char* right)
{
    fill(kMenuActionXLeft,kMenuActionRow,kMenuActionWidth,kMenuActionHeight,1);
    fill(kMenuActionXRight,kMenuActionRow,kMenuActionWidth,kMenuActionHeight,2);
    print(kMenuActionXLeft + (kMenuActionWidth - strlen(left)) / 2,kMenuActionLabelRow,left,1);
    print(kMenuActionXRight + (kMenuActionWidth - strlen(right)) / 2,kMenuActionLabelRow,right,2);
}

static bool smoothStrengthAvailable()
{
    return sMode==GbaScalingMode::Fit && sPhaseMode==GbaPhaseLockMode::Smooth;
}

// Three settings pages, no live diagnostic polling or counter rendering.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawAdvanced()
{
    static constexpr char labels[12][19] = {
        "MENU TOUCH", "TOUCH WAKE", "CLOCK / BATTERY", "", "", "",
        "JIT", "ROM I-CACHE", "WRAM I-CACHE", "EWRAM D-CACHE",
        "IWRAM D-CACHE", "SKIP BIOS INTRO"
    };
    print(2,2,sAdvancedPage==0 ? "SCALING - EXPERIMENTAL" :
        sAdvancedPage==1 ? "PREFERENCES" : "PERFORMANCE",0);
    print(2,3,"NEXT LAUNCH",0);
    const unsigned flags=sAdvanced.Effective(sAdvancedBase);
    for(unsigned i=0;i<advancedRows(sAdvancedPage);++i)
    {
        const unsigned row=5+i*2;
        const char* name;
        const char* value;
        if(sAdvancedPage==0)
        {
            name=i==0?"SCALE":i==1?"ANTI-SHIMMER":i==2?"COHERENT FIT":i==3?"ALIGNMENT":i==4?"FRAME":"SMOOTH STRENGTH";
            value=i==0?(sMode==GbaScalingMode::Native?"NATIVE":sMode==GbaScalingMode::Fit?"FIT":"STRETCH"):
                i==1?(sPhaseMode==GbaPhaseLockMode::Off?"OFF":sPhaseMode==GbaPhaseLockMode::Focus?"FOCUS":sPhaseMode==GbaPhaseLockMode::Smooth?"SMOOTH":"SEAMLESS"):
                i==2?(sCoherent?"ON":"OFF"):i==3?(sAlignTop?"TOP":"CENTER"):
                i==4?(sFrame==0?"NONE":sFrame==1?"CLASSIC":"CUSTOM"):
                !smoothStrengthAvailable()?"N/A":sSmoothStrength==1?"LIGHT":sSmoothStrength==2?"BALANCED":"STRONG";
        }
        else
        {
            const unsigned flag=advancedFlag(sAdvancedPage,i);
            name=labels[flag];value=flags&(1u<<flag)?"ON":"OFF";
        }
        fill(1,row,30,2,1);
        print(2,row,name,1);
        const unsigned valuePal=sAdvancedPage==0 && i==5 && !smoothStrengthAvailable()?1:2;
        fill(21,row,10,2,valuePal);
        print(22,row,value,valuePal);
        if(buttonNavigationAllowed() && sAdvancedFocus==i) print(1,row,">",2);
    }
    if(sAdvancedPage==0)
    {
        print(2,17,sPhaseMode==GbaPhaseLockMode::Smooth?"SMOOTH: FIT ONLY, NO FRAME":"COHERENT: FIT + FOCUS ONLY",0);
    }
    const char* buttons[]={"BACK","RESET","NEXT"};
    for(unsigned i=0;i<3;++i)
    {
        const unsigned x=1+i*10,pal=buttonNavigationAllowed() && sAdvancedFocus==i+kAdvBack?2:1;
        fill(x,19,10,3,pal);
        print(x+(10-strlen(buttons[i]))/2,20,buttons[i],pal);
        if(pal==2) print(x,20,">",2);
    }
    drawFooter();
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawBrightnessValue()
{
    char bright[3]={static_cast<char>('0'+sBrightness/10),static_cast<char>('0'+sBrightness%10),0};
    const char* value=sBrightness<10 ? bright+1 : bright;
    fill(13,kBrightRow+1,13,1,1);
    print(13+(13-strlen(value))/2,kBrightRow+1,value,1);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawColorValue()
{
    const char* value=menuColorName(sColorTarget);
    fill(13,kColorRow+1,13,1,1);
    print(13+(13-strlen(value))/2,kColorRow+1,value,1);
    drawColorStatus();
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawClockValue()
{
    fill(21,kClockRow+1,10,1,2);
    print(22,kClockRow+1,sEnhancedClock ? "134 MHZ" : "67 MHZ",2);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void drawMenu()
{
#ifdef GBAR3_TEST
    ++gba_menuTestLayoutBuilds;
#endif
    fill(0,0,32,24,0);
    drawStatusBar();
    if (globalMenuSavePending()) print(13,2,"SAVING",0);
    else if (globalMenuSaveError()) print(12,2,"SAVE ERR",2);
    if (sExitPending)
    {
        print(3,8,"EXIT REQUESTED",0);
        print(3,10,"WAITING FOR SAVE",0);
        print(3,12,"DO NOT POWER OFF",0);
        return;
    }
    if (sAdvancedPage != kAdvancedNoPage) { drawAdvanced(); return; }
    if (sConfirmExit)
    {
        print(4,6,"EXIT AND RESTART DSI",0);
        print(4,9,"SAVE IN GAME FIRST",0);
        print(4,11,"UNSAVED PROGRESS LOST",0);
        drawActionButtons("CANCEL","EXIT");
        if (buttonNavigationAllowed())
            print(sFocus == MenuAction::Confirm ? kMenuActionXRight : kMenuActionXLeft,kMenuActionLabelRow,">",2);
        drawFooter();
        return;
    }
    const bool changed=sAlignTop!=sLaunchAlignTop || sFrame!=sLaunchFrame ||
        sMode!=sLaunchMode || sPhaseMode!=sLaunchPhase || sCoherent!=sLaunchCoherent || sSmoothStrength!=sLaunchSmoothStrength;
    if(changed && !globalMenuSavePending() && !globalMenuSaveError())
        print(1,2,"RELAUNCH TO APPLY",2);

    char bright[3] = {static_cast<char>('0' + sBrightness / 10),
                      static_cast<char>('0' + sBrightness % 10),0};
    drawAdjustRow(kBrightRow,"BRIGHT",sBrightness < 10 ? bright+1 : bright);
    drawAdjustRow(kColorRow,"COLOR",menuColorName(sColorTarget));
    drawColorStatus();

    if (sIsDsi)
    {
        fill(1,kClockRow,30,3,1);
        print(2,kClockRow+1,"CPU CLOCK",1);
        fill(21,kClockRow,10,3,2);
        drawClockValue();
        fill(1,kAdvancedRow,30,3,3);
        print(12,kAdvancedRow+1,"ADVANCED",3);
        drawActionButtons("EXIT","RESUME");
    }
    else
    {
        fill(1,kMenuActionRow,30,kMenuActionHeight,2);
        print(13,kMenuActionLabelRow,"RESUME",2);
    }
    print(6,16,"ENHANCED BY WIR3SHARK",0);
    print(7,17,"ORIGINAL BY GERICOM",0);
    drawFooter();
    // Button fallback focus stays within the live controls and navigation.
    static constexpr u8 focusX[] = {0,9,26,9,26,1,1,kMenuActionXLeft,kMenuActionXRight};
    static constexpr u8 focusY[] = {0,kBrightRow+1,kBrightRow+1,kColorRow+1,kColorRow+1,
        kClockRow+1,kAdvancedRow+1,kMenuActionLabelRow,kMenuActionLabelRow};
    if (!buttonNavigationAllowed()) return;
    const unsigned fIndex = static_cast<unsigned>(sFocus);
    if (fIndex >= 1 && fIndex <= static_cast<unsigned>(MenuAction::Resume))
        print(sFocus == MenuAction::Resume && !sIsDsi ? 1 : focusX[fIndex], focusY[fIndex], ">", 2);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void requestMenu(unsigned request)
{
    gba_bottomMenuShared.request = request |
        ((request == MENU_REQUEST_LIGHT && sTouchEnabled) ? MENU_REQUEST_TOUCH : 0) |
        ((request == MENU_REQUEST_LIGHT && sStaticMenu && (gba_bottomMenuShared.options & MENU_STATUS_EXTRAS)) ?
            MENU_REQUEST_STATUS_REFRESH : 0);
    dc_flushRange(&gba_bottomMenuShared.request, 32);
    dc_drainWriteBuffer();
}

// Stage a one-time copy while B is still mapped to main BG. By copying
// only 4 KiB per VBlank, a bitmap-to-tile transition never causes an
// additional 96 KiB DMA stall. No work at all when the menu is idle.
[[gnu::section(".ewram.text"), gnu::noinline]]
static bool prepareVramMenu()
{
    if (sVramPixels == kFramePixels) return true;
    const unsigned line = *reinterpret_cast<vu16*>(0x04000006);
    if (line < 192 || line > 244) return false;
    // Slower clock / late game-capture copy: make progress without taking
    // a full 4 KiB chunk close to active scanout.
    unsigned end = sVramPixels + (line <= 230 ? kStagePixels : kStagePixels / 4);
    if (end > kFramePixels) end = kFramePixels;
    for (; sVramPixels < end; sVramPixels += 2)
        sVramBMainBg[sVramPixels/2] = sSurface->pixels[sVramPixels/2];
    dc_drainWriteBuffer();
    return sVramPixels == kFramePixels;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void openMenu()
{
    // The guest register is authoritative: its mode-3/4/5 write handler
    // relies on bank B. Never take that bank away from a bitmap game.
    const bool tileMode = (emu_ioRegisters[0] & 7) <= 2;
    if (tileMode)
    {
        if (!prepareVramMenu()) return;
        // Discard any stale cache lines from the LCDC alias before mapping.
        dc_invalidateRange(const_cast<u32*>(sVramBLcdc), sizeof(sSurface->pixels));
        mem_setVramBMapping(MEM_VRAM_AB_LCDC);
        sStaticMenu = true;
    }
    else
    {
        // Keep the existing FIFO transfer parameters. Change only
        // arbitration; if a foreign DMA blocks opening, preserve the
        // original priority and leave the game alone.
        if (!armMenuFifo()) return;
        acquireFifoPriority();
    }
    sOpenRequested = false;
    // The main engine still renders the GBA for capture A. The top stays
    // on the scaled sub engine; only the bottom LCD output selector changes.
    REG_MASTER_BRIGHT = 0;
    REG_DISPCNT = (REG_DISPCNT & ~0xF0000u) | (sStaticMenu ? 0x60000u : 0x30000u);
    sFocus = MenuAction::Resume;
    sConfirmExit = false;
    sAdvancedPage = kAdvancedNoPage;
    drawMenu();
    requestMenu(MENU_REQUEST_LIGHT);
    sOpen = true;
    emu_bottomMenuFifoActive = !sStaticMenu;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void stageMenuSettings()
{
    globalMenuStage({
        static_cast<u32>(sMode),
        static_cast<u32>(sPhaseMode),
        sBrightness, static_cast<u32>(sColorActive), static_cast<u32>(!sEnhancedClock)}, sAdvanced, sLayout, sSmoothOverride);
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void closeMenu()
{
    emu_bottomMenuFifoActive = 0;
    REG_MASTER_BRIGHT = 0x8010;
    REG_DISPCNT = (REG_DISPCNT & ~0xF0000u) | 0x10000u;
    if (sStaticMenu)
    {
        // All dirty LCDC cache lines were flushed by paintMenu.
        mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_40000);
        sStaticMenu = false;
    }
    else
    {
        if (ownsFifoDma()) sFifoDma[2] = 0;
        releaseFifoPriority();
    }
    stageMenuSettings();
    // Guest mode-change handler can close outside VBlank. Keep one poll
    // armed so a pending persistence commit cannot be lost.
    emu_bottomMenuWorkFlags = 1;
    requestMenu(sExitSent ? MENU_REQUEST_EXIT : 0);
    sOpen = false;
    sOpenRequested = false;
    // A half-built inactive table must never become active after closing.
    sColorTarget = sColorActive;
    sColorBuilt = 0;
}

// Called before the guest's bitmap-mode handler can write to bank B.
// Do not leave a game in a mode where its required VRAM is mapped away.
extern "C" [[gnu::section(".ewram.text")]] void gba_bottomMenuBeforeBitmapMode()
{
    sVramPixels = 0;
    sOpenRequested = false;
    if (sStaticMenu) closeMenu();
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void handleAdvanced(unsigned action)
{
    if(action==kAdvBack)
    {
        sAdvancedPage=kAdvancedNoPage;
        sFocus=MenuAction::Advanced;
    }
    else if(action==kAdvReset)
    {
        // Clear advanced overrides only, not the layout selections.
        sAdvanced={};
    }
    else if(action==kAdvNext)
    {
        sAdvancedPage=(sAdvancedPage+1)%kAdvancedPages;
        sAdvancedFocus=kAdvBack;
    }
    else if(action<advancedRows(sAdvancedPage))
    {
        if(sAdvancedPage==0)
        {
            if(action==0) sMode=nextMenuScale(sMode);
            else if(action==1) sPhaseMode=gba_nextPhaseLockMode(sPhaseMode);
            else if(action==2) {sCoherent=!sCoherent;sLayout.mask|=LayoutCoherent;sLayout.coherent=sCoherent;}
            else if(action==3) {sAlignTop=!sAlignTop;sLayout.mask|=LayoutAlign;sLayout.align=sAlignTop;}
            else if(action==4) {sFrame=(sFrame+1)%3;sLayout.mask|=LayoutFrame;sLayout.frame=sFrame;}
            else if(smoothStrengthAvailable())
            {
                sSmoothStrength=sSmoothStrength%3+1;
                sSmoothOverride=sSmoothStrength;
            }
            else return;
        }
        else sAdvanced.Toggle(advancedFlag(sAdvancedPage,action),sAdvancedBase);
    }
    else return;
    drawMenu();
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void handleAction(MenuAction action)
{
    if (action == MenuAction::Advanced)
    {
        sAdvancedPage = 0;
        sAdvancedFocus = kAdvBack;
        drawMenu();
        return;
    }
    switch (action)
    {
        case MenuAction::Darker:
        case MenuAction::Brighter:
            if (sBrightness == menuBrightness(sBrightness, action)) return;
            sBrightness = menuBrightness(sBrightness, action);
            REG_MASTER_BRIGHT_SUB = 0x8000 | (16 - sBrightness);
            break;
        case MenuAction::ColorPrevious:
        case MenuAction::ColorNext:
            // The FIFO fallback still has tight display bandwidth.
            if (!sStaticMenu) return;
            sColorTarget = nextMenuColorProfile(sColorTarget, action);
            sColorBuilt = 0;
            break;
        case MenuAction::Clock:
            if (!sIsDsi) return;
            sEnhancedClock = !sEnhancedClock;
            scfg_setArm9Clock(sEnhancedClock ? ScfgArm9Clock::Twl134MHz : ScfgArm9Clock::Nitro67MHz);
            break;
        case MenuAction::Exit:
            if (sIsDsi) { sConfirmExit = true; sFocus = MenuAction::Cancel; }
            break;
        case MenuAction::Cancel: sConfirmExit = false; sFocus = MenuAction::Resume; break;
        case MenuAction::Confirm:
            if (!sConfirmExit || !sIsDsi) return;
            sExitPending = true;
            stageMenuSettings();
            break;
        case MenuAction::Resume: closeMenu(); return;
        default: return;
    }
    if (!buttonNavigationAllowed())
    {
        switch(action)
        {
            case MenuAction::Darker: case MenuAction::Brighter:
                drawBrightnessValue(); return;
            case MenuAction::ColorPrevious: case MenuAction::ColorNext:
                drawColorValue(); return;
            case MenuAction::Clock:
                drawClockValue(); return;
            default: break;
        }
    }
    drawMenu();
}

[[gnu::section(".ewram.text"), gnu::noinline]]
void gba_initializeBottomMenu(const DisplaySettings& settings, bool isDsi, bool forceDSClock, uint32_t advancedBase)
{
    // Opt-in. The native/original center-and-mask path is untouched.
    if (!settings.enableBottomMenu || settings.gbaScreen != GbaScreen::Top ||
        !settings.UsesScaling())
        return;
    // DSi mode alone does not guarantee 16 MiB mapping. In 4 MiB mode
    // 0x02600000 would mirror ordinary RAM: never use it in that mode.
    if (!isDsi || (*reinterpret_cast<vu32*>(0x04004008) & 0xC000u) < 0x8000u)
        return;
    sSurface = reinterpret_cast<MenuSurface*>(__dsi_menu_surface);
    memset(sPrevious, 0xFF, sizeof(sPrevious));
    initGlyphTable();
    sIsDsi = isDsi;
    sAdvancedBase = advancedBase;
    sAdvanced = visibleAdvanced(globalMenuGetAdvanced());
    sLayout=globalMenuGetLayout();
    sAlignTop=sLaunchAlignTop=settings.alignGameTop;
    sFrame=sLaunchFrame=settings.scaledFrame;
    sCoherent=sLaunchCoherent=settings.enableCoherentFit;
    sSmoothOverride=globalMenuGetSmoothStrength();
    sSmoothStrength=sLaunchSmoothStrength=settings.smoothFitStrength;
    sAdvancedPage = kAdvancedNoPage;
    sFifoPriorityEnabled = settings.enableBitmapMenuArm9Priority;
    sTouchEnabled = settings.enableBottomMenuTouch;
    sButtonNavigation = settings.enableBottomMenuButtonNavigation;
    gba_bottomMenuShared.options = (settings.enableBottomMenuStatusExtras ? MENU_STATUS_EXTRAS : 0) |
        (sTouchEnabled && settings.enableBottomMenuTouchWake ? MENU_OPTION_TOUCH_WAKE : 0);
    sEnhancedClock = !forceDSClock;
    sMode = sLaunchMode = settings.scalingMode;
    sPhaseMode = sLaunchPhase = static_cast<GbaPhaseLockMode>(settings.enablePhaseLock);
    sBrightness = settings.gbaScreenBrightness;
    sColorActive = sColorTarget = settings.gbaColorCorrection;
    sColorGamma = settings.gbaDisplayGamma;
    sActiveColorLut = gColorLut;
    sColorBuilt = 0;
    sFocus = MenuAction::Resume;
    // Render the initial image before entering the emulation loop.
    drawMenu();
    paintMenu();
    gba_bottomMenuShared.request = 0;
    gba_bottomMenuShared.input = 0;
    gba_bottomMenuShared.status = 0;
    emu_bottomMenuWorkFlags = 0;
    emu_bottomMenuLastInput = 0;
    emu_bottomMenuLastStatus = 0;
    gba_bottomMenuShared.audioPeak = gba_bottomMenuShared.audioLate = gba_bottomMenuShared.diagnosticsSequence = gba_bottomMenuShared.pcmGapTicks = 0;
    emu_bottomMenuFifoActive = 0;
    dc_flushRange(&gba_bottomMenuShared, sizeof(gba_bottomMenuShared));
    dc_drainWriteBuffer();
    sysipc_registerBottomMenu(&gba_bottomMenuShared);
    emu_bottomMenuEnabled = 1;
}

[[gnu::section(".ewram.text"), gnu::noinline]]
static void updateMenuInput()
{
    dc_invalidateLine(&gba_bottomMenuShared.input);
    asm volatile("" ::: "memory");
    const unsigned input = *reinterpret_cast<volatile unsigned*>(&gba_bottomMenuShared.input);
    const unsigned pressed = input & ~emu_bottomMenuLastInput;
    emu_bottomMenuLastInput = input;
    const unsigned rawStatus = *reinterpret_cast<volatile unsigned*>(&gba_bottomMenuShared.status);
    emu_bottomMenuLastStatus = rawStatus;
    if (!(input & MENU_INPUT_PEN))
        sTouchConsumed = false;
    if (sExitPending)
        return;
    if (!sOpen)
    {
        if (pressed & MENU_INPUT_X)
            sOpenRequested = !sOpenRequested;
        // A wake tap is consumed before the menu becomes interactive. Do
        // not re-open from a held Resume tap, or apply a setting on wake.
        if ((gba_bottomMenuShared.options & MENU_OPTION_TOUCH_WAKE) && (input & MENU_INPUT_PEN))
        {
            sTouchConsumed = true;
            if (pressed & MENU_INPUT_PEN)
                sOpenRequested = true;
        }
        if (sOpenRequested)
        {
            // No status processing at all while hidden. Latch the freshest
            // published header only when opening or staging the menu.
            sTouchFlags = sTouchEnabled ? input & MENU_INPUT_TOUCH_CAL_BAD : 0;
            sStatusWord = gba_bottomMenuShared.options & MENU_STATUS_EXTRAS ?
                rawStatus : 0;
            openMenu();
        }
        return;
    }
    const unsigned touchFlags = sTouchEnabled ? input & MENU_INPUT_TOUCH_CAL_BAD : 0;
    const unsigned status = gba_bottomMenuShared.options & MENU_STATUS_EXTRAS ?
        rawStatus : 0;
    const bool headerChanged = touchFlags != sTouchFlags || (sStaticMenu && status != sStatusWord);
    const bool oldNavigation = buttonNavigationAllowed();
    sTouchFlags = touchFlags;
    sStatusWord = status;
    if (oldNavigation != buttonNavigationAllowed()) drawMenu();
    else if (headerChanged) drawStatusBar();

    // X+Y is a quick escape from any focus; do not confirm exit with a chord.
    if ((input & (MENU_INPUT_X | MENU_INPUT_Y)) == (MENU_INPUT_X | MENU_INPUT_Y) &&
        (pressed & (MENU_INPUT_X | MENU_INPUT_Y)))
    {
        if (sAdvancedPage != kAdvancedNoPage)
            handleAdvanced(kAdvBack);
        else if (sConfirmExit)
            handleAction(MenuAction::Cancel);
        else
            closeMenu();
        return;
    }
    // In touch-first mode X is a true toggle, including Advanced and
    // unconfirmed Exit. Do not activate the selected item or redraw.
    // Retain X=Apply only for explicitly enabled / necessary fallback.
    if (!buttonNavigationAllowed() && (pressed & MENU_INPUT_X))
    {
        closeMenu();
        return;
    }
    if (sAdvancedPage != kAdvancedNoPage)
    {
        if (buttonNavigationAllowed() && (pressed & MENU_INPUT_Y))
        {
            sAdvancedFocus = nextAdvancedFocus(sAdvancedPage,sAdvancedFocus);
            drawMenu();
        }
        else if (buttonNavigationAllowed() && (pressed & MENU_INPUT_X))
            handleAdvanced(sAdvancedFocus);
        else if (sTouchEnabled && (input & MENU_INPUT_PEN) &&
            (input & MENU_INPUT_COORDS) && !sTouchConsumed)
        {
            sTouchConsumed = true;
            const unsigned action = advancedHit(sAdvancedPage,(input >> 8) & 255,(input >> 16) & 255);
            if (action != kAdvNone) { sAdvancedFocus = action; handleAdvanced(action); }
        }
        return;
    }
    if (buttonNavigationAllowed() && (pressed & MENU_INPUT_Y))
    {
        sFocus = nextMenuFocus(sFocus, sIsDsi, sConfirmExit);
        drawMenu();
        return;
    }
    if (buttonNavigationAllowed() && (pressed & MENU_INPUT_X))
    {
        handleAction(sFocus);
        return;
    }
    if (sTouchEnabled && (input & MENU_INPUT_PEN) && (input & MENU_INPUT_COORDS) && !sTouchConsumed)
    {
        sTouchConsumed = true;
        handleAction(menuHit((input >> 8) & 255, (input >> 16) & 255, sIsDsi, sConfirmExit));
    }
}

// Build in short batches after the capture and menu input work. The
// inactive LUT is either the original VRAM A table or the reserved
// 64 KiB DSi table, never the table currently used by the guest.
[[gnu::section(".ewram.text"), gnu::noinline]]
static void advanceColorLut()
{
    if (!sStaticMenu || sConfirmExit || sExitPending || sAdvancedPage != kAdvancedNoPage || sColorTarget == sColorActive)
        return;
    const auto* line = reinterpret_cast<vu16*>(0x04000006);
    u16* target = sActiveColorLut == gColorLut ? __dsi_color_lut : gColorLut;
    const auto* preset = cprof_getColorProfile(sColorTarget);
    const unsigned frameBudget = sEnhancedClock ? 512 : 256;
    const unsigned oldProgress = sColorBuilt / (COLOR_LUT_SIZE / 8);
    for (unsigned built = 0; built < frameBudget && sColorBuilt < COLOR_LUT_SIZE; built += 32)
    {
        const unsigned now = *line;
        if (now < 192 || now > 232) break;
        clut_buildColorCorrectionRange(target, preset, sColorGamma, sColorBuilt, sColorBuilt + 32);
        sColorBuilt += 32;
    }
    if (sColorBuilt != COLOR_LUT_SIZE || *line < 192 || *line > 232)
    {
        if (oldProgress != sColorBuilt / (COLOR_LUT_SIZE / 8))
            drawColorStatus();
        return;
    }
    clut_activateColorCorrectionLut(target);
    sActiveColorLut = target;
    sColorActive = sColorTarget;
    sColorBuilt = 0;
    drawColorStatus();
}

extern "C" [[gnu::section(".ewram.text")]] void gba_bottomMenuVBlank()
{
    updateMenuInput();
    // Normally no work. A changed close/exit stages one commit; it
    // waits for an idle, non-nested physical VBlank before touching FAT.
    if (globalMenuSavePending())
    {
        globalMenuPoll();
        if (!globalMenuSavePending() && sOpen) drawMenu();
    }
    if (sExitPending && !sExitSent && !globalMenuSavePending())
    {
        sExitSent = true;
        releaseFifoPriority(); // do not retain the override during reset/save handoff
        requestMenu((sOpen ? MENU_REQUEST_LIGHT : 0) | MENU_REQUEST_EXIT);
    }
    if (sOpen)
    {
        if (sColorTarget != sColorActive) advanceColorLut();
        if (sDirtyRows) paintMenu();
    }
    const bool colorPending = sOpen && sStaticMenu && !sConfirmExit && !sExitPending &&
        sAdvancedPage == kAdvancedNoPage && sColorTarget != sColorActive;
    emu_bottomMenuWorkFlags = (sOpen ? 2u : 0u) |
        ((sOpenRequested || sExitPending || globalMenuSavePending() || colorPending ||
          (sOpen && sDirtyRows)) ? 1u : 0u);
}
