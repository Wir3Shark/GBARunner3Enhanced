#include "persistence-io.h"
#include "Fat/ff.h"
#include "Fat/FsIpc.h"
#include <cassert>
#include <cstring>
unsigned mockWrites, mockSyncs, mockReads, mockSize;
bool mockFailWrite, mockCorruptWrite, mockFailSync, mockFailOpen;
unsigned char mockFile[1024];
u32 globalMenuTestSavedCpsr=0x10, REG_IPCSYNC;
extern "C" { volatile u32 vm_nestedIrqLevel=0; }
gba_save_shared_t gGbaSaveShared;
FRESULT f_open(FIL* f,const char* p,unsigned m){
    assert(!std::strcmp(p,"/_gba/gbarunner3-menu.cfg") && m==(FA_OPEN_ALWAYS|FA_READ|FA_WRITE));
    if(mockFailOpen)return FR_DISK_ERR;
    f->fptr=0;f->size=mockSize;return FR_OK;
}
FRESULT f_close(FIL*){return FR_OK;}
FRESULT f_lseek(FIL* f,unsigned o){assert(o<=1024); f->fptr=o;return FR_OK;}
FRESULT f_read(FIL* f,void* p,UINT n,UINT* count){
    assert(f->fptr+n<=mockSize); ++mockReads;std::memcpy(p,mockFile+f->fptr,n);f->fptr+=n;*count=n;return FR_OK;
}
FRESULT f_write(FIL* f,const void* p,UINT n,UINT* count){
    assert(f->fptr+n<=1024 && n==512 && f->fptr%512==0);++mockWrites;
    if(mockFailWrite){*count=0;return FR_DISK_ERR;}
    std::memcpy(mockFile+f->fptr,p,n);
    if(mockCorruptWrite)mockFile[f->fptr+10]^=0xff;
    f->fptr+=n;*count=n;
    if(f->fptr>mockSize)mockSize=f->fptr;
    f->size=mockSize;return FR_OK;
}
FRESULT f_sync(FIL*){++mockSyncs;return mockFailSync?FR_DISK_ERR:FR_OK;}
u32 fs_waitForCompletionOfCurrentTransaction(bool keep){
    assert(!keep && (REG_IPCSYNC&15)==((REG_IPCSYNC>>8)&15));return 0;
}
