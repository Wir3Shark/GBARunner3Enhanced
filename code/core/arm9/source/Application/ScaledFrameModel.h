#pragma once
#include <stdint.h>
#include <stddef.h>
#include "Application/Settings/Enums/GbaScalingMode.h"

inline constexpr int kTopAlignment=2;
inline constexpr int kFrameWidth=256;
inline constexpr int kFrameMaxRows=32;
inline constexpr int kFrameCapacity=kFrameWidth*kFrameMaxRows;
inline constexpr unsigned kFrameBankOffset=0x18000; // outside 256x192 capture
inline constexpr uint16_t kFrameBgOnC=0x4684; // 256x256 direct extended bitmap, 96 KiB base

constexpr int gba_alignedTop(int original, bool top, GbaScalingMode mode)
{
    return top && (mode==GbaScalingMode::Native || mode==GbaScalingMode::Fit)?kTopAlignment:original;
}
constexpr bool gba_frameSupported(GbaScalingMode mode,bool topScreen,bool zeroCopy)
{
    return topScreen && (mode==GbaScalingMode::Native || (mode==GbaScalingMode::Fit && zeroCopy));
}
constexpr unsigned gba_frameRows(int bottom)
{
    return bottom>=160 && bottom<192 ? unsigned(192-bottom):0;
}
constexpr uint16_t frameRgb(unsigned r,unsigned g,unsigned b)
{
    return r|(g<<5)|(b<<10);
}
constexpr uint32_t frameLe32(const uint8_t* p)
{
    return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
}
constexpr bool gba_frameBmpHeader(const uint8_t* h, size_t size)
{
    return size>=54 && h[0]=='B' && h[1]=='M' && frameLe32(h+14)==40 &&
        frameLe32(h+18)==256 && frameLe32(h+22)==192 &&
        h[26]==1 && h[27]==0 && h[28]==8 && h[29]==0 &&
        frameLe32(h+30)==0 && frameLe32(h+10)>=1078 &&
        (frameLe32(h+46)==0 || frameLe32(h+46)==256);
}
constexpr uint16_t gba_framePaletteColor(const uint8_t* p)
{
    return frameRgb(p[2]>>3,p[1]>>3,p[0]>>3);
}

// Simple original block lettering, not a reproduction of a logo asset.
constexpr uint8_t frameLetter(char c,unsigned row)
{
    const char letters[]="GAMEBOYDVNC";
    constexpr uint8_t glyphs[][7]={
        {14,17,16,23,17,17,14},{14,17,17,31,17,17,17},
        {17,27,21,21,17,17,17},{31,16,16,30,16,16,31},
        {30,17,17,30,17,17,30},{14,17,17,17,17,17,14},
        {17,17,10,4,4,4,4},{30,17,17,17,17,17,30},
        {17,17,17,17,17,10,4},{17,25,21,19,17,17,17},
        {14,17,16,16,16,17,14}
    };
    for(unsigned i=0;i<sizeof(letters)-1;++i) if(c==letters[i]) return glyphs[i][row];
    return 0;
}

inline void gba_drawClassicFrame(uint8_t* pixels,uint16_t* palette,unsigned rows)
{
    for(unsigned i=0;i<256;++i)palette[i]=0;
    for(unsigned i=0;i<kFrameCapacity;++i)pixels[i]=0;
    if(rows<7||rows>kFrameMaxRows)return;
    palette[1]=frameRgb(3,3,4);
    palette[2]=frameRgb(23,23,24);
    palette[3]=frameRgb(12,12,13);
    for(unsigned x=0;x<256;++x)pixels[x]=1;
    constexpr char label[]="GAME BOY ADVANCE";
    constexpr unsigned len=sizeof(label)-1;
    const unsigned scale=rows>=18?2:1;
    const unsigned x0=(256-(len*6-1)*scale)/2;
    const unsigned y0=(rows-7*scale)/2;
    for(unsigned i=0;i<len;++i)
        for(unsigned y=0;y<7;++y)
            for(unsigned x=0;x<5;++x)
                if(frameLetter(label[i],y)&(16u>>x))
                    for(unsigned dy=0;dy<scale;++dy)
                        for(unsigned dx=0;dx<scale;++dx)
                            pixels[(y0+y*scale+dy)*256+x0+(i*6+x)*scale+dx]=2;
}
