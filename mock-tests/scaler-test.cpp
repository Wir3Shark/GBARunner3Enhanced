#include "common.h"
#include <sys/mman.h>
#include <cassert>
#include <iostream>
#include "Application/GbaDisplayConfigurationService.h"
#include "Application/GbaScalingGeometry.h"
#include "GbaColorCorrection/ColorLut.h"
#include "Application/ZeroCopyFitGeometry.h"
#include "Application/ZeroCopyMotionFit.h"
#include "Application/ZeroCopyCoherentFit.h"
#include "Emulator/ZeroCopyFitPolicy.h"
#include "libtwl/gfx/gfxOam.h"
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <unistd.h>
#include "Application/ScaledFrameModel.h"
#include "libtwl/mem/memVram.h"

vu32 REG_DISPCAPCNT, REG_DISPCNT_SUB, REG_DISPCNT;
vu16 REG_MASTER_BRIGHT, REG_MASTER_BRIGHT_SUB, REG_BLDCNT_SUB, REG_MOSAIC_SUB, REG_BG3CNT_SUB, REG_WININ_SUB, REG_WINOUT_SUB;
vu16 REG_BG2CNT, GFX_OAM_SUB[512], GFX_PLTT_BG_SUB[256];
const char* mockFramePath=nullptr;
extern "C" {
volatile u32 emu_zeroCopyBgMode;
volatile u32 emu_zeroCopyFitState, emu_zeroCopyMotionEnabled, emu_scaledCaptureEnabled, emu_scaledCaptureDeadline, emu_bitmapCaptureDeadline, emu_phaseLockEnabled;
u8 emu_ioRegisters[0x20C];
void gba_phaseLockOnCapture(unsigned);
void gba_zeroCopyMotionOnCapture(unsigned);
}
void sys_setMainEngineToBottomScreen(){}
void sys_setMainEngineToTopScreen(){}
void sysipc_setTopBacklight(bool){}
void sysipc_setBottomBacklight(bool){}
void clut_disableColorCorrection(){}
void clut_initColorCorrection(const ColorProfile*,int){}
const ColorProfile* cprof_getColorProfile(GbaColorCorrection){return nullptr;}
static int lastCMapping, lastDMapping;

