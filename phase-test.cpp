#include <cassert>
#include <iostream>
#include "Application/GbaPhaseLock.h"
#include "Application/GbaScalingGeometry.h"

static void checkPattern(unsigned phase)
{
    unsigned count[240]{};
    for (unsigned x=0;x<256;++x)
    {
        unsigned source=(240*x+gba_phaseReferenceX(phase))/256;
        assert(source<240);
        ++count[source];
    }
    unsigned duplicates=0;
    for(unsigned j=0;j<240;++j)
    {
        assert(count[j]==(j%15==phase ? 2u : 1u));
        duplicates+=count[j]==2;
    }
    assert(duplicates==16);
}
static void checkVerticalPattern(unsigned phase)
{
    constexpr auto g=gba_getScalingGeometry(GbaScalingMode::Fit,true);
    static_assert(g.top==11 && g.height==170 && g.stepY==241);
    unsigned count[160]{};
    for(int y=g.top; y<g.top+g.height; ++y)
    {
        const int source=(g.ReferenceY()+y*g.stepY+static_cast<int>(gba_phaseReferenceY(phase)))/256;
        assert(source>=0 && source<160);
        assert(source==((16*(y-g.top)+static_cast<int>(phase))/17));
        ++count[source];
    }
    unsigned duplicates=0;
    for(unsigned j=0;j<160;++j)
    {
        assert(count[j]==(j%16==phase ? 2u : 1u));
        duplicates+=count[j]==2;
    }
    assert(duplicates==10);
}

static void checkCenteredStretchY(unsigned phaseY)
{
    unsigned countY[160]{};
    unsigned errors=0;
    int previous=-1;
    for(unsigned y=0;y<192;++y)
    {
        unsigned source=(213*y+gba_stretchPhaseReferenceCentered(phaseY))/256;
        unsigned exact=(5*y+phaseY)/6;
        assert(source<160);
        assert(static_cast<int>(source)-previous>=0 && static_cast<int>(source)-previous<=1);
        previous=source;
        if(source!=exact)
        {
            assert(y<30 || y>=162);
            assert(source+1==exact || source==exact+1);
            ++errors;
        }
        ++countY[source];
    }
    assert(errors==10);
    unsigned duplicated=0;
    for(unsigned n:countY){assert(n==1 || n==2);duplicated+=n==2;}
    assert(duplicated==32);
}

// Test the local correction for every world phase. Outside the focus
// rectangle there must be no change from the camera-locked sampler.
// Along the protected axis every complete source row/column still
// appears. Across the orthogonal edges the mismatch is at most one
// native pixel and occurs only within the local window.
static void checkFocusFit(unsigned phase)
{
    constexpr auto g=gba_getScalingGeometry(GbaScalingMode::Fit,true);
    unsigned changed=0;
    for(int x=0;x<256;++x)
    {
        unsigned count[160]{};
        int previous=-1;
        for(int y=g.top;y<g.top+g.height;++y)
        {
            const bool local=x>=GBA_FOCUS_X0 && x<GBA_FOCUS_X1 &&
                y>=GBA_FOCUS_FIT_Y0 && y<GBA_FOCUS_FIT_Y1;
            const unsigned p=local?GBA_FOCUS_FIT_PHASE:phase;
            const int world=(g.ReferenceY()+y*g.stepY+gba_phaseReferenceY(phase))/256;
            const int source=(g.ReferenceY()+y*g.stepY+gba_phaseReferenceY(p))/256;
            assert(source>=0 && source<160);
            assert(source>=previous && source-previous<=1);
            if(source!=world)
            {
                assert(local && (source-world==1 || world-source==1));
                ++changed;
            }
            previous=source;
            ++count[source];
        }
        for(unsigned n:count) assert(n==1 || n==2);
    }
    assert(changed<=32*34);
    if(phase!=GBA_FOCUS_FIT_PHASE) assert(changed>0);
}

