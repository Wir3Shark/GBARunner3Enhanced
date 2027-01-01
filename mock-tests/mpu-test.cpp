#include "common.h"
#include "MemoryProtectionUnit.h"
#include <cassert>
#include <iostream>

struct Region {
    u32 config;
    MpuAccessPermission data, code;
    bool dc, ic, buf;
};
static Region regions[8];
extern "C" void mpu_setRegionBaseAndSize(MpuRegion n,u32 v){regions[n].config=v;}
extern "C" void mpu_setRegionDataAccessPermission(MpuRegion n,MpuAccessPermission v){regions[n].data=v;}
extern "C" void mpu_setRegionInstructionAccessPermission(MpuRegion n,MpuAccessPermission v){regions[n].code=v;}
extern "C" void mpu_setRegionInstructionCacheEnable(MpuRegion n,bool v){regions[n].ic=v;}
extern "C" void mpu_setRegionDataCacheEnable(MpuRegion n,bool v){regions[n].dc=v;}
extern "C" void mpu_setRegionDataBufferability(MpuRegion n,bool v){regions[n].buf=v;}
extern "C" void setupMemoryProtection();

int main(){
    setupMemoryProtection();
    // The MPU's highest matching region wins; the original GBA regions
    // still override cached main RAM.
    const u32 expectedCfg[]={0x3f,0x0200002b,0x0600002d,0x02200029,
                            0x0640001d,0x06800027,0x0300002f,0x02000023};
    const MpuAccessPermission expectedData[]={
        MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,
        MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,MPU_ACCESS_PERMISSION_USER_READ_PRIV_WRITE,
        #ifdef GBAR3_HICODE_CACHE_MAPPING
        MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,
#else
        MPU_ACCESS_PERMISSION_USER_READ_PRIV_WRITE,
#endif
        MPU_ACCESS_PERMISSION_USER_READ_PRIV_WRITE,
        MPU_ACCESS_PERMISSION_READ_WRITE,MPU_ACCESS_PERMISSION_READ_WRITE};
    const MpuAccessPermission expectedCode[]={
        MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,
        MPU_ACCESS_PERMISSION_PRIV_READ_WRITE,MPU_ACCESS_PERMISSION_USER_READ_PRIV_WRITE,
        MPU_ACCESS_PERMISSION_USER_READ_PRIV_WRITE,MPU_ACCESS_PERMISSION_READ_WRITE,
        MPU_ACCESS_PERMISSION_READ_WRITE,MPU_ACCESS_PERMISSION_READ_WRITE};
    for(int i=0;i<8;i++){
        assert(regions[i].config==expectedCfg[i]);
        assert(regions[i].data==expectedData[i]);
        assert(regions[i].code==expectedCode[i]);
        assert(regions[i].dc==(i==1||i==3||i==5));
        assert(regions[i].ic==(i==1||i>=3));
        assert(regions[i].buf==(i==2||i==4||i==5));
    }
    // The menu's linker-reserved surface is outside every cached region.
    // Walk all 32-byte lines, checking actual ARM946 MPU region precedence.
    for (uint64_t address=0x02600000; address<0x02619000; address+=32) {
        int region=-1;
        for(int i=0;i<8;++i) {
            const uint64_t size=uint64_t(1)<<(((regions[i].config>>1)&31)+1);
            const uint64_t base=uint64_t(regions[i].config)&~(size-1);
            if((regions[i].config&1) && address>=base && address<base+size)
                region=i;
        }
        assert(region==0 && !regions[region].dc && !regions[region].buf);
    }
    std::cout<<"PASS: DSi menu surface is uncached/unbuffered under actual MPU configuration\n";
    #ifdef GBAR3_HICODE_CACHE_MAPPING
    std::cout<<"PASS: HiCode region-4 data restriction and privileged EWRAM instruction cache; other guest permissions preserved\n";
#else
    std::cout<<"PASS: legacy region-4 data permission and privileged EWRAM instruction cache\n";
#endif
}
