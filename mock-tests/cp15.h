#pragma once
#include "common.h"
#include <cassert>
extern const void* mockPixels;
extern unsigned mockPixelFlushes, mockVramFlushes, mockVramInvalidations;
inline void dc_flushRange(const void* p,u32 n){
    if(n==256*192*2){mockPixels=p;++mockPixelFlushes;}
    if(reinterpret_cast<uintptr_t>(p)>=0x06820000u && reinterpret_cast<uintptr_t>(p)<0x06840000u){
        assert(n==32 && (reinterpret_cast<uintptr_t>(p)&31)==0); ++mockVramFlushes;
    }
}
inline void dc_invalidateRange(void* p,u32 n){
    assert(p==(void*)0x06820000 && n==256*192*2); ++mockVramInvalidations;
}
inline void dc_drainWriteBuffer(){}
inline void dc_invalidateLine(void*){}
