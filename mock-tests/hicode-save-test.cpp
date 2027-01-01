// Test the real save patch routing with synthetic ROM blocks. The ARM
// signature search and SD cache are mocked; no game data or target CP15.
#include "common.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <sys/mman.h>
#include "MemoryEmulator/RomDefs.h"
#include "SdCache/SdCacheDefs.h"
#include "MemFastSearch.h"
#include "Save/SaveSwi.h"
#include "Fat/ff.h"

FIL gFile{};
void* sav_swiTable[16]{};
alignas(4096) static u32 blocks[3][SDC_BLOCK_SIZE / sizeof(u32)];
static unsigned lookups;
static u32 pinnedAddress;
static constexpr u32 sig[]{0x76543210, 0x12345678, 0xdeadbeef, 0x87654321};
static constexpr u32 highBase=ROM_LINEAR_END_GBA_ADDRESS;

extern "C" const u32* mem_fastSearch16(const u32* data,u32 len,const u32* pattern)
{
    for (u32 i=0;i+16<=len;i+=4)
        if (!memcmp(data+i/4,pattern,16)) return data+i/4;
    return nullptr;
}

static const void* sdc_getRomBlock(u32 address)
{
    ++lookups;
    assert(address>=highBase && address<highBase+sizeof(blocks));
    assert((address-highBase)%SDC_BLOCK_SIZE==0);
    return blocks[(address-highBase)/SDC_BLOCK_SIZE];
}
static void* sdc_loadRomBlockForPatching(u32 address)
{
    assert(address>=highBase && address<highBase+sizeof(blocks));
    pinnedAddress=address;
    return reinterpret_cast<u8*>(blocks)+(address-highBase);
}

// Generated from Save.cpp by run-hicode.sh; compiled unmodified.
#include "save-patch-under-test.inc"

int main()
{
    auto* linear=static_cast<u32*>(mmap(reinterpret_cast<void*>(ROM_LINEAR_DS_ADDRESS),
        ROM_LINEAR_SIZE, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0));
    assert(linear!=MAP_FAILED);
    gFile.size=ROM_LINEAR_SIZE+sizeof(blocks);
    int handler=1, previous=2;
    // Prefer linear signature even when the same words exist in high ROM.
    memcpy(linear+4,sig,16);
    memcpy(blocks[1]+8,sig,16);
    assert(sav_tryPatchFunction(sig,3,&handler));
    assert(*reinterpret_cast<u16*>(linear+4)==SAVE_THUMB_SWI(3));
    assert(sav_swiTable[3]==&handler && lookups==0 && pinnedAddress==0);
    // A high-address signature requires pinning the precise ROM offset.
    sav_swiTable[4]=&previous;
    assert(sav_tryPatchFunction(sig,4,&handler));
    assert(lookups==2 && pinnedAddress==highBase+SDC_BLOCK_SIZE+32);
    assert(*reinterpret_cast<u16*>(blocks[1]+8)==SAVE_THUMB_SWI(4));
    assert(sav_swiTable[4]==&handler);
    // No match must not install a SWI or pin an unrelated code block.
    sav_swiTable[5]=&previous;
    const u32 lastPinned=pinnedAddress;
    lookups=0;
    assert(!sav_tryPatchFunction(sig,5,&handler));
    assert(lookups==3 && pinnedAddress==lastPinned && sav_swiTable[5]==&previous);
    // A ROM ending before the high region must not read high ROM at all.
    gFile.size=ROM_LINEAR_SIZE;
    lookups=0;
    assert(!sav_tryPatchFunction(sig,5,&handler) && lookups==0);
    munmap(linear,ROM_LINEAR_SIZE);
    std::cout<<"PASS: actual HiCode save patch routing: linear priority, high block pinning, missing signature, and ROM bounds (mock search/SD)\n";
}
