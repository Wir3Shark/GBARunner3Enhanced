#include "common.h"
#include <string.h>
#include <libtwl/ipc/ipcSync.h>
#include "Fat/ff.h"
#include "Fat/FsIpc.h"
#include "Save/Save.h"
#include "cp15.h"
#include "GlobalMenuSettings.h"

#pragma GCC optimize("Oz")

extern "C" volatile u32 vm_nestedIrqLevel;
#ifdef GBAR3_TEST
extern u32 globalMenuTestSavedCpsr;
#endif

// All persistence I/O uses regular FatFs. The file is allocated before
// emulation and never resized at runtime. Keep new storage out of VRAM A.
[[gnu::section(".ewram.bss")]] alignas(32) static FIL sFile;
[[gnu::section(".ewram.bss")]] static MenuSettingsRecord sRecord;
[[gnu::section(".ewram.bss")]] static MenuPreferences sSaved, sDesired;
[[gnu::section(".ewram.bss")]] static AdvancedPreferences sSavedAdvanced, sDesiredAdvanced;
[[gnu::section(".ewram.bss")]] static LayoutPreferences sSavedLayout, sDesiredLayout;
[[gnu::section(".ewram.bss")]] static u32 sSavedSmoothStrength, sDesiredSmoothStrength;
[[gnu::section(".ewram.bss")]] static u32 sGeneration;
[[gnu::section(".ewram.bss")]] static unsigned sActiveSlot, sPendingFrames;
[[gnu::section(".ewram.bss")]] static bool sReady, sPending, sError;

#define MENU_CODE [[gnu::section(".ewram.text"), gnu::noinline]]

MENU_CODE static bool readSlot(unsigned slot)
{
    UINT count = 0;
    memset(static_cast<void*>(&sRecord), 0, sizeof(sRecord));
    return f_lseek(&sFile, slot * sizeof(sRecord)) == FR_OK &&
        f_read(&sFile, &sRecord, sizeof(sRecord), &count) == FR_OK &&
        count == sizeof(sRecord);
}

MENU_CODE static bool writeSlot(unsigned slot)
{
    UINT count = 0;
    return f_lseek(&sFile, slot * sizeof(sRecord)) == FR_OK &&
        f_write(&sFile, &sRecord, sizeof(sRecord), &count) == FR_OK &&
        count == sizeof(sRecord);
}

MENU_CODE MenuPreferences globalMenuLoad(MenuPreferences fallback)
{
    sSaved = fallback;
    sSavedAdvanced = {};
    sSavedLayout = {};
    sSavedSmoothStrength = 0;
    sReady = sPending = false;
    sError = true;
    sActiveSlot = 1; // first commit goes to slot 0
    sGeneration = 0;
    if (f_open(&sFile, "/_gba/gbarunner3-menu.cfg", FA_OPEN_ALWAYS | FA_READ | FA_WRITE) != FR_OK)
        return fallback;

    if (f_size(&sFile) == 0)
    {
        memset(static_cast<void*>(&sRecord), 0, sizeof(sRecord));
        if (!writeSlot(0) || !writeSlot(1) || f_sync(&sFile) != FR_OK)
        {
            f_close(&sFile);
            return fallback;
        }
    }
    if (f_size(&sFile) != 2 * sizeof(sRecord))
    {
        f_close(&sFile);
        return fallback;
    }

    bool found = false;
    for (unsigned slot = 0; slot < 2; ++slot)
    {
        if (!readSlot(slot))
        {
            f_close(&sFile);
            sSaved = fallback;
            sSavedAdvanced = {};
            sSavedLayout = {};
            sSavedSmoothStrength = 0;
            return fallback;
        }
        if (sRecord.IsValid() && (!found || MenuSettingsRecord::IsNewer(sRecord.generation, sGeneration)))
        {
            found = true;
            sGeneration = sRecord.generation;
            sSaved = sRecord.preferences;
            sSavedAdvanced = sRecord.advanced;
            sSavedLayout = sRecord.layout;
            sSavedSmoothStrength = sRecord.smoothStrength;
            sActiveSlot = slot;
        }
    }
    sReady = true;
    sError = false;
    return sSaved;
}

MENU_CODE AdvancedPreferences globalMenuGetAdvanced() { return sSavedAdvanced; }

MENU_CODE LayoutPreferences globalMenuGetLayout() { return sSavedLayout; }

MENU_CODE uint32_t globalMenuGetSmoothStrength() { return sSavedSmoothStrength; }

