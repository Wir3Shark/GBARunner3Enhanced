#pragma once
#include "common.h"
#include "Save/Save.h"
#include "libtwl/ipc/ipcSync.h"
#include "Application/GlobalMenuSettings.h"
extern unsigned mockWrites, mockSyncs, mockReads, mockSize;
extern bool mockFailWrite, mockCorruptWrite, mockFailSync, mockFailOpen;
extern u32 globalMenuTestSavedCpsr;
extern "C" volatile u32 vm_nestedIrqLevel;
extern unsigned char mockFile[1024];
