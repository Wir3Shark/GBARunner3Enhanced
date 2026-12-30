#pragma once
#include <stdint.h>

// Only explicitly changed flags override JSON. The saved values are applied
// at the next launch, before emulator initialization.
enum AdvancedFlag : unsigned
{
    AdvTouch, AdvTouchWake, AdvStatus, AdvBitmapPriority, AdvCompletedFrame,
    AdvBitmapGuard, AdvJit, AdvRomICache, AdvWramICache, AdvEwramDCache,
    AdvIwramDCache, AdvSkipBios, AdvFlagCount
};
constexpr uint32_t kAdvancedMask = (1u << AdvFlagCount) - 1;
struct AdvancedPreferences
{
    uint32_t mask = 0, enabled = 0;
    [[gnu::always_inline]] constexpr bool IsValid() const
    {
        return !(mask & ~kAdvancedMask) && !(enabled & ~mask);
    }
    [[gnu::always_inline]] constexpr uint32_t Effective(uint32_t base) const
    {
        return (base & ~mask) | enabled;
    }
    [[gnu::always_inline]] constexpr bool operator==(const AdvancedPreferences& rhs) const
    {
        return mask == rhs.mask && enabled == rhs.enabled;
    }
    [[gnu::always_inline]] constexpr void Toggle(unsigned flag, uint32_t base)
    {
        if (flag >= AdvFlagCount) return;
        const uint32_t bit = 1u << flag;
        const uint32_t desired = Effective(base) ^ bit;
        // Setting a value explicitly makes it global, even if it happens
        // to match this game's JSON default. RESET restores inheritance.
        mask |= bit;
        enabled = (enabled & ~bit) | (desired & bit);
    }
};

// Debug guard flags remain JSON-only; do not apply stale menu overrides.
constexpr uint32_t kVisibleAdvancedMask=kAdvancedMask &
    ~((1u<<AdvBitmapPriority)|(1u<<AdvCompletedFrame)|(1u<<AdvBitmapGuard));
constexpr AdvancedPreferences visibleAdvanced(AdvancedPreferences p)
{
    return {p.mask&kVisibleAdvancedMask,p.enabled&kVisibleAdvancedMask};
}
constexpr unsigned kAdvancedPages = 3;
constexpr unsigned kAdvancedNoPage = 3;
constexpr unsigned kAdvBack = 6, kAdvReset = 7, kAdvNext = 8, kAdvNone = 9;
constexpr unsigned advancedRows(unsigned page) { return page==0 ? 5 : page==1 ? 4 : 5; }
constexpr unsigned advancedFlag(unsigned page,unsigned row)
{
    constexpr unsigned ui[]={AdvTouch,AdvTouchWake,AdvStatus,AdvSkipBios};
    constexpr unsigned core[]={AdvJit,AdvRomICache,AdvWramICache,AdvEwramDCache,AdvIwramDCache};
    return page==1 && row<4 ? ui[row] : page==2 && row<5 ? core[row] : AdvFlagCount;
}
[[gnu::always_inline]] constexpr unsigned advancedHit(unsigned page, int x, int y)
{
    if (x < 8 || x >= 248) return kAdvNone;
    if (y >= 152 && y < 176)
        return x < 88 ? kAdvBack : (x < 168 ? kAdvReset : kAdvNext);
    if (page < kAdvancedPages && y >= 40 && y < 40+int(advancedRows(page))*16)
        return (y - 40) / 16;
    return kAdvNone;
}
[[gnu::always_inline]] constexpr unsigned nextAdvancedFocus(unsigned page, unsigned focus)
{
    if (focus >= kAdvNext) return 0;
    if (focus < kAdvBack && focus+1 >= advancedRows(page)) return kAdvBack;
    return focus + 1;
}
