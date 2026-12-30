#pragma once
#include "AdvancedMenuModel.h"
#include "Settings/AppSettings.h"

// Keep the original numeric deadline unless its boolean guard is changed.
// ON selects the v0.12.3 conservative 208 deadline; OFF uses the general deadline.
[[gnu::section(".ewram.text"), gnu::noinline]] static uint32_t advancedFlags(const AppSettings& app)
{
    const auto& d = app.displaySettings;
    const auto& r = app.runSettings;
    return (uint32_t(!!d.enableBottomMenuTouch) << AdvTouch) |
        (uint32_t(!!d.enableBottomMenuTouchWake) << AdvTouchWake) |
        (uint32_t(!!d.enableBottomMenuStatusExtras) << AdvStatus) |
        (uint32_t(!!d.enableBitmapMenuArm9Priority) << AdvBitmapPriority) |
        (uint32_t(!!d.phaseLockSampleCompletedFrame) << AdvCompletedFrame) |
        (uint32_t(d.bitmapCaptureVBlankDeadline < 220) << AdvBitmapGuard) |
        (uint32_t(!!r.enableJit) << AdvJit) |
        (uint32_t(!!r.enableRomInstructionCache) << AdvRomICache) |
        (uint32_t(!!r.enableWramInstructionCache) << AdvWramICache) |
        (uint32_t(!!r.enableEWramDataCache) << AdvEwramDCache) |
        (uint32_t(!!r.enableIWramDataCache) << AdvIwramDCache) |
        (uint32_t(!!r.skipBiosIntro) << AdvSkipBios);
}
[[gnu::always_inline]] inline void applyAdvancedFlags(AppSettings& app, AdvancedPreferences prefs)
{
    prefs=visibleAdvanced(prefs);
    auto& d = app.displaySettings;
    auto& r = app.runSettings;
    #define ADV_APPLY(flag, value) if (prefs.mask & (1u << flag)) value = !!(prefs.enabled & (1u << flag))
    ADV_APPLY(AdvTouch, d.enableBottomMenuTouch);
    ADV_APPLY(AdvTouchWake, d.enableBottomMenuTouchWake);
    ADV_APPLY(AdvStatus, d.enableBottomMenuStatusExtras);
    ADV_APPLY(AdvBitmapPriority, d.enableBitmapMenuArm9Priority);
    ADV_APPLY(AdvCompletedFrame, d.phaseLockSampleCompletedFrame);
    if (prefs.mask & (1u << AdvBitmapGuard))
        d.bitmapCaptureVBlankDeadline = prefs.enabled & (1u << AdvBitmapGuard) ? 208 : 220;
    ADV_APPLY(AdvJit, r.enableJit);
    ADV_APPLY(AdvRomICache, r.enableRomInstructionCache);
    ADV_APPLY(AdvWramICache, r.enableWramInstructionCache);
    ADV_APPLY(AdvEwramDCache, r.enableEWramDataCache);
    ADV_APPLY(AdvIwramDCache, r.enableIWramDataCache);
    ADV_APPLY(AdvSkipBios, r.skipBiosIntro);
    #undef ADV_APPLY
}