static void checkFocusStretch(unsigned phase)
{
    unsigned changed=0;
    for(int y=0;y<192;++y)
    {
        unsigned count[240]{};
        int previous=-1;
        for(int x=0;x<256;++x)
        {
            const bool local=x>=GBA_FOCUS_X0 && x<GBA_FOCUS_X1 &&
                y>=GBA_FOCUS_STRETCH_Y0 && y<GBA_FOCUS_STRETCH_Y1;
            const unsigned p=local?GBA_FOCUS_STRETCH_PHASE:phase;
            const int world=(240*x+gba_phaseReferenceX(phase))/256;
            const int source=(240*x+gba_phaseReferenceX(p))/256;
            assert(source>=0 && source<240 && source>=previous && source-previous<=1);
            if(source!=world)
            {
                assert(local && (source-world==1 || world-source==1));
                ++changed;
            }
            previous=source;
            ++count[source];
        }
        for(unsigned n:count) assert(n==1 || n==2);
    }
    assert(changed<=32*48);
    if(phase!=GBA_FOCUS_STRETCH_PHASE) assert(changed>0);
}

template<unsigned Period, unsigned RefStep>
static void checkCompletedFrame()
{
    for(unsigned mask : {255u,511u})
    {
        GbaAxisPhaseLockState<Period,RefStep> state;
        int world=0;
        for(unsigned i=0;i<4096;++i)
        {
            const bool copied=i && i%7!=0;
            const auto old=state.Reference();
            state.OnCapture(copied,{static_cast<unsigned>(world)&mask,mask},true);
            if(copied) assert((static_cast<int>(state.Reference()/RefStep)+world)%static_cast<int>(Period)==0);
            else assert(state.Reference()==old);
            world += i%160<80 ? 2 : -3;
        }
        state.OnCapture(true,{},true);
        assert(state.Reference()==0);
    }
}

static void checkDiagonal()
{
    for(unsigned maskX : {255u,511u})
    for(unsigned maskY : {255u,511u})
    {
        GbaPhaseLockState x;
        GbaVerticalPhaseLockState y;
        int worldX=500,worldY=-20,previousX=worldX,previousY=worldY;
        for(unsigned frame=0;frame<1024;++frame)
        {
            const bool copied=frame && frame%7!=0;
            const auto oldX=x.Reference(),oldY=y.Reference();
            x.OnCapture(copied,{static_cast<unsigned>(worldX)&maskX,maskX});
            y.OnCapture(copied,{static_cast<unsigned>(worldY)&maskY,maskY});
            if(copied)
            {
                // modulo wrap changes the absolute origin by a multiple
                // of map width; compare relative to the initial anchor.
                const int originX=500-static_cast<int>(500&maskX);
                assert((static_cast<int>(x.Reference()/16)+previousX-originX)%15==0);
                assert((static_cast<int>(y.Reference()/15)+previousY)%16==0);
            }
            else {assert(x.Reference()==oldX);assert(y.Reference()==oldY);}
            previousX=worldX;previousY=worldY;
            worldX+=(frame%80<40?2:-2);
            worldY+=(frame%100<50?1:-1);
        }
    }
}