extern "C" void mem_setVramCMapping(int v){assert(v==MEM_VRAM_C_SUB_BG_00000 || v==MEM_VRAM_C_LCDC);lastCMapping=v;}
extern "C" void mem_setVramDMapping(int v){assert(v==MEM_VRAM_D_LCDC);lastDMapping=v;}
static vu16* regs16=reinterpret_cast<vu16*>(0x04001000);
static vu32* regs32=reinterpret_cast<vu32*>(0x04001000);
static int windows[2][4];
void gfx_setSubWindow0(int x,int y,int x1,int y1){windows[0][0]=x;windows[0][1]=y;windows[0][2]=x1;windows[0][3]=y1;}
void gfx_setSubWindow1(int x,int y,int x1,int y1){windows[1][0]=x;windows[1][1]=y;windows[1][2]=x1;windows[1][3]=y1;}
void gfx_setSubBg3Affine(int pa,int pb,int pc,int pd,int x,int y)
{
    regs16[0x30/2]=pa;regs16[0x32/2]=pb;regs16[0x34/2]=pc;regs16[0x36/2]=pd;
    regs32[0x38/4]=x;regs32[0x3C/4]=y;
}
static void scroll(unsigned x,unsigned y)
{
    emu_ioRegisters[0x14]=x;emu_ioRegisters[0x15]=x>>8;
    emu_ioRegisters[0x16]=y;emu_ioRegisters[0x17]=y>>8;
}
static void checkFocus(GbaScalingMode mode,unsigned phaseX,unsigned phaseY)
{
    const bool fit=mode==GbaScalingMode::Fit;
    assert(REG_DISPCNT_SUB==0x00016C05 && REG_WININ_SUB==0x0404 && REG_WINOUT_SUB==8);
    assert(REG_BG3CNT_SUB==0x4084 && regs16[0x0C/2]==0x4084);
    assert(emu_phaseLockEnabled==(fit?3u:5u));
    assert(regs16[0x20/2]==240 && regs16[0x30/2]==240);
    assert(regs16[0x26/2]==(fit?241:213) && regs16[0x36/2]==(fit?241:213));
    for(auto& w:windows) assert(w[0]==112 && w[1]==(fit?79:72) && w[2]==144 && w[3]==(fit?113:120));
    assert(regs32[0x38/4]==phaseX*16);
    assert(regs32[0x28/4]==(fit?phaseX*16:7*16));
    if(fit)
    {
        assert(regs32[0x3C/4]==static_cast<u32>(-11*241+static_cast<int>(phaseY*15)));
        assert(regs32[0x2C/4]==static_cast<u32>(-11*241+8*15));
    }
    else
    {
        assert(regs32[0x2C/4]==gba_stretchPhaseReferenceCentered(phaseY));
        assert(regs32[0x3C/4]==regs32[0x2C/4]);
    }
}
static void checkOff(GbaScalingMode mode)
{
    assert(emu_phaseLockEnabled==0 && REG_DISPCNT_SUB==0x00016804);
    assert(REG_WININ_SUB==0x0808 && REG_WINOUT_SUB==0);
    if(mode==GbaScalingMode::Native)
    {
        assert(regs16[0x30/2]==256 && regs16[0x36/2]==256);
        assert(windows[0][0]==8 && windows[0][1]==16 && windows[0][2]==248 && windows[0][3]==176);
    }
    else
    {
        const bool fit=mode==GbaScalingMode::Fit;
        assert(regs16[0x30/2]==240 && regs16[0x36/2]==(fit?240:214));
        assert(windows[0][0]==0 && windows[0][2]==255 && windows[0][1]==(fit?10:0) && windows[0][3]==(fit?181:192));
    }
}
// Sample the real OAM attribute words emitted by SetupZeroCopyFit.
// Hardware timing, priority and bitmap fetch behavior require a DSi.
static void checkZeroCopyOam()
{
    constexpr int n=kZeroCopyFitRowsCount*kZeroCopyFitColumnsCount;
    static_assert(n==30);
    for(int i=0;i<n;++i)
    {
        auto& col=kZeroCopyFitColumns[i%kZeroCopyFitColumnsCount];
        auto& row=kZeroCopyFitRows[i/kZeroCopyFitColumnsCount];
        assert((GFX_OAM_SUB[4*i]&0xFF00)==(col.size==64?0x4F00:(col.size==32?0x0F00:0x8F00)));
        assert((GFX_OAM_SUB[4*i]&255)==((row.center-row.size)&255));
        assert((GFX_OAM_SUB[4*i+1]&511)==((col.center-col.size)&511));
        assert((GFX_OAM_SUB[4*i+1]>>14)==(col.size==64?3:2));
        assert(((GFX_OAM_SUB[4*i+1]>>9)&31)==i);
        assert((GFX_OAM_SUB[4*i+2]&0xFC00)==0xF400);
        assert((GFX_OAM_SUB[4*i+2]&1023)==(row.source/8)*32+col.source/8);
        assert(GFX_OAM_SUB[16*i+3]==col.step && GFX_OAM_SUB[16*i+7]==0 &&
               GFX_OAM_SUB[16*i+11]==0 && GFX_OAM_SUB[16*i+15]==row.step);
    }
    for(int i=n;i<128;++i) assert(GFX_OAM_SUB[4*i]==0x0200);
    bool seen[160][240]={};
    int maxCost=0, differingPixels=0, maxDx=0, maxDy=0;
    for(int y=kZeroCopyFitTop;y<kZeroCopyFitTop+kZeroCopyFitHeight;++y)
    {
        int cost=0;
        for(int i=0;i<n;++i)
        {
            auto& col=kZeroCopyFitColumns[i%kZeroCopyFitColumnsCount];
            auto& row=kZeroCopyFitRows[i/kZeroCopyFitColumnsCount];
            if(y>=row.center-row.size && y<row.center+row.size)
                cost+=10+2*(2*col.size);
        }
        maxCost=std::max(maxCost,cost);
        for(int x=kZeroCopyFitLeft;x<kZeroCopyFitLeft+kZeroCopyFitWidth;++x)
        {
            int sx=-1,sy=-1;
            for(int i=0;i<n;++i)
            {
                auto& col=kZeroCopyFitColumns[i%kZeroCopyFitColumnsCount];
                auto& row=kZeroCopyFitRows[i/kZeroCopyFitColumnsCount];
                int ax=(x-col.center)*GFX_OAM_SUB[16*i+3]+col.size*128;
                int ay=(y-row.center)*GFX_OAM_SUB[16*i+15]+row.size*128;
                if(ax>=0 && ax<col.size*256 && ay>=0 && ay<row.size*256)
                {
                    sx=col.source+ax/256;sy=row.source+ay/256;break;
                }
            }
            assert(sx>=0 && sx<240 && sy>=0 && sy<160);
            seen[sy][sx]=true;
            const int bx=(x*kZeroCopyFitBgStep+kZeroCopyFitBgX)/256;
            const int by=(y*kZeroCopyFitBgStep+kZeroCopyFitBgY)/256;
            assert(bx>=0 && bx<240 && by>=0 && by<160);
            maxDx=std::max(maxDx,std::abs(sx-bx));maxDy=std::max(maxDy,std::abs(sy-by));
            differingPixels+=(sx!=bx || sy!=by);
        }
    }
    for(auto& row:seen) for(bool p:row) assert(p);
    assert(maxDx<=1 && maxDy<=1 && maxCost<=2040);
    assert(differingPixels==2260);
    std::cout<<"PASS: zero-copy OAM 30 sprites; 254x170 viewport; all 38400 source pixels represented; BG/OBJ max deviation "<<maxDx<<"/"<<maxDy<<" pixels; "<<differingPixels<<" output samples differ; modeled max scanline cost "<<maxCost<<"\n";
}
// Decode normal-affine sprite words independently of geometry arrays.
static void checkCoherentOam(int top=11,bool frame=false)
{
    constexpr int left=2,width=252,height=169;
    const auto& w=windows[0];
    assert(w[0]==left && w[1]==top && w[2]==left+width && w[3]==top+height);
    if(frame){assert(windows[1][0]==0 && windows[1][1]==top+height && windows[1][2]==255 && windows[1][3]==192);}
    else for(const auto& v:windows)assert(v[0]==left && v[1]==top && v[2]==left+width && v[3]==top+height);
    assert(REG_DISPCAPCNT==0x00320000 && REG_DISPCNT_SUB==0x10000);
    assert(REG_WININ_SUB==(frame?0x1418:0x1818) && REG_WINOUT_SUB==0 && REG_BG3CNT_SUB==0x4084);
    assert(regs16[0x30/2]==243 && regs16[0x36/2]==241);
    assert(int(regs32[0x38/4])==208-left*243 && int(regs32[0x3c/4])==240-top*241);
    struct Sprite{int x,y,w,h,sx,sy,pa,pd;};
    Sprite sprites[48]{};
    for(unsigned i=0;i<128-(frame?4:0);++i)
    {
        unsigned j=i+(frame?4:0);
        unsigned a=GFX_OAM_SUB[4*j],b=GFX_OAM_SUB[4*j+1],c=GFX_OAM_SUB[4*j+2];
        if(i>=48){assert(a==0x0200);continue;}
        assert((a&0x3F00)==0x0D00); // normal affine, bitmap, no mosaic
        assert((c&0xFC00)==0xF400);
        unsigned shape=a>>14,size=b>>14,m=(b>>9)&31;
        assert(shape<=2 && (size==3 || (shape==0 && size==2)));
        int w=size==2 || shape==2 ? 32 : 64;
        int h=size==2 || shape==1 ? 32 : 64;
        int sx=(c&31)*8,sy=((c>>5)&31)*8;
        assert(sx+w<=240 && sy+h<=160 && m<10);
        assert(GFX_OAM_SUB[16*m+7]==0 && GFX_OAM_SUB[16*m+11]==0);
        sprites[i]={int(b&511),int(a&255),w,h,sx,sy,GFX_OAM_SUB[16*m+3],GFX_OAM_SUB[16*m+15]};
    }
    bool seen[160][240]{};
    int maxCost=0,maxSprites=0;
    for(int y=top;y<top+height;++y)
    {
        int cost=0,active=0;
        for (const auto& s:sprites)
            if(y>=s.y && y<s.y+s.h){cost+=10+2*s.w;++active;}
        maxCost=std::max(maxCost,cost);maxSprites=std::max(maxSprites,active);
        for(int x=left;x<left+width;++x)
        {
            int sx=-1,sy=-1;
            // Equal priority bitmap objects: lower OAM index wins.
            // Capture pixels are modeled opaque, as in existing tests.
            for(const auto& s:sprites)
            {
                if(x<s.x || x>=s.x+s.w || y<s.y || y>=s.y+s.h)continue;
                int ax=(x-s.x-s.w/2)*s.pa+s.w*128;
                int ay=(y-s.y-s.h/2)*s.pd+s.h*128;
                if(ax<0 || ax>=s.w*256 || ay<0 || ay>=s.h*256)continue;
                sx=s.sx+ax/256;sy=s.sy+ay/256;
                break;
            }
            int bx=(x*int(regs16[0x30/2])+int(regs32[0x38/4]))/256;
            int by=(y*int(regs16[0x36/2])+int(regs32[0x3c/4]))/256;
            assert(sx==bx && sy==by && sx>=0 && sx<240 && sy>=0 && sy<160);
            seen[sy][sx]=true;
        }
    }
    for(auto& row:seen)for(bool p:row)assert(p);
    assert(maxCost==1568 && maxSprites==16);
}

