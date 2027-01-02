#include "common.h"
#include <cassert>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sys/mman.h>
#include <unistd.h>
#include "BottomMenuShared.h"
#include "BottomMenuStatus.h"
#include "persistence-io.h"
#include "Application/GbaBottomMenu.h"
#include "Application/GbaDisplayConfigurationService.h"
#include "Application/BottomMenuModel.h"
#include "Application/AdvancedSettings.h"
#include "GbaColorCorrection/ColorLut.h"
#include "arm9Clock.h"
#include "libtwl/mem/memVram.h"
#include "libtwl/mem/memExtern.h"
#include "MemoryEmulator/MemoryLoadStore.h"
#include "Emulator/IoRegisters.h"

vu32 REG_DISPCAPCNT, REG_DISPCNT_SUB, REG_DISPCNT=0x10000|0x1230;
vu16 REG_MASTER_BRIGHT=0x8010, REG_MASTER_BRIGHT_SUB=0x8000, REG_BLDCNT_SUB, REG_BG2CNT;
vu16 GFX_PLTT_BG_SUB[256];
extern "C" {
alignas(32) u8 __dsi_menu_surface[0x19000];
alignas(32) u16 __dsi_color_lut[COLOR_LUT_SIZE];
const u16* volatile memu_paletteLut16=gColorLut;
const u16* volatile memu_paletteLut32=gColorLut;
u16 gShadowPalette[512];
u8 emu_ioRegisters[0x20C];
void gba_bottomMenuVBlank();
void gba_bottomMenuArmVBlank();
const u16* gba_menuTestMap();
bool gba_menuTestRasterMatches();
extern unsigned gba_menuTestLayoutBuilds, gba_menuTestPairsVisited;
extern volatile u32 emu_bottomMenuWorkFlags, emu_bottomMenuLastInput, emu_bottomMenuLastStatus;
void emu_regDispCntStore(u16);
}
const void* mockPixels;
unsigned mockPixelFlushes, mockVramFlushes, mockVramInvalidations;
volatile u32 emu_bottomMenuEnabled=0;
volatile u32 emu_bottomMenuFifoActive=0, emu_captureSkipped=0, emu_captureMaxEnd=0;
GbaDisplayConfigurationService gGbaDisplayConfigurationService;
GbaScalingMode restored = GbaScalingMode::Fit;
unsigned restoreCalls;
GbaPhaseLockMode restoredPhase = GbaPhaseLockMode::Off;
ScfgArm9Clock mockClock = ScfgArm9Clock::Twl134MHz;
void GbaDisplayConfigurationService::RestoreScaledViewport(GbaScalingMode mode){restored=mode; ++restoreCalls; restoredPhase=GetPhaseLockMode();}
void sys_setMainEngineToTopScreen(){assert(false);}
void sys_setMainEngineToBottomScreen(){assert(false);}
void scfg_setArm9Clock(ScfgArm9Clock c){mockClock=c;}
BottomMenuShared* shared;
unsigned mockTouchStatus = MENU_INPUT_TOUCH_READY;
void sysipc_registerBottomMenu(const void* ptr){
    shared=(BottomMenuShared*)ptr;
    if (shared->options & MENU_STATUS_EXTRAS)
        shared->status=menuPackStatus(21*60+43+1,4);
}
static int bankB=MEM_VRAM_AB_MAIN_BG_40000;
extern "C" void mem_setVramBMapping(int v){bankB=v;}
extern "C" void mem_setVramFMapping(int v){
    if(v==MEM_VRAM_FG_MAIN_BG_10000) assert(bankB==MEM_VRAM_AB_MAIN_BG_40000);
}
#define STUB(n) extern "C" void n(void){}
#define SET(n) extern "C" void n(int,handler_t){}
SET(memu_setLoad8Handler) SET(memu_setLoad16Handler) SET(memu_setLoad32Handler)
SET(memu_setStore8Handler) SET(memu_setStore16Handler) SET(memu_setStore32Handler)
STUB(memu_load8Vram012) STUB(memu_load16Vram012) STUB(memu_load32Vram012)
STUB(memu_load8Vram345) STUB(memu_load16Vram345) STUB(memu_load32Vram345)
STUB(memu_store8Vram012) STUB(memu_store16Vram012) STUB(memu_store32Vram012)
STUB(memu_store8Vram3) STUB(memu_store16Vram3) STUB(memu_store32Vram3)
STUB(memu_store8Vram4) STUB(memu_store16Vram4) STUB(memu_store32Vram4)
STUB(memu_store8Vram5) STUB(memu_store16Vram5) STUB(memu_store32Vram5)
extern "C" void memu_store32FromC(u32,u32){
    assert(bankB==MEM_VRAM_AB_MAIN_BG_40000);
    // Actual mode converter writes bank B. Simulate corruption of cached menu.
    *(u32*)0x06040000=0xAABBCCDD;
}
static vu32* const dma=(vu32*)0x040000B0;
static vu32* const ndma=(vu32*)0x04004104;
static vu16* const line=(vu16*)0x04000006;
constexpr u32 dmaControl=0xA6400004;
bool staticOpen(){return (REG_DISPCNT&0xF0000)==0x60000;}
bool fifoOpen(){return (REG_DISPCNT&0xF0000)==0x30000;}
bool menuOpen(){return staticOpen()||fifoOpen();}
unsigned menuCallbacks;
void press(unsigned input){
    if ((shared->request & (MENU_REQUEST_LIGHT|MENU_REQUEST_TOUCH)) ==
        (MENU_REQUEST_LIGHT|MENU_REQUEST_TOUCH)) input |= mockTouchStatus;
    shared->input=input; *line=210;
    // Model completion of the owned FIFO only, leaving foreign DMA untouched.
    if(dma[1]==0x04000068 && dma[2]==dmaControl) dma[2]=0;
    // Model the new physical VBlank gate: only the visible FIFO menu
    // re-arms DMA before capture.
    if (emu_bottomMenuFifoActive) gba_bottomMenuArmVBlank();
    if ((emu_bottomMenuWorkFlags&1) || shared->input!=emu_bottomMenuLastInput ||
        ((emu_bottomMenuWorkFlags&2) && shared->status!=emu_bottomMenuLastStatus))
    {
        ++menuCallbacks;
        gba_bottomMenuVBlank();
    }
    assert(!!emu_bottomMenuFifoActive==fifoOpen());
    if(menuOpen()) assert(gba_menuTestRasterMatches());
}
void key(unsigned input){press(input);press(0);}
unsigned touch(unsigned x,unsigned y){return MENU_INPUT_PEN|MENU_INPUT_COORDS|MENU_INPUT_TOUCH_READY|(x<<8)|(y<<16);}
void tap(unsigned x,unsigned y){press(0);press(touch(x,y));press(0);}
u16 at(int x,int y){assert(mockPixels);return static_cast<const u16*>(mockPixels)[y*256+x];}
u16 vramAt(int x,int y){return reinterpret_cast<vu16*>(0x06820000)[y*256+x];}
void checkColorPalette(const u16* expected){
    assert(memu_paletteLut16==expected && memu_paletteLut32==expected);
    auto* palette=(volatile u16*)0x05000000;
    for(unsigned i=0;i<512;++i) assert(palette[i]==expected[gShadowPalette[i]&0x7FFF]);
}
void checkColorTables(){
    for(unsigned profile=0;profile<=static_cast<unsigned>(GbaColorCorrection::Agb001Vivid);++profile){
        auto* preset=cprof_getColorProfile(static_cast<GbaColorCorrection>(profile));
        for(int gamma=0;gamma<5;++gamma){
            if(preset) clut_initColorCorrection(preset,gamma);
            else clut_disableColorCorrection();
            for(unsigned i=0;i<COLOR_LUT_SIZE;i+=32)
                clut_buildColorCorrectionRange(__dsi_color_lut,preset,gamma,i,i+32);
            assert(!std::memcmp(gColorLut,__dsi_color_lut,sizeof(gColorLut)));
        }
    }
    // Exhaustive Vivid gamma-0 checks: white, grayscale, luma and gamut.
    clut_initColorCorrection(cprof_getColorProfile(GbaColorCorrection::Vivid),0);
    assert(gColorLut[0]==0 && (gColorLut[0x7FFF]&0x7FFF)==0x7FFF);
    auto luma=[](int r,int g,int b){return (77*r+150*g+29*b+128)/256;};
    unsigned enhanced=0;
    for(unsigned i=0;i<COLOR_LUT_SIZE;++i) {
        const unsigned v=gColorLut[i];
        int r=(i&31)*255/31,g=((i>>5)&31)*255/31,b=((i>>10)&31)*255/31;
        int rr=(v&31)*255/31,gg=(((v>>5)&31)*2+(v>>15))*255/63,bb=((v>>10)&31)*255/31;
        assert(std::abs(luma(r,g,b)-luma(rr,gg,bb))<=9);
        if(r==g && g==b) assert(std::max({rr,gg,bb})-std::min({rr,gg,bb})<=9);
        if(std::max({rr,gg,bb})-std::min({rr,gg,bb})>std::max({r,g,b})-std::min({r,g,b})+8) ++enhanced;
    }
    assert(enhanced>10000);
    // Compare AGB Vivid with the same AGB-001 correction and white-point
    // normalization, not with raw GBA RGB. Test every input at every gamma.
    const auto* agb=cprof_getColorProfile(GbaColorCorrection::Agb001);
    const auto* vividAgb=cprof_getColorProfile(GbaColorCorrection::Agb001Vivid);
    assert(vividAgb->correctedVivid && !vividAgb->vivid);
    auto unpack=[](unsigned v, int& r, int& g, int& b) {
        r=(v&31)*255/31; g=(((v>>5)&31)*2+(v>>15))*255/63; b=((v>>10)&31)*255/31;
    };
    for(int gamma=0;gamma<5;++gamma) {
        ColorProfile reference=*agb;
        if(gamma==0) reference.luminance=1;
        clut_buildColorCorrectionRange(__dsi_color_lut,&reference,gamma,0,COLOR_LUT_SIZE);
        clut_initColorCorrection(vividAgb,gamma);
        assert(gColorLut[0]==0);
        if(gamma==0) assert(gColorLut[0x7FFF]==0xFFFF);
        unsigned increased=0; int maxLumaError=0;
        for(unsigned i=0;i<COLOR_LUT_SIZE;++i) {
            int r,g,b,rr,gg,bb;
            unpack(__dsi_color_lut[i],r,g,b);
            unpack(gColorLut[i],rr,gg,bb);
            maxLumaError=std::max(maxLumaError,std::abs(luma(r,g,b)-luma(rr,gg,bb)));
            if((i&31)==((i>>5)&31) && (i&31)==((i>>10)&31))
                assert(std::max({rr,gg,bb})-std::min({rr,gg,bb})<=9);
            if(std::max({rr,gg,bb})-std::min({rr,gg,bb})>std::max({r,g,b})-std::min({r,g,b})+8)
                ++increased;
        }
        assert(maxLumaError<=12);
        assert(increased>10000);
        if(gamma==0) std::cout<<"PASS: AGB Vivid full white, "<<increased<<" colors with chroma gain >8, maximum quantized luma delta "<<maxLumaError<<"\n";
    }
    clut_disableColorCorrection();
    for(unsigned i=0;i<512;++i) gShadowPalette[i]=0x8000|((i*59)&0x7FFF);
    clut_activateColorCorrectionLut(gColorLut);
    checkColorPalette(gColorLut);
}
void checkFrame(){assert(gba_menuTestRasterMatches()); assert(!std::memcmp(mockPixels,(void*)0x06820000,256*192*2));}
void openStatic(bool needsStaging){
    press(MENU_INPUT_X);
    if(needsStaging){
        assert(!menuOpen() && bankB==MEM_VRAM_AB_MAIN_BG_40000);
        for(int i=0;i<22;++i){press(0);assert(!menuOpen());}
        press(0); // 24 chunks of 4096 bytes exactly
    }else press(0);
    assert(staticOpen() && bankB==MEM_VRAM_AB_LCDC);
    assert(dma[2]==0x80000000 && ndma[6]==0x80000000);
    checkFrame();
}
int main(int argc,char** argv){
    const bool touchEnabled=argc>1 && std::strcmp(argv[1],"touch")==0;
    const bool wakeOption=argc>2 && std::strcmp(argv[2],"wake")==0;
    const bool buttonOverride=argc>2 && std::strcmp(argv[2],"button-debug")==0;
    const bool wake=touchEnabled && wakeOption;
    assert(mmap((void*)0x04000000,4096,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    assert(mmap((void*)0x04004000,4096,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    assert(mmap((void*)0x06000000,0x20000,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    // Map the two hardware aliases to the same backing store.
    int fd=memfd_create("mock-vram-b",0); assert(fd>=0); assert(ftruncate(fd,128*1024)==0);
    assert(mmap((void*)0x06040000,128*1024,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_FIXED,fd,0)!=(void*)-1);
    assert(mmap((void*)0x06820000,128*1024,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_FIXED,fd,0)!=(void*)-1);
    close(fd);
    assert(mmap((void*)0x05000000,4096,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    checkColorTables();
    DisplaySettings settings;
    settings.scalingMode=GbaScalingMode::Fit;
    assert(settings.enablePhaseLock); // ON is now the factory default
    settings.enablePhaseLock=false;
    assert(gGbaDisplayConfigurationService.GetPhaseLockMode()==GbaPhaseLockMode::Off && restoreCalls==0);
    auto* scfg=(vu32*)0x04004008;
    *scfg=0x18000;
    gba_initializeBottomMenu(settings,true,false);
    assert(!shared && !emu_bottomMenuEnabled && !mockPixels);
    settings.enableBottomMenu=true;
    settings.enableBottomMenuTouch=touchEnabled;
    assert(!settings.enableBottomMenuButtonNavigation);
    settings.enableBottomMenuButtonNavigation=buttonOverride;
    assert(!settings.enableBottomMenuTouchWake);
    settings.enableBottomMenuTouchWake=wakeOption;
    settings.enableBottomMenuStatusExtras=!(argc>2 && std::strcmp(argv[2],"no-extras")==0);
    const bool extras=settings.enableBottomMenuStatusExtras;
    const bool fifoPriority=!(argc>2 && std::strcmp(argv[2],"legacy-priority")==0);
    settings.enableBitmapMenuArm9Priority=fifoPriority;
    REG_EXMEMCNT=0xC880; // ARM7 priority, sync mode, cartridge bits
    const u16 originalPriority=REG_EXMEMCNT;
    *scfg=0; gba_initializeBottomMenu(settings,true,false);
    assert(!shared && !emu_bottomMenuEnabled && !mockPixels);
    *scfg=0x18000; gba_initializeBottomMenu(settings,false,false);
    assert(!shared && !emu_bottomMenuEnabled && !mockPixels);
    assert((globalMenuLoad({1,0,16,0,0}) == MenuPreferences{1,0,16,0,0}));
    AppSettings app;
    app.displaySettings = settings;
    const auto advancedBase = advancedFlags(app);
    gba_initializeBottomMenu(settings,true,false,advancedBase);
    assert(shared && emu_bottomMenuEnabled && mockPixelFlushes==1);
    assert(bool(shared->options & MENU_OPTION_TOUCH_WAKE)==wake);
    assert(emu_bottomMenuWorkFlags==0);
    const auto idleCallbacks=menuCallbacks;
    for(int i=0;i<120;++i) press(0);
    assert(menuCallbacks==idleCallbacks);
    // Foreign DMA and NDMA must remain intact throughout static menu usage.
    dma[0]=0x12345678; dma[2]=0x80000000;
    ndma[0]=0x87654321; ndma[6]=0x80000000;
    // First stage must never occur on late/visible lines.
    shared->input=MENU_INPUT_X; *line=250; gba_bottomMenuVBlank();
    assert(!menuOpen() && *(u32*)0x06040000==0);
    press(MENU_INPUT_X);
    // Cancel a pending opening with a new X press, then retry.
    press(0); press(MENU_INPUT_X); press(0);
    assert(!menuOpen());
    // A guest bitmap transition cancels a partial stage and destroys its image.
    emu_regDispCntStore(3);
    assert(bankB==MEM_VRAM_AB_MAIN_BG_40000 && !menuOpen());
    emu_regDispCntStore(0);
    press(0);
    openStatic(true);
    press(0);
    assert(emu_bottomMenuWorkFlags==2);
    const auto openIdleCallbacks=menuCallbacks;
    for(int i=0;i<120;++i) press(0);
    assert(menuCallbacks==openIdleCallbacks);
    if(touchEnabled && !buttonOverride) {
        const auto layout=gba_menuTestLayoutBuilds, pairs=gba_menuTestPairsVisited;
        key(MENU_INPUT_Y);
        assert(menuOpen() && gba_menuTestLayoutBuilds==layout && gba_menuTestPairsVisited==pairs);
        // X closes without applying focus, then only a new edge reopens.
        press(MENU_INPUT_X); assert(!menuOpen());
        for(int i=0;i<8;++i){press(MENU_INPUT_X);assert(!menuOpen());}
        press(0); press(MENU_INPUT_X); assert(staticOpen());
        for(int i=0;i<8;++i){press(MENU_INPUT_X);assert(staticOpen());}
        press(0); checkFrame();
        // X also closes Advanced and pending Exit confirmation safely.
        tap(194,108); assert(menuOpen());
        key(MENU_INPUT_X); assert(!menuOpen());
        openStatic(false);
        tap(64,164); assert(menuOpen());
        key(MENU_INPUT_X); assert(!menuOpen() && !(shared->request & MENU_REQUEST_EXIT));
        openStatic(false);
        // Calibration failure restores physical button navigation; recovery
        // returns to touch-only without requiring a restart.
        mockTouchStatus=MENU_INPUT_TOUCH_CAL_BAD; press(0);
        assert((gba_menuTestMap()[23*32+7]&0x3ff)==25); // Y
        const auto fallbackLayout=gba_menuTestLayoutBuilds;
        key(MENU_INPUT_Y); assert(gba_menuTestLayoutBuilds==fallbackLayout+1);
        mockTouchStatus=MENU_INPUT_TOUCH_READY; press(0);
        assert((gba_menuTestMap()[23*32+7]&0x3ff)==20); // T
        // Brightness updates just its value row, not the layout.
        const auto beforeLayout=gba_menuTestLayoutBuilds, beforePairs=gba_menuTestPairsVisited;
        tap(88,36);
        assert(gba_menuTestLayoutBuilds==beforeLayout && gba_menuTestPairsVisited-beforePairs==16);
        assert(REG_MASTER_BRIGHT_SUB==0x8001); checkFrame();
        tap(225,36);
        assert(REG_MASTER_BRIGHT_SUB==0x8000 && gba_menuTestLayoutBuilds==beforeLayout);
        // Reopen to restore the default Resume focus after fallback test.
        key(MENU_INPUT_X|MENU_INPUT_Y); assert(!menuOpen());
        openStatic(false);
        std::cout<<"PASS: idle dispatch skips C++; X toggle and held-key safety; Y ignored; Advanced/Exit cancellation; calibration fallback; brightness uses one row (16 pairs) without full layout\n";
    }
    if(argc>2 && !std::strcmp(argv[2],"pending-save")) {
        assert(touchEnabled && !buttonOverride);
        tap(88,36); assert(REG_MASTER_BRIGHT_SUB==0x8001);
        const auto writes=mockWrites;
        globalMenuTestSavedCpsr=0x13; // not guest user mode
        emu_regDispCntStore(3); // closes VRAM menu outside physical VBlank
        assert(!menuOpen() && globalMenuSavePending() && (emu_bottomMenuWorkFlags&1));
        for(int i=0;i<3;++i) press(0);
        assert(mockWrites==writes && globalMenuSavePending());
        globalMenuTestSavedCpsr=0x10;
        press(0); assert(!globalMenuSavePending() && mockWrites>writes);
        assert(emu_bottomMenuWorkFlags==0);
        const auto dormantCallbacks=menuCallbacks;
        for(int i=0;i<120;++i) press(0);
        assert(menuCallbacks==dormantCallbacks);
        assert((globalMenuLoad({1,0,16,0,0})==MenuPreferences{1,0,15,0,0}));
        std::cout<<"PASS: guest-forced close retains blocked settings commit in idle dispatcher; commit completes then C++ sleeps\n";
        return 0;
    }
    if(buttonOverride) {
        const auto before=gba_menuTestLayoutBuilds;
        key(MENU_INPUT_Y);
        assert(gba_menuTestLayoutBuilds==before+1 && menuOpen());
        key(MENU_INPUT_X); // Darker
        assert(REG_MASTER_BRIGHT_SUB==0x8001);
        tap(225,36); // restore brightness prior to normal test
        key(MENU_INPUT_X|MENU_INPUT_Y); assert(!menuOpen());
        openStatic(false);
        std::cout<<"PASS: explicit button debug override with touch enabled\n";
    }
    if (argc>2 && !std::strcmp(argv[2],"advanced"))
    {
        for (unsigned flag=0; flag<AdvFlagCount; ++flag)
        {
            AppSettings a;
            a.displaySettings.bitmapCaptureVBlankDeadline=200;
            const unsigned base=advancedFlags(a);
            AdvancedPreferences p;
            p.Toggle(flag,base);
            applyAdvancedFlags(a,p);
            assert(advancedFlags(a)==(base^((1u<<flag)&kVisibleAdvancedMask)));
            assert(a.displaySettings.bitmapCaptureVBlankDeadline==200);
        }
        const unsigned request=shared->request, options=shared->options, oldWrites=mockWrites;
        auto textAt=[](unsigned x,unsigned y,char c){
            assert((gba_menuTestMap()[y*32+x]&0x3ff)==unsigned(c-'A'+1));
        };
        unsigned page=0,focus=kAdvBack;
        auto enter=[&](){
            if(touchEnabled) tap(194,108);
            else { for(int i=0;i<6;++i) key(MENU_INPUT_Y); key(MENU_INPUT_X); }
            page=0;focus=kAdvBack;
        };
        auto choose=[&](unsigned action){
            if(touchEnabled) {
                if(action<kAdvBack) tap(120,44+16*action);
                else tap(42+80*(action-kAdvBack),164);
            } else {
                while(focus!=action){key(MENU_INPUT_Y);focus=nextAdvancedFocus(page,focus);}
                key(MENU_INPUT_X);
            }
            if(action==kAdvNext){page=(page+1)%3;focus=kAdvBack;}
            else focus=action;
        };
        if(!touchEnabled)for(int i=0;i<6;++i)key(MENU_INPUT_Y);
        u16 oldMap[32*24];std::memcpy(oldMap,gba_menuTestMap(),sizeof(oldMap));
        const unsigned beforeFlushes=mockVramFlushes;
        if(touchEnabled)tap(194,108);else key(MENU_INPUT_X);
        textAt(2,2,'S');checkFrame();
        const auto* newMap=gba_menuTestMap();
        unsigned dirtyPairs=0,dirtyTiles=0;
        for(unsigned i=0;i<32*24;i+=2){
            unsigned delta=(oldMap[i]!=newMap[i])+(oldMap[i+1]!=newMap[i+1]);
            dirtyTiles+=delta;dirtyPairs+=delta!=0;
        }
        assert(dirtyPairs<dirtyTiles && mockVramFlushes-beforeFlushes==dirtyPairs*8);
        choose(0);textAt(22,5,'S'); // Fit -> Stretch
        choose(0);textAt(22,5,'N');choose(0);textAt(22,5,'F');
        choose(1);textAt(22,7,'F');choose(1);textAt(22,7,'S');textAt(23,7,'E');
        choose(1);textAt(22,7,'S');textAt(23,7,'M');
        textAt(22,15,'B');choose(5);textAt(22,15,'S');choose(5);textAt(22,15,'L');
        choose(5);textAt(22,15,'B');choose(5);textAt(22,15,'S');
        choose(1);textAt(22,7,'O');textAt(22,15,'N');choose(5);textAt(22,15,'N');
        choose(2);textAt(22,9,'O');
        choose(3);textAt(22,11,'T');
        choose(4);textAt(22,13,'C');choose(4);textAt(22,13,'C');choose(4);textAt(22,13,'N');choose(4);textAt(22,13,'C');
        choose(kAdvNext);textAt(2,2,'P');choose(1); // touch-wake override
        choose(kAdvNext);textAt(2,2,'P');choose(0); // JIT override
        assert(shared->request==request && shared->options==options && REG_EXMEMCNT==originalPriority);
        assert(mockWrites==oldWrites);
        choose(kAdvBack);key(MENU_INPUT_X|MENU_INPUT_Y);assert(!menuOpen());
        auto basePrefs=globalMenuLoad({1,0,16,0,0});
        auto saved=globalMenuGetAdvanced();
        assert(saved.mask==((1u<<AdvTouchWake)|(1u<<AdvJit)));
        assert((globalMenuGetLayout()==LayoutPreferences{LayoutAlign|LayoutFrame|LayoutCoherent,1,1,1}));
        assert(globalMenuGetSmoothStrength()==3);
        openStatic(false);enter();choose(kAdvReset);choose(kAdvBack);key(MENU_INPUT_X|MENU_INPUT_Y);
        assert(!menuOpen() && globalMenuLoad({1,0,16,0,0})==basePrefs);
        assert(globalMenuGetAdvanced().mask==0 && globalMenuGetLayout().coherent==1 && globalMenuGetSmoothStrength()==3);
        emu_regDispCntStore(3);dma[2]=0;key(MENU_INPUT_X);assert(fifoOpen());
        enter();textAt(2,2,'S');choose(kAdvNext);textAt(2,2,'P');choose(kAdvNext);
        choose(kAdvBack);key(MENU_INPUT_X|MENU_INPUT_Y);
        assert(!menuOpen() && REG_EXMEMCNT==originalPriority && mockPixelFlushes==1);
        emu_regDispCntStore(0);dma[2]=0x80000000;openStatic(true);
        enter();textAt(2,2,'S');checkFrame();choose(kAdvBack);key(MENU_INPUT_X|MENU_INPUT_Y);
        assert(!menuOpen() && mockPixelFlushes==1);
        std::cout<<"PASS: Advanced "<<(touchEnabled?"touch":"buttons")<<", experimental scaling, user preferences, core flags, no diagnostic requests, queued overrides/reset, FIFO and VRAM paths\n";
        return 0;
    }
    if (const char* path=extras && touchEnabled ? std::getenv("GBAR3_MENU_PREVIEW") : nullptr)
    {
        FILE* f=std::fopen(path,"wb");
        assert(f);
        std::fprintf(f,"P6\n256 192\n255\n");
        auto* pixels=static_cast<const u16*>(mockPixels);
        for(unsigned i=0;i<256*192;++i){
            const u16 c=pixels[i];
            const unsigned char rgb[3]={
                static_cast<unsigned char>((c&31)*255/31),
                static_cast<unsigned char>(((c>>5)&31)*255/31),
                static_cast<unsigned char>(((c>>10)&31)*255/31)};
            std::fwrite(rgb,1,3,f);
        }
        assert(std::fclose(f)==0);
    }
    assert(REG_MASTER_BRIGHT==0);
    assert(shared->request==(MENU_REQUEST_LIGHT|(touchEnabled?MENU_REQUEST_TOUCH:0)|
        (extras?MENU_REQUEST_STATUS_REFRESH:0)));
    assert((shared->options & MENU_STATUS_EXTRAS)==(extras?1u:0u));
    // Title and status extras sit at opposite edges, with a blank gutter.
    const u16 statusBackground=5|(5<<5)|(5<<10);
    auto headerHasInk=[&](unsigned left,unsigned right) {
        for(unsigned y=4;y<11;++y)
            for(unsigned x=left;x<right;++x)
                if(at(x,y)!=statusBackground) return true;
        return false;
    };
    assert(headerHasInk(0,8)); // first tile contains title glyph
    assert(!headerHasInk(80,112));
    assert(headerHasInk(192,232)==extras); // clock near battery
    assert(!headerHasInk(232,240)); // clock/battery separation
    assert(headerHasInk(248,256)==extras); // battery reaches final tile
    if(extras) {
        const unsigned clock=menuClockCode(shared->status);
        for(unsigned level=1;level<=5;++level) {
            shared->status=menuPackStatus(clock,level); press(0);
            for(unsigned y=5;y<=9;++y) {
                assert(at(241,y)!=statusBackground && at(253,y)!=statusBackground);
                for(unsigned bar=0;bar<4;++bar) {
                    const int x=242+bar*3;
                    assert((at(x,y)!=statusBackground)==(bar<level-1));
                    assert((at(x+1,y)!=statusBackground)==(bar<level-1));
                    if(bar<3) assert(at(x+2,y)==statusBackground);
                }
            }
        }
        shared->status=menuPackStatus(clock,0); press(0); assert(at(246,5)!=statusBackground);
        shared->status=menuPackStatus(clock,6); press(0); assert(at(247,5)!=statusBackground);
        shared->status=menuPackStatus(clock,4); press(0);
    }
    // Status-only changes repaint only header tiles; body and footer stay identical.
    press(0);
    u16 beforeStatus[256*192];
    std::memcpy(beforeStatus,mockPixels,sizeof(beforeStatus));
    unsigned statusFlushes=mockVramFlushes;
    if(extras) {
        shared->status=menuPackStatus(21*60+44+1,3);
        press(0);
        assert(mockVramFlushes>statusFlushes);
        assert(!std::memcmp(beforeStatus+256*16,(const u16*)mockPixels+256*16,256*(192-16)*sizeof(u16)));
        assert(std::memcmp(beforeStatus,mockPixels,256*16*sizeof(u16)));
        statusFlushes=mockVramFlushes;
        press(0); assert(mockVramFlushes==statusFlushes);
    }
    if(touchEnabled) {
        mockTouchStatus=MENU_INPUT_TOUCH_CAL_BAD;
        press(0); assert(mockVramFlushes>statusFlushes);
        assert(headerHasInk(112,168)); // calibration error in its own span
        assert(headerHasInk(192,232)==extras);
        assert(headerHasInk(248,256)==extras);
        mockTouchStatus=MENU_INPUT_TOUCH_READY; press(0);
        const unsigned cleanHeaderFlushes=mockVramFlushes;
        mockTouchStatus=0; press(0);
        mockTouchStatus=MENU_INPUT_TOUCH_READY; press(0);
        assert(mockVramFlushes==cleanHeaderFlushes); // ready/unknown not visible
    }
    // Footer lives below the exit/resume hitboxes, not inside the settings.
    assert((gba_menuTestMap()[23*32+7]&0x3ff)==(touchEnabled && !buttonOverride ? 20u : 25u));
    // A guest tile-mode write must keep both mode and bank-selection bits.
    emu_regDispCntStore(0x1040|1);
    assert(staticOpen() && bankB==MEM_VRAM_AB_LCDC);
    unsigned cnt=mockVramFlushes;
    for(int i=0;i<30;++i) press(0);
    assert(cnt==mockVramFlushes && mockVramInvalidations==(touchEnabled ? (buttonOverride ? 2u : 5u) : 1u));
    constexpr u16 red=21|(2<<5)|(3<<10), grey=3|(3<<5)|(3<<10), black=1|(1<<5)|(1<<10);
    assert(at(90,25)==statusBackground && vramAt(90,25)==statusBackground);
    // Adjustment backgrounds and label alignment match the other rows.
    for (unsigned y : {24u,48u,72u}) {
        assert(at(0,y)==black);
        assert(at(8,y)==grey && at(16,y)==grey && at(64,y)==grey);
        assert(at(248,y)==black);
    }
    // Pixel geometry matches equal button hitboxes, and both gaps are blank.
    assert(at(8,152)==grey && at(119,175)==grey);
    assert(at(136,152)==red && at(247,175)==red);
    assert(at(120,160)==black && at(135,160)==black);
    assert(at(60,176)==black && at(200,183)==black);
    assert(at(8,96)==statusBackground && at(247,119)==statusBackground);
    if(touchEnabled) {
        tap(128,164); tap(64,179); tap(200,184);
        assert(menuOpen() && !(shared->request & MENU_REQUEST_EXIT));
    }
    // Renderer configuration must remain frozen during menu actions,
    // even as the chosen next-launch mode/phase changes and is persisted.
    auto labelAt = [](unsigned x,unsigned y,const char* value){
        const auto* map=gba_menuTestMap();
        for(;*value;++x,++value) {
            const unsigned expected=*value==' ' ? 0 : *value-'A'+1;
            assert((map[y*32+x]&0x3ff)==expected);
        }
    };
    labelAt(6,16,"ENHANCED BY WIR");
    labelAt(7,17,"ORIGINAL BY GERICOM");
    labelAt(1,2,"     ");
    const auto launchPhase=gGbaDisplayConfigurationService.GetPhaseLockMode();
    const auto launchMode=restored;
    const unsigned oldRestoreCalls=restoreCalls;
    auto rendererUnchanged = [&](){
        assert(restoreCalls==oldRestoreCalls && restored==launchMode);
        assert(gGbaDisplayConfigurationService.GetPhaseLockMode()==launchPhase);
    };
    if(touchEnabled){
        tap(194,108);
        labelAt(2,11,"ALIGNMENT");labelAt(22,11,"CENTER");
        labelAt(2,13,"FRAME");labelAt(22,13,"NONE");
        tap(120,92);labelAt(22,11,"TOP");rendererUnchanged();
        tap(120,108);labelAt(22,13,"CLASSIC");rendererUnchanged();
        tap(120,108);labelAt(22,13,"CUSTOM");rendererUnchanged();
        tap(120,108);labelAt(22,13,"NONE");rendererUnchanged();
        tap(120,108);labelAt(22,13,"CLASSIC");rendererUnchanged();
        tap(42,164);labelAt(1,2,"RELAUNCH TO APPLY");
        tap(88,36);assert(REG_MASTER_BRIGHT_SUB==0x8001 && REG_MASTER_BRIGHT==0);
        tap(120,84);assert(mockClock==ScfgArm9Clock::Nitro67MHz);
        tap(120,84);assert(mockClock==ScfgArm9Clock::Twl134MHz);
        tap(200,168);
    }else{
        key(MENU_INPUT_Y);key(MENU_INPUT_X);assert(REG_MASTER_BRIGHT_SUB==0x8001);
        for(int i=0;i<5;++i)key(MENU_INPUT_Y);
        key(MENU_INPUT_X);labelAt(22,11,"CENTER");
        for(int i=0;i<6;++i)key(MENU_INPUT_Y);
        key(MENU_INPUT_X);labelAt(22,11,"TOP");rendererUnchanged();
        key(MENU_INPUT_Y);key(MENU_INPUT_X);labelAt(22,13,"CLASSIC");rendererUnchanged();
        key(MENU_INPUT_X|MENU_INPUT_Y);labelAt(1,2,"RELAUNCH TO APPLY");
        key(MENU_INPUT_X|MENU_INPUT_Y);
    }
    rendererUnchanged();
    assert(!menuOpen() && bankB==MEM_VRAM_AB_MAIN_BG_40000 && shared->request==0);
    assert((globalMenuLoad({1,1,16,0,0}) == MenuPreferences{1,0,15,0,0}));
    assert((globalMenuGetLayout()==LayoutPreferences{LayoutAlign|LayoutFrame,1,1,0}));
    assert(dma[0]==0x12345678 && dma[2]==0x80000000);
    assert(ndma[0]==0x87654321 && ndma[6]==0x80000000);
    // Hidden pen input must open only when explicitly enabled, and a
    // wake gesture must not activate whatever is under the finger.
    press(MENU_INPUT_PEN);
    if(wake) {
        assert(staticOpen());
        const auto savedMode=restored;
        const u16 savedBrightness=REG_MASTER_BRIGHT_SUB;
        for(int i=0;i<10;++i) press(touch(88,36));
        assert(menuOpen() && restored==savedMode && REG_MASTER_BRIGHT_SUB==savedBrightness);
        press(0);
        press(touch(200,168)); // close with touch, keep holding
        assert(!menuOpen());
        for(int i=0;i<12;++i) {press(MENU_INPUT_PEN);assert(!menuOpen());}
        press(0); press(MENU_INPUT_PEN); assert(menuOpen());
        press(0); key(MENU_INPUT_X|MENU_INPUT_Y);
        assert(!menuOpen());
    } else assert(!menuOpen());
    press(0);
    openStatic(false); // Cached VRAM image is ready; no extra copy.
    // Test an incremental color change: the old table stays live until the
    // entire new table and both palette base literals can be committed.
    auto nextColor = [&](){
        if(touchEnabled) tap(225,60);
        else { for(int i=0;i<4;++i) key(MENU_INPUT_Y); key(MENU_INPUT_X); }
    };
    nextColor();
    checkColorPalette(gColorLut);
    // Late lines must not build more entries or publish.
    const u16 sentinel=__dsi_color_lut[8192];
    shared->input=0; *line=243;
    for(int i=0;i<20;++i) gba_bottomMenuVBlank();
    assert(__dsi_color_lut[8192]==sentinel);
    checkColorPalette(gColorLut);
    for(int i=0;i<55;++i){press(0); checkColorPalette(gColorLut);}
    for(int i=0;i<10;++i) press(0);
    checkColorPalette(__dsi_color_lut);
    // A cancelled, partially-built profile leaves the active table intact.
    if(touchEnabled) tap(225,60);
    else key(MENU_INPUT_X);
    checkColorPalette(__dsi_color_lut);
    key(MENU_INPUT_X|MENU_INPUT_Y);
    assert(!menuOpen());
    checkColorPalette(__dsi_color_lut);
    assert((globalMenuLoad({1,1,16,0,0}) == MenuPreferences{1,0,15,1,0}));
    openStatic(false);
    // Return to Original by the previous control, then verify both palette
    // stores use the original backing array after the second full build.
    if(touchEnabled) tap(88,60);
    else { for(int i=0;i<3;++i) key(MENU_INPUT_Y); key(MENU_INPUT_X); }
    for(int i=0;i<70;++i) press(0);
    checkColorPalette(gColorLut);
    for(unsigned i=0;i<COLOR_LUT_SIZE;++i) assert(gColorLut[i]==i);
    key(MENU_INPUT_X|MENU_INPUT_Y);
    openStatic(false);
    // Tile->bitmap must close static menu before original conversion writes B.
    emu_regDispCntStore(3);
    assert(!menuOpen() && (REG_DISPCNT&0xF0000)==0x10000);
    assert(bankB==MEM_VRAM_AB_MAIN_BG_40000 && shared->request==0);
    assert(*(u32*)0x06040000==0xAABBCCDD);
    // Bitmap games use only the old DMA path, and never remap bank B.
    key(MENU_INPUT_X); assert(!menuOpen()); // foreign DMA prevents opening
    assert(REG_EXMEMCNT==originalPriority);
    key(MENU_INPUT_X); // cancel pending request
    dma[2]=0;
    key(MENU_INPUT_X); assert(fifoOpen() && bankB==MEM_VRAM_AB_MAIN_BG_40000);
    assert(!(shared->request & MENU_REQUEST_STATUS_REFRESH));
    assert(dma[2]==dmaControl && dma[1]==0x04000068);
    assert(REG_EXMEMCNT==(fifoPriority ? (originalPriority & 0x7FFF) : originalPriority));
    // No persistent change to unrelated EXMEMCNT bits. Simulate another
    // legitimate change while the menu is active and retain it on close.
    REG_EXMEMCNT ^= 0x80;
    assert(ndma[6]==0x80000000);
    emu_regDispCntStore(4); assert(fifoOpen() && bankB==MEM_VRAM_AB_MAIN_BG_40000);
    key(MENU_INPUT_X); // Close through the shared X toggle / Resume fallback.
    assert(!menuOpen() && dma[2]==0);
    assert(REG_EXMEMCNT==(originalPriority ^ 0x80));
    // Already-ARM9 priority must restore ARM9, not force ARM7.
    REG_EXMEMCNT=0x4880;
    key(MENU_INPUT_X); assert(fifoOpen() && REG_EXMEMCNT==0x4880);
    if(touchEnabled && !buttonOverride) tap(200,168);
    else key(MENU_INPUT_X);
    assert(!menuOpen() && REG_EXMEMCNT==0x4880);
    REG_EXMEMCNT=originalPriority;
    if (argc>2 && std::strcmp(argv[2],"fifo-exit")==0) {
        key(MENU_INPUT_X);
        assert(fifoOpen() && REG_EXMEMCNT==(originalPriority & 0x7FFF));
        tap(64,164); tap(200,164);
        for (int i=0;i<10 && !(shared->request & MENU_REQUEST_EXIT);++i) press(0);
        assert(shared->request & MENU_REQUEST_EXIT);
        assert(REG_EXMEMCNT==originalPriority);
        std::cout<<"PASS: confirmed FIFO Exit restores original EXMEMCNT priority before reset request\n";
        return 0;
    }
    emu_regDispCntStore(0);
    dma[2]=0x80000000;
    openStatic(true);
    // Verify exit confirmation and save-aware request with both input methods.
    if(touchEnabled) {
        tap(64,164); tap(128,164); tap(200,179);
        assert(staticOpen() && !(shared->request & MENU_REQUEST_EXIT));
        tap(64,164); // cancel
        tap(64,164); // reopen
        tap(200,164); // confirm
    } else {
        for(int i=0;i<7;++i) key(MENU_INPUT_Y);
        key(MENU_INPUT_X); key(MENU_INPUT_X);
        assert(staticOpen() && shared->request!= (MENU_REQUEST_LIGHT|MENU_REQUEST_EXIT));
        for(int i=0;i<7;++i) key(MENU_INPUT_Y);
        key(MENU_INPUT_X); key(MENU_INPUT_Y); key(MENU_INPUT_X);
    }
    assert(shared->request==(MENU_REQUEST_LIGHT|MENU_REQUEST_EXIT));
    std::cout<<"PASS: "<<(touchEnabled?"touch":"buttons")<<", staged VRAM B, idle zero DMA, next-launch alignment and frame persistence, renderer untouched, tile-mode mux, bitmap-mode release/fallback, scoped memory priority restoration, cache maintenance, all color profiles/gamma tables, staged LUT publication/cancel, exit confirmation\n";
}