MENU_CODE void globalMenuStage(MenuPreferences preferences, AdvancedPreferences advanced, LayoutPreferences layout, uint32_t smoothStrength)
{
    if (!preferences.IsValid() || !advanced.IsValid() || !layout.IsValid() || smoothStrength>3) return;
    sDesired = preferences;
    sDesiredAdvanced = advanced;
    sDesiredLayout = layout;
    sDesiredSmoothStrength = smoothStrength;
    sPendingFrames = 0;
    sPending = !(sDesired == sSaved) || !(sDesiredAdvanced == sSavedAdvanced) || !(sDesiredLayout == sSavedLayout) || sDesiredSmoothStrength != sSavedSmoothStrength;
    if (sPending && !sReady)
    {
        sError = true;
        sPending = false;
    }
}

MENU_CODE bool globalMenuSavePending() { return sPending; }
MENU_CODE bool globalMenuSaveError() { return sError; }

MENU_CODE static bool safeToSave()
{
    // This callback runs in the physical VBlank IRQ. Never enter FatFs
    // while a native save/ROM helper is suspended (including guest IRQ
    // yielding), or when an ARM7 filesystem transaction is still busy.
    u32 savedCpsr;
#ifdef GBAR3_TEST
    savedCpsr = globalMenuTestSavedCpsr;
#else
    asm volatile("mrs %0, spsr" : "=r"(savedCpsr));
#endif
    if ((savedCpsr & 0x1F) != 0x10 || vm_nestedIrqLevel != 0)
        return false;
    const u32 sync = REG_IPCSYNC;
    if (((sync >> IPCSYNC_LOCAL_DATA_SHIFT) & 0xF) != (sync & IPCSYNC_REMOTE_DATA_MASK))
        return false;
    dc_invalidateLine(&gGbaSaveShared);
    if (gGbaSaveShared.saveState == GBA_SAVE_STATE_WRITE)
        return false;
    return true;
}

MENU_CODE void globalMenuPoll()
{
    if (!sPending || !sReady) return;
    if (!safeToSave())
    {
        if (++sPendingFrames >= 300)
        {
            // Do not block the reset request forever if the game is
            // continuously busy. Preserve the last committed settings.
            sPending = false;
            sError = true;
        }
        return;
    }
    // The interrupted guest cannot run during this commit. This is the
    // same IRQ context used by the existing SRAM flush. No nested IRQs.
    fs_waitForCompletionOfCurrentTransaction(false);
    const unsigned slot = sActiveSlot ^ 1u;
    const u32 generation = sGeneration + 1;
    memset(static_cast<void*>(&sRecord), 0, sizeof(sRecord));
    sRecord.magic = MenuSettingsRecord::Magic;
    sRecord.generation = generation;
    sRecord.preferences = sDesired;
    sRecord.checksum = sRecord.Checksum();
    sRecord.advancedMagic = MenuSettingsRecord::AdvancedMagic;
    sRecord.advanced = sDesiredAdvanced;
    sRecord.advancedChecksum = sRecord.AdvancedChecksum();
    sRecord.layoutMagic = MenuSettingsRecord::LayoutMagic;
    sRecord.layout = sDesiredLayout;
    sRecord.layoutChecksum = sRecord.LayoutChecksum();
    if (sDesiredSmoothStrength)
    {
        sRecord.smoothMagic=MenuSettingsRecord::SmoothMagic;
        sRecord.smoothStrength=sDesiredSmoothStrength;
        sRecord.smoothChecksum=sRecord.SmoothChecksum();
    }
    // Verify by a separate read. The last known-good slot is untouched.
    if (writeSlot(slot) && f_sync(&sFile) == FR_OK && readSlot(slot) &&
        sRecord.IsValid() && sRecord.generation == generation && sRecord.preferences == sDesired &&
        sRecord.advanced == sDesiredAdvanced && sRecord.layout == sDesiredLayout && sRecord.smoothStrength == sDesiredSmoothStrength)
    {
        sSaved = sDesired;
        sSavedAdvanced = sDesiredAdvanced;
        sSavedLayout = sDesiredLayout;
        sSavedSmoothStrength = sDesiredSmoothStrength;
        sGeneration = generation;
        sActiveSlot = slot;
        sError = false;
    }
    else
    {
        sError = true;
        sReady = false; // don't repeatedly hit a faulting card during gameplay
    }
    sPending = false;
}