static void checkSeamless(GbaScalingMode mode)
{
    const auto geo=gba_getScalingGeometry(mode,true);
    const auto refs=gba_getSeamlessReferences(mode);
    unsigned originals[160][240]{};
    unsigned mixed=0;
    for(int y=geo.top;y<geo.top+geo.height;++y)
        for(int x=0;x<256;++x) {
            const int x0=(geo.stepX*x+refs.x0)/256,x1=(geo.stepX*x+refs.x1)/256;
            const int y0=(geo.stepY*y+refs.y0)/256,y1=(geo.stepY*y+refs.y1)/256;
            assert(x0>=0 && x1<240 && x1-x0>=0 && x1-x0<=1);
            assert(y0>=0 && y1<160 && y1-y0>=0 && y1-y0<=1);
            if(x0==x1 && y0==y1) ++originals[y0][x0]; else ++mixed;
        }
    for(auto& row:originals) for(unsigned n:row) assert(n==1);
    assert(mixed==static_cast<unsigned>(256*geo.height-240*160));
}
static void checkSmoothFit(unsigned strength)
{
    const auto geo=gba_getScalingGeometry(GbaScalingMode::Fit,true);
    const auto r=gba_getSmoothFitReferences(strength);
    const int delta=strength==1?32:strength==3?128:64;
    assert(r.x1-r.x0==delta && r.y1-r.y0==delta);
    for(int top : {0,2,geo.top})
    {
        unsigned first[160][240]{}, second[160][240]{};
        int yref0=r.y0-(top-geo.top)*geo.stepY;
        int yref1=r.y1-(top-geo.top)*geo.stepY;
        unsigned mixed=0;
        for(int y=top;y<top+geo.height;++y)
            for(int x=0;x<geo.width;++x)
            {
                const int x0=(geo.stepX*x+r.x0)/256,x1=(geo.stepX*x+r.x1)/256;
                const int y0=(geo.stepY*y+yref0)/256,y1=(geo.stepY*y+yref1)/256;
                assert(x0>=0 && x1<240 && x1-x0>=0 && x1-x0<=1);
                assert(y0>=0 && y1<160 && y1-y0>=0 && y1-y0<=1);
                ++first[y0][x0]; ++second[y1][x1];
                mixed+=(x0!=x1 || y0!=y1);
            }
        for(auto& row:first) for(unsigned n:row) assert(n>=1);
        for(auto& row:second) for(unsigned n:row) assert(n>=1);
        assert(mixed>256u*geo.height-240u*160u);
    }
}
int main()
{
    checkSeamless(GbaScalingMode::Fit);
    checkSeamless(GbaScalingMode::Stretch);
    for(unsigned strength : {1u,2u,3u}) checkSmoothFit(strength);
    std::cout<<"PASS: Smooth Fit at 1/8, 1/4 and 1/2 pixel separation; both taps cover all 38400 source pixels, all alignments in range\n";
    for(unsigned p=0;p<15;++p) checkPattern(p);
    for(unsigned p=0;p<16;++p) checkVerticalPattern(p);
    for(unsigned p=0;p<5;++p) checkCenteredStretchY(p);
    checkCompletedFrame<15,16>();
    checkCompletedFrame<16,15>();
    checkCompletedFrame<5,1>();
    checkDiagonal();
    static_assert(gba_nextPhaseLockMode(GbaPhaseLockMode::Off)==GbaPhaseLockMode::Focus);
    static_assert(gba_nextPhaseLockMode(GbaPhaseLockMode::Focus)==GbaPhaseLockMode::Seamless);
    static_assert(gba_nextPhaseLockMode(GbaPhaseLockMode::Seamless)==GbaPhaseLockMode::Smooth);
    static_assert(gba_nextPhaseLockMode(GbaPhaseLockMode::Smooth)==GbaPhaseLockMode::Off);
    for(unsigned p=0;p<16;++p) checkFocusFit(p);
    for(unsigned p=0;p<15;++p) checkFocusStretch(p);
    static_assert(gba_getScalingGeometry(GbaScalingMode::Fit).height==171);
    static_assert(gba_getScalingGeometry(GbaScalingMode::Stretch,true).height==192);
    static_assert(gba_getScalingGeometry(GbaScalingMode::Native,true).height==160);
    for(unsigned mask : {255u,511u})
    {
        GbaPhaseLockState state;
        for(int world=0;world<2048;++world)
        {
            state.OnCapture(world!=0,{static_cast<unsigned>(world)&mask,mask});
            if(world)
                assert((state.Reference()/16+static_cast<unsigned>(world-1))%15==0);
        }
        for(int world=2046;world>=-2048;--world)
        {
            state.OnCapture(true,{static_cast<unsigned>(world)&mask,mask});
            assert((static_cast<int>(state.Reference()/16)+world+1)%15==0);
        }
    }
    GbaPhaseLockState s;
    assert(!s.OnCapture(false,{10,255}));
    assert(s.OnCapture(true,{11,255}));
    assert(s.Reference()==5*16);
    assert(!s.OnCapture(false,{12,255})); // missed copy, keep current phase
    assert(s.Reference()==5*16);
    assert(s.OnCapture(true,{13,255}));
    assert(s.Reference()==3*16); // presented 12, not 13 or skipped 11
    s.OnCapture(false,{});
    assert(s.OnCapture(true,{}));
    assert(s.Reference()==0);
    s.OnCapture(false,{510,511});
    s.OnCapture(true,{4,511});
    assert(s.Reference()==0);
    s.OnCapture(true,{5,511});
    assert(s.Reference()==9*16);
    s.Reset();
    assert(s.Reference()==0);
    std::cout<<"PASS: exact 15:16 horizontal, 16:17 Fit, centered Stretch error bound, local FOCUS confinement and full source coverage, both timing modes, diagonal movement, wrap, reverse, missed copies, reset, four-state menu and exhaustive seamless source coverage\n";
}