// Validate the actual emitted OAM attributes, coverage and the exact
// 16:17 BG duplicate position for all camera phases.
static int checkMotionOam(unsigned phase)
{
    bool seen[160][240]={};
    for(int i=0;i<30;++i)
    {
        const auto& col=kZeroCopyMotionColumns[phase][i%6];
        const auto& row=kZeroCopyFitRows[i/6];
        assert((GFX_OAM_SUB[4*i]&0xFF00)==(col.size==64?0x4F00:(col.size==32?0x0F00:0x8F00)));
        assert((GFX_OAM_SUB[4*i]&255)==((row.center-row.size)&255));
        assert((GFX_OAM_SUB[4*i+1]&511)==((col.center-col.size)&511));
        assert((GFX_OAM_SUB[4*i+1]>>14)==(col.size==64?3:(col.size==8?1:2)));
        assert(((GFX_OAM_SUB[4*i+1]>>9)&31)==static_cast<unsigned>(i));
        assert((GFX_OAM_SUB[4*i+2]&0xFC00)==0xF400);
        assert((GFX_OAM_SUB[4*i+2]&1023)==(row.source/8)*32+col.source/8);
        assert(GFX_OAM_SUB[16*i+3]==col.Step() && GFX_OAM_SUB[16*i+7]==0 &&
               GFX_OAM_SUB[16*i+11]==0 && GFX_OAM_SUB[16*i+15]==row.step);
    }
    for(int i=30;i<128;++i) assert(GFX_OAM_SUB[4*i]==0x0200);
    assert(regs32[0x38/4]==gba_zeroCopyMotionReference(phase));
    int old=-1,dups=0;
    for(int x=0;x<255;++x)
    {
        const int sample=(x*241+gba_zeroCopyMotionReference(phase))/256;
        assert(sample==(x*16+static_cast<int>(phase))/17);
        if(sample==old){assert((sample&15)==static_cast<int>(phase));++dups;}
        old=sample;
    }
    assert(dups==15);
    int different=0;
    for(int y=11;y<181;++y)
    {
        int cost=0;
        for(int i=0;i<30;++i)
        {
            const auto& col=kZeroCopyMotionColumns[phase][i%6];
            const auto& row=kZeroCopyFitRows[i/6];
            if(y>=row.center-row.size && y<row.center+row.size) cost+=10+4*col.size;
        }
        assert(cost<=2040);
        for(int x=0;x<255;++x)
        {
            int sx=-1,sy=-1;
            for(int i=0;i<30;++i)
            {
                const auto& col=kZeroCopyMotionColumns[phase][i%6];
                const auto& row=kZeroCopyFitRows[i/6];
                int ax=(x-int(col.center))*GFX_OAM_SUB[16*i+3]+col.size*128;
                int ay=(y-row.center)*GFX_OAM_SUB[16*i+15]+row.size*128;
                if(ax>=0 && ax<col.size*256 && ay>=0 && ay<row.size*256)
                {
                    sx=col.source+ax/256;sy=row.source+ay/256;break;
                }
            }
            assert(sx>=0 && sx<240 && sy>=0 && sy<160);
            seen[sy][sx]=true;
            const int bx=(x*241+gba_zeroCopyMotionReference(phase))/256;
            const int by=(y*241+kZeroCopyFitBgY)/256;
            assert(std::abs(bx-sx)<=1 && std::abs(by-sy)<=1);
            different+=sx!=bx || sy!=by;
        }
    }
    for(auto& row:seen)for(bool p:row)assert(p);
    return different;
}
// Decode the actual OAM hardware shape/size and shared matrix indices;
// validate vertical coverage, error, and scanline cost independent of the
// row layout table. Test even the rows outside the window's visible area.
static int checkVerticalOam(unsigned phase)
{
    struct Sprite { int w,h,x,y,sx,sy,pa,pd; };
    Sprite sprites[80]={};
    int n=0;
    for(int i=0;i<128;++i)
    {
        const unsigned a0=GFX_OAM_SUB[4*i],a1=GFX_OAM_SUB[4*i+1],a2=GFX_OAM_SUB[4*i+2];
        if(a0==0x0200) continue;
        assert(n<80 && (a0&0x3f00)==0x0f00);
        unsigned shape=a0>>14,size=a1>>14,mtx=(a1>>9)&31;
        constexpr int widths[3][4]={{8,16,32,64},{16,32,32,64},{8,8,16,32}};
        constexpr int heights[3][4]={{8,16,32,64},{8,8,16,32},{16,32,32,64}};
        assert(shape<3);
        int w=widths[shape][size],h=heights[shape][size];
        int x=a1&511,y=a0&255;if(x>=256)x-=512;if(y>=192)y-=256;
        assert((a2&0xfc00)==0xf400);
        int sx=(a2&31)*8,sy=((a2>>5)&31)*8;
        assert(sx+w<=240 && sy+h<=160);
        assert(GFX_OAM_SUB[16*mtx+7]==0 && GFX_OAM_SUB[16*mtx+11]==0);
        sprites[n++]={w,h,x+w,y+h,sx,sy,GFX_OAM_SUB[16*mtx+3],GFX_OAM_SUB[16*mtx+15]};
    }
    assert(n==static_cast<int>(gba_zeroCopyLayoutCount(gba_zeroCopyVerticalLayout(phase))));
    assert(regs32[0x38/4]==0);
    assert(regs32[0x3c/4]==static_cast<u32>(kZeroCopyFitBgY+gba_zeroCopyMotionReference(phase)));
    bool seen[160][240]={};
    int old=-1,dups=0,different=0,verticalDiff=0,maxCost=0;
    for(int y=0;y<192;++y)
    {
        int cost=0;
        for(int i=0;i<n;++i)
        {
            auto& sp=sprites[i];
            if(y>=sp.y-sp.h && y<sp.y+sp.h)cost+=10+4*sp.w;
        }
        maxCost=std::max(maxCost,cost);
        if(y<11 || y>=181) continue;
        const int by=((y-11)*241+gba_zeroCopyMotionReference(phase))/256;
        assert(by==((y-11)*16+static_cast<int>(phase))/17);
        if(by==old){assert((by&15)==static_cast<int>(phase));++dups;}
        old=by;
        bool rowDiff=false;
        for(int x=0;x<255;++x)
        {
            int sx=-1,sy=-1;
            for(int i=0;i<n;++i)
            {
                auto& sp=sprites[i];
                int ax=(x-sp.x)*sp.pa+sp.w*128,ay=(y-sp.y)*sp.pd+sp.h*128;
                if(ax>=0 && ax<sp.w*256 && ay>=0 && ay<sp.h*256)
                {sx=sp.sx+ax/256;sy=sp.sy+ay/256;break;}
            }
            assert(sx>=0&&sx<240&&sy>=0&&sy<160);
            seen[sy][sx]=true;
            const int bx=x*241/256;
            assert(std::abs(bx-sx)<=1&&std::abs(by-sy)<=1);
            different+=sx!=bx||sy!=by;
            rowDiff|=sy!=by;
        }
        verticalDiff+=rowDiff;
    }
    assert(dups==10 && maxCost<=2080 && verticalDiff<=41);
    for(auto& row:seen)for(bool p:row)assert(p);
    return different;
}
int main()
{
    assert(mmap((void*)0x04001000,4096,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    assert(mmap((void*)0x06200000,128*1024,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    assert(mmap((void*)0x06840000,0x60000,PROT_READ|PROT_WRITE,MAP_ANONYMOUS|MAP_PRIVATE|MAP_FIXED,-1,0)!=(void*)-1);
    // The guard rows must be clear even if VRAM was dirty on entry.
    auto* vram=reinterpret_cast<vu32*>(0x06200000);
    for(unsigned i=0;i<256*256/2;++i) vram[i]=0xFFFFFFFF;
    DisplaySettings settings;
    settings.enableBottomMenu=true;
    settings.scalingMode=GbaScalingMode::Stretch;
    settings.enablePhaseLock=true;
    settings.phaseLockSampleCompletedFrame=true;
    auto& svc=gGbaDisplayConfigurationService;
    svc.ApplyDisplaySettings(settings);
    assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Focus);
    assert(emu_scaledCaptureDeadline==220 && emu_bitmapCaptureDeadline==208);
    settings.captureVBlankDeadline=204;
    settings.bitmapCaptureVBlankDeadline=220;
    svc.ApplyDisplaySettings(settings);
    assert(emu_scaledCaptureDeadline==204 && emu_bitmapCaptureDeadline==204);
    settings.captureVBlankDeadline=220;
    settings.bitmapCaptureVBlankDeadline=208;
    svc.ApplyDisplaySettings(settings);
    for(unsigned i=0;i<256*256/2;++i) assert(vram[i]==0);
    emu_ioRegisters[1]=2; // BG1 on
    emu_ioRegisters[0xB]=0xC0; // 512x512
    checkFocus(GbaScalingMode::Stretch,0,0);
    scroll(0,0);gba_phaseLockOnCapture(0);
    scroll(1,2);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Stretch,14,3);
    scroll(2,3);gba_phaseLockOnCapture(0);checkFocus(GbaScalingMode::Stretch,14,3);
    scroll(3,4);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Stretch,12,1);
    svc.RestoreScaledViewport(GbaScalingMode::Fit);
    checkFocus(GbaScalingMode::Fit,12,0);
    scroll(4,5);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Fit,11,11);
    scroll(5,6);gba_phaseLockOnCapture(0);checkFocus(GbaScalingMode::Fit,11,11);
    svc.RestoreScaledViewport(GbaScalingMode::Native);
    checkOff(GbaScalingMode::Native);
    assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Focus);
    svc.RestoreScaledViewport(GbaScalingMode::Fit);
    checkFocus(GbaScalingMode::Fit,0,0);
    svc.SetPhaseLockMode(GbaPhaseLockMode::Off,GbaScalingMode::Fit);
    checkOff(GbaScalingMode::Fit);
    svc.RestoreScaledViewport(GbaScalingMode::Stretch);checkOff(GbaScalingMode::Stretch);
    svc.SetPhaseLockMode(GbaPhaseLockMode::Focus,GbaScalingMode::Stretch);
    checkFocus(GbaScalingMode::Stretch,0,0);
    scroll(511,511);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Stretch,14,4);
    scroll(0,0);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Stretch,13,3);
    // Legacy arm-time sampling remains a selectable JSON diagnostic.
    settings.phaseLockSampleCompletedFrame=false;
    svc.ApplyDisplaySettings(settings);
    scroll(1,2);gba_phaseLockOnCapture(0);
    scroll(2,3);gba_phaseLockOnCapture(1);checkFocus(GbaScalingMode::Stretch,14,3);
    // Seamless is independent of camera registers and uses no focus windows.
    for(auto mode : {GbaScalingMode::Fit,GbaScalingMode::Stretch}) {
        settings.scalingMode=mode; settings.enablePhaseLock=2;
        svc.ApplyDisplaySettings(settings);
        auto geo=gba_getScalingGeometry(mode,true);
        auto refs=gba_getSeamlessReferences(mode);
        assert(emu_phaseLockEnabled==0 && REG_DISPCNT_SUB==0x00016C05);
        assert(REG_WININ_SUB==0x2C2C && REG_WINOUT_SUB==0);
        assert(REG_BLDCNT_SUB==0x0844 && regs16[0x52/2]==0x0808);
        assert(regs16[0x20/2]==240 && regs16[0x30/2]==240);
        assert(regs16[0x26/2]==geo.stepY && regs16[0x36/2]==geo.stepY);
        assert(regs32[0x28/4]==static_cast<u32>(refs.x0) && regs32[0x38/4]==static_cast<u32>(refs.x1));
        assert(regs32[0x2C/4]==static_cast<u32>(refs.y0) && regs32[0x3C/4]==static_cast<u32>(refs.y1));
        assert(windows[0][0]==0 && windows[0][1]==geo.top && windows[0][3]==geo.top+geo.height);
        svc.RestoreScaledViewport(GbaScalingMode::Native);checkOff(GbaScalingMode::Native);
        assert(REG_BLDCNT_SUB==0);
        svc.RestoreScaledViewport(mode);assert(REG_BLDCNT_SUB==0x0844);
    }
    // Smooth uses the existing copied-frame path and fixed two-tap
    // geometry with or without the menu. Never changes a reference on
    // guest camera movement or a missed/complete capture.
    for(unsigned strength : {1u,2u,3u})
        for(bool align : {false,true})
            for(bool menu : {false,true})
            {
                settings.scalingMode=GbaScalingMode::Fit;
                settings.enablePhaseLock=3;
                settings.smoothFitStrength=strength;
                settings.alignGameTop=align;
                settings.enableBottomMenu=menu;
                settings.enableCoherentFit=true;
                svc.ApplyDisplaySettings(settings);
                const auto geo=gba_getScalingGeometry(GbaScalingMode::Fit,true);
                const auto refs=gba_getSmoothFitReferences(strength);
                const int top=align?2:geo.top;
                assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Smooth);
                assert(emu_zeroCopyFitState==ZERO_COPY_FIT_OFF && emu_scaledCaptureEnabled==1);
                assert(emu_zeroCopyMotionEnabled==0 && emu_phaseLockEnabled==0);
                assert(lastCMapping==MEM_VRAM_C_SUB_BG_00000 && lastDMapping==MEM_VRAM_D_LCDC);
                assert(REG_DISPCAPCNT==0x00330000 && REG_DISPCNT_SUB==0x00016C05);
                assert(REG_WININ_SUB==0x2C2C && REG_WINOUT_SUB==0);
                assert(REG_BLDCNT_SUB==0x0844 && regs16[0x52/2]==0x0808);
                assert(regs16[0x20/2]==240 && regs16[0x30/2]==240);
                assert(regs16[0x26/2]==241 && regs16[0x36/2]==241);
                assert(regs32[0x28/4]==static_cast<u32>(refs.x0) && regs32[0x38/4]==static_cast<u32>(refs.x1));
                assert(regs32[0x2C/4]==static_cast<u32>(refs.y0-(top-geo.top)*geo.stepY));
                assert(regs32[0x3C/4]==static_cast<u32>(refs.y1-(top-geo.top)*geo.stepY));
                assert(windows[0][1]==top && windows[0][3]==top+geo.height);
                // Restore paths must never carry Smooth blending into
                // Native/Stretch (the option is Fit-only).
                svc.RestoreScaledViewport(GbaScalingMode::Native);
                for(auto& w:windows) assert(w[3]-w[1]==160);
                assert(REG_BLDCNT_SUB==0 && emu_phaseLockEnabled==0);
                svc.RestoreScaledViewport(GbaScalingMode::Stretch);
                checkOff(GbaScalingMode::Stretch);
                svc.RestoreScaledViewport(GbaScalingMode::Fit);
                assert(REG_BLDCNT_SUB==0x0844);
            }
    std::cout<<"PASS: Smooth Fit copied capture, static blend, 3 strengths, menu on/off, alignment, Fit-only bypass and no phase callback\n";
    settings.alignGameTop=false;
    settings.enableCoherentFit=false;
    settings.enableBottomMenu=true;
    settings.scalingMode=GbaScalingMode::Stretch;
    settings.enablePhaseLock=false;
    svc.ApplyDisplaySettings(settings);
    assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Off);checkOff(GbaScalingMode::Stretch);
    settings.scalingMode=GbaScalingMode::Fit;
    settings.enableBottomMenu=false;
    settings.enablePhaseLock=2;
    svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyFitState==ZERO_COPY_FIT_INITIAL && emu_scaledCaptureEnabled==0);
    assert(emu_phaseLockEnabled==0 && svc.GetPhaseLockMode()==GbaPhaseLockMode::Off);
    assert(lastCMapping==MEM_VRAM_C_LCDC && lastDMapping==MEM_VRAM_D_LCDC);
    assert(REG_DISPCAPCNT==0x00320000 && REG_DISPCNT_SUB==0x10000);
    assert(REG_WININ_SUB==0x1818 && REG_WINOUT_SUB==0 && REG_BG3CNT_SUB==0x4084);
    assert(windows[0][0]==1 && windows[0][1]==11 && windows[0][2]==255 && windows[0][3]==181);
    assert(windows[1][0]==1 && windows[1][1]==11 && windows[1][2]==255 && windows[1][3]==181);
    assert(regs16[0x30/2]==241 && regs16[0x36/2]==241 && regs32[0x38/4]==static_cast<u32>(-2) &&
           regs32[0x3C/4]==static_cast<u32>(-11*241));
    checkZeroCopyOam();
    assert(emu_zeroCopyMotionEnabled==0);
    settings.enablePhaseLock=1;
    svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyMotionEnabled==1 && emu_scaledCaptureEnabled==0);
    assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Focus && emu_phaseLockEnabled==0);
    assert(windows[0][0]==0 && windows[0][1]==11 && windows[0][2]==255 && windows[0][3]==181);
    assert(windows[1][0]==0 && windows[1][1]==11 && windows[1][2]==255 && windows[1][3]==181);
    emu_ioRegisters[0]=0;emu_ioRegisters[1]=2;emu_ioRegisters[0xB]=0x40;
    scroll(0,0);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    int stationaryDiff=checkMotionOam(0),worst=stationaryDiff;
    assert(stationaryDiff==2595);
    for(unsigned pos=1;pos<=16;++pos)
    {
        scroll(pos,0);
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
        // D is the next completed frame. Same camera scroll tests that
        // both renderers can select the same phase without touching VRAM pixels.
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
        worst=std::max(worst,checkMotionOam((0u-pos)&15));
    }
    scroll(17,0);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkMotionOam(15);
    for(unsigned i=0;i<kZeroCopyMotionHoldFrames+2;++i)
        gba_zeroCopyMotionOnCapture(i%2?ZERO_COPY_FIT_CAPTURE_C:ZERO_COPY_FIT_CAPTURE_D);
    assert(checkMotionOam(0)==stationaryDiff);
    // New room / invalid anchor -> stationary. Exercise scroll wrap and
    // direction reversal explicitly.
    ZeroCopyMotionState st{};
    assert(st.Sample(255,255)==0);
    assert(st.Sample(0,255)==0);
    assert(st.Sample(1,255)==15);
    assert(st.Sample(255,255)==1);
    assert(st.Sample(128,255)==0);
    assert(st.Sample(129,0)==0);
    assert(worst<=9690);
    std::cout<<"PASS: motion Fit all 16 phases, exact world-locked BG repeats, full pixel coverage, OAM attribute/matrix checks, idle/large-jump/invalid-anchor/wrap; stationary "<<stationaryDiff<<"/43350, worst "<<worst<<"/43350 differing samples; no modeled scanline overhead\n";
    // All vertical world phases in both directions and both 256/512 wraps.
    // Reconfigure once to reset axis state; no changes to capture assembly.
    svc.ApplyDisplaySettings(settings);
    emu_ioRegisters[0xB]=0xC0;
    scroll(0,0);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    int worstY=0;
    for(int pos=1;pos<=32;++pos)
    {
        scroll(0,pos&511);
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
        worstY=std::max(worstY,checkVerticalOam((0u-pos)&15));
    }
    for(int pos=31;pos>=-2;--pos)
    {
        scroll(0,pos&511);
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
        gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
        worstY=std::max(worstY,checkVerticalOam((0u-pos)&15));
    }
    // Switch from expanded vertical layout back to horizontal while moving;
    // every original matrix is restored and all unused objects hidden.
    scroll(0,8);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    scroll(0,9);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkVerticalOam(7);
    scroll(1,9);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    assert(regs32[0x3c/4]==static_cast<u32>(kZeroCopyFitBgY));
    checkMotionOam(15);
    // Simultaneous movement uses the known horizontal layout.
    scroll(2,10);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkMotionOam(14);
    scroll(2,11);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkVerticalOam(5);
    for(unsigned i=0;i<kZeroCopyMotionHoldFrames+2;++i)
        gba_zeroCopyMotionOnCapture(i%2?ZERO_COPY_FIT_CAPTURE_C:ZERO_COPY_FIT_CAPTURE_D);
    assert(checkMotionOam(0)==stationaryDiff);
    // 256-pixel vertical wrapping and abandoning the anchor in bitmap mode.
    svc.ApplyDisplaySettings(settings);
    emu_ioRegisters[0xB]=0;
    scroll(0,254);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    scroll(0,255);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkVerticalOam(1);
    scroll(0,0);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkVerticalOam(0);
    scroll(0,1);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    checkVerticalOam(15);
    emu_ioRegisters[0]=3;
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_D);
    gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    assert(checkMotionOam(0)==stationaryDiff);
    emu_ioRegisters[0]=0;
    std::cout<<"PASS: vertical world phases, reverse/wrap, dominant axis, restoration of original OAM matrices, all source pixels, <=1 pixel deviation, modeled cost <=2080; worst "<<worstY<<"/43350 differing samples\n";
    // Enabling the menu must choose exactly the same zero-copy Fit
    // configuration, including OAM and MMIO, for both Focus and Off.
    for(unsigned phase : {0u,1u}) {
        settings.enablePhaseLock=phase;
        settings.enableBottomMenu=false;
        svc.ApplyDisplaySettings(settings);
        const u32 captured=REG_DISPCAPCNT, display=REG_DISPCNT_SUB;
        const auto oldMode=svc.GetPhaseLockMode();
        u16 savedOam[512], savedRegisters[0x30];
        for(unsigned i=0;i<512;++i) savedOam[i]=GFX_OAM_SUB[i];
        for(unsigned i=0;i<0x30;++i) savedRegisters[i]=regs16[i];
        settings.enableBottomMenu=true;
        svc.ApplyDisplaySettings(settings);
        assert(emu_zeroCopyFitState==ZERO_COPY_FIT_INITIAL && emu_scaledCaptureEnabled==0);
        assert(emu_zeroCopyMotionEnabled==phase && svc.GetPhaseLockMode()==oldMode);
        assert(lastCMapping==MEM_VRAM_C_LCDC && lastDMapping==MEM_VRAM_D_LCDC);
        assert(REG_DISPCAPCNT==captured && REG_DISPCNT_SUB==display);
        for(unsigned i=0;i<512;++i) assert(savedOam[i]==GFX_OAM_SUB[i]);
        for(unsigned i=0;i<0x30;++i) assert(savedRegisters[i]==regs16[i]);
    }
    std::cout<<"PASS: menu-enabled Fit Off/Focus have identical startup capture, OAM, MMIO and phase mode to the menu-disabled renderer\n";
    // Opt-in only; same zero-copy setup with menu off and on.
    settings.enablePhaseLock=1;
    settings.enableCoherentFit=true;
    for(bool menu:{false,true})
    {
        settings.enableBottomMenu=menu;
        svc.ApplyDisplaySettings(settings);
        assert(emu_zeroCopyFitState==ZERO_COPY_FIT_INITIAL && emu_scaledCaptureEnabled==0);
        assert(emu_zeroCopyMotionEnabled==0 && emu_phaseLockEnabled==0);
        assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Focus);
        assert(lastCMapping==MEM_VRAM_C_LCDC && lastDMapping==MEM_VRAM_D_LCDC);
        checkCoherentOam();
    }
    // Off and Seamless are unaffected by the JSON option; and disabling
    // the option restores the original motion layout with its callback.
    settings.enablePhaseLock=0;
    svc.ApplyDisplaySettings(settings);
    checkZeroCopyOam();
    settings.enablePhaseLock=1;
    settings.enableCoherentFit=false;
    svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyMotionEnabled==1);
    assert(checkMotionOam(0)==stationaryDiff);
    std::cout<<"PASS: opt-in Coherent Fit: 42588/42588 identical BG/OBJ samples; all 38400 source pixels, 48 normal-affine sprites, 16 max per scanline, modeled cost 1568; no phase callback, menu off/on, fallback preserved\n";
    settings.enableCoherentFit=true;
    settings.enablePhaseLock=2;
    settings.enableBottomMenu=true;
    svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyFitState==ZERO_COPY_FIT_OFF && emu_scaledCaptureEnabled==1);
    assert(lastCMapping==MEM_VRAM_C_SUB_BG_00000 && lastDMapping==MEM_VRAM_D_LCDC);
    assert(svc.GetPhaseLockMode()==GbaPhaseLockMode::Seamless);
    settings.enableBottomMenu=false;settings.scalingMode=GbaScalingMode::Stretch;
    svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyFitState==ZERO_COPY_FIT_OFF && emu_scaledCaptureEnabled==1);
    std::cout<<"PASS: FOCUS startup, OFF/FOCUS/SEAMLESS live switching, exact same local windows and affine references, Fit/Stretch phase retention, Native bypass, padding guard, wrap, missed copy and both timing modes\n";
    settings.gbaScreen=GbaScreen::Top;
    settings.scalingMode=GbaScalingMode::Native;
    settings.alignGameTop=true;
    settings.scaledFrame=1;
    svc.ApplyDisplaySettings(settings);
    assert(windows[0][1]==2 && windows[0][3]==162);
    assert(regs32[0x3c/4]==static_cast<u32>(-512));
    assert(REG_DISPCNT_SUB==0x16c05 && REG_WINOUT_SUB==4);
    assert(regs16[0xC/2]==kFrameBgOnC && regs32[0x2c/4]==static_cast<u32>(-162*256));
    const auto* nativeFrame=(const u16*)(0x06200000+kFrameBankOffset);
    u8 pixels[kFrameCapacity];u16 palette[256];
    gba_drawClassicFrame(pixels,palette,30);
    for(unsigned i=0;i<kFrameCapacity;++i)assert(nativeFrame[i]==(0x8000|palette[pixels[i]]));
    // Custom BMP: bottom-up indexed rows, palette, and missing-file fallback.
    char path[]="/tmp/gba-frame-XXXXXX";
    int fd=mkstemp(path);assert(fd>=0);
    FILE* f=fdopen(fd,"wb");assert(f);
    u8 header[54]{};
    header[0]='B';header[1]='M';header[10]=54;header[11]=4;header[14]=40;
    header[19]=1;header[22]=192;header[26]=1;header[28]=8;
    assert(gba_frameBmpHeader(header,sizeof(header)));
    assert(fwrite(header,1,sizeof(header),f)==sizeof(header));
    u8 bp[4]={0,0,0,0};
    for(int i=0;i<256;++i){bp[2]=u8(i);assert(fwrite(bp,1,4,f)==4);}
    u8 line[256];
    for(int y=0;y<192;++y){std::fill(line,line+256,u8(y+1));assert(fwrite(line,1,256,f)==256);}
    assert(fclose(f)==0);mockFramePath=path;
    settings.scaledFrame=2;svc.ApplyDisplaySettings(settings);
    assert(nativeFrame[0]==0x8003 && nativeFrame[29*256]==0x8000 && nativeFrame[30*256]==0x8000);
    unlink(path);mockFramePath=nullptr;svc.ApplyDisplaySettings(settings);
    assert(nativeFrame[0]==(0x8000|palette[pixels[0]]));
    settings.scalingMode=GbaScalingMode::Fit;
    settings.enablePhaseLock=1;settings.enableCoherentFit=true;settings.scaledFrame=1;
    for(bool menu:{false,true}){
        settings.enableBottomMenu=menu;
        svc.ApplyDisplaySettings(settings);
        checkCoherentOam(2,true);
        assert(emu_zeroCopyBgMode==(ZERO_COPY_FIT_BG_MODE|0x401));
        assert(regs32[0x2c/4]==static_cast<u32>(-171*256));
        const auto* c=(const u16*)(0x06840000+kFrameBankOffset);
        const auto* d=(const u16*)(0x06860000+kFrameBankOffset);
        gba_drawClassicFrame(pixels,palette,21);
        for(unsigned i=0;i<kFrameCapacity;++i)assert(c[i]==(0x8000|palette[pixels[i]]) && d[i]==c[i]);
        for(unsigned i=0;i<4;++i){assert(GFX_OAM_SUB[4*i]==(0x4C00|171));assert(GFX_OAM_SUB[4*i+1]==(0xC000|i*64));assert(GFX_OAM_SUB[4*i+2]==(0xF000|(768+i*8)));}
    }
    settings.enableCoherentFit=false;
    for(unsigned phase:{0u,1u}){
        settings.enablePhaseLock=phase;svc.ApplyDisplaySettings(settings);
        assert(windows[0][1]==2 && windows[0][3]==172 && REG_WINOUT_SUB==0 && REG_WININ_SUB==0x1418);
        assert(emu_zeroCopyBgMode==(ZERO_COPY_FIT_BG_MODE|0x401));
    }
    // Exercise both dynamic OAM layouts with the frame enabled. Matrix
    // positions must be unchanged and the first four frame objects stable.
    u16 frameAttrs[4][3];
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<3;++j)frameAttrs[i][j]=GFX_OAM_SUB[4*i+j];
    emu_ioRegisters[0]=0;emu_ioRegisters[1]=2;emu_ioRegisters[0xB]=0;
    scroll(0,0);gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
    for(unsigned phase=1;phase<=18;++phase)
    {
        scroll(phase,0);gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
        assert((GFX_OAM_SUB[4*4]&0x0F00)==0x0F00);
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<3;++j)assert(frameAttrs[i][j]==GFX_OAM_SUB[4*i+j]);
    }
    for(unsigned phase=1;phase<=18;++phase)
    {
        scroll(18,phase);gba_zeroCopyMotionOnCapture(ZERO_COPY_FIT_CAPTURE_C);
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<3;++j)assert(frameAttrs[i][j]==GFX_OAM_SUB[4*i+j]);
    }
    settings.scaledFrame=0;svc.ApplyDisplaySettings(settings);
    assert(emu_zeroCopyBgMode==ZERO_COPY_FIT_BG_MODE && REG_WINOUT_SUB==0);
    std::cout<<"PASS: top alignment Native/Fit Off/Focus/Coherent, identical coherent pixel coverage, two static bezel banks, BMP row orientation/palette/fallback, disabled frame restores original IRQ route\n";

}
