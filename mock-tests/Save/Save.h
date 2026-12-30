#pragma once
#include "common.h"
#define GBA_SAVE_STATE_CLEAN 0
#define GBA_SAVE_STATE_WRITE 3
struct gba_save_shared_t {volatile u8 saveState;};
extern gba_save_shared_t gGbaSaveShared;
