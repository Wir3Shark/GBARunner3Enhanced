#pragma once
#include "common.h"
using UINT = unsigned;
enum FRESULT { FR_OK, FR_DISK_ERR };
constexpr unsigned FA_OPEN_ALWAYS=16, FA_READ=1, FA_WRITE=2;
struct FIL { unsigned fptr, size; };
#define f_size(fp) ((fp)->size)
FRESULT f_open(FIL*,const char*,unsigned);
FRESULT f_close(FIL*);
FRESULT f_read(FIL*,void*,UINT,UINT*);
FRESULT f_write(FIL*,const void*,UINT,UINT*);
FRESULT f_lseek(FIL*,unsigned);
FRESULT f_sync(FIL*);
