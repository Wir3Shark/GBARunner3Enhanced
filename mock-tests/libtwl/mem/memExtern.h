#pragma once
#include "common.h"
#define REG_EXMEMCNT (*(vu16*)0x04000204)
#define EXMEMCNT_MAIN_MEM_PRIO_ARM7 (1 << 15)
#define EXMEMCNT_MAIN_MEM_PRIO_ARM9 0
inline void mem_setMainMemoryPriority(u32 prio) {
    REG_EXMEMCNT = (REG_EXMEMCNT & ~EXMEMCNT_MAIN_MEM_PRIO_ARM7) | prio;
}
