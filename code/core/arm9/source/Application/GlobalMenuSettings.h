#pragma once
#include <stdint.h>
#include <stddef.h>
#include "AdvancedMenuModel.h"
#include "Settings/Enums/GbaColorCorrection.h"

// The original five quick-menu preferences retain their on-disk layout.
// Advanced overrides are stored in a separately checked extension.
struct MenuPreferences
{
    uint32_t scaling, phaseLock, brightness, color, forceDSClock;
    constexpr bool operator==(const MenuPreferences& rhs) const
    {
        return scaling == rhs.scaling && phaseLock == rhs.phaseLock &&
            brightness == rhs.brightness && color == rhs.color && forceDSClock == rhs.forceDSClock;
    }
    [[gnu::always_inline]] constexpr bool IsValid() const
    {
        return scaling >= 1 && scaling <= 3 && phaseLock <= 3 &&
            brightness >= 1 && brightness <= 16 && color <= static_cast<uint32_t>(GbaColorCorrection::Agb001Vivid) && forceDSClock <= 1;
    }
};

// Optional, individually inherited bezel/scaler fields in the old
// reserved space. Older versions ignore this extension.
enum LayoutFlag : uint32_t { LayoutAlign=1, LayoutFrame=2, LayoutCoherent=4 };
struct LayoutPreferences
{
    uint32_t mask=0, align=0, frame=0, coherent=0;
    constexpr bool operator==(const LayoutPreferences& rhs) const
    {
        return mask==rhs.mask && align==rhs.align && frame==rhs.frame && coherent==rhs.coherent;
    }
    constexpr bool IsValid() const
    {
        return !(mask & ~7u) && align<=1 && frame<=2 && coherent<=1 &&
            ((mask&LayoutAlign)||!align) && ((mask&LayoutFrame)||!frame) &&
            ((mask&LayoutCoherent)||!coherent);
    }
};

// One record per sector, so updating one slot cannot overwrite the other
// through a partial-sector read/modify/write. No pointers or ABI-dependent bools.
struct alignas(32) MenuSettingsRecord
{
    uint32_t magic, generation;
    MenuPreferences preferences;
    uint32_t checksum;
    // The old five-field record stays byte-for-byte compatible.
    uint32_t advancedMagic;
    AdvancedPreferences advanced;
    uint32_t advancedChecksum;
    uint32_t layoutMagic;
    LayoutPreferences layout;
    uint32_t layoutChecksum;
    // Separate optional extension: old readers ignore these reserved bytes.
    uint32_t smoothMagic, smoothStrength, smoothChecksum;
    uint32_t reserved[107];
    static constexpr uint32_t SmoothMagic = 0x31534247; // GBS1
    constexpr uint32_t SmoothChecksum() const
    {
        return ((LayoutChecksum() ^ SmoothMagic) * 16777619u ^ smoothStrength) * 16777619u;
    }
    constexpr bool SmoothValid() const
    {
        return smoothMagic==0 ? smoothStrength==0 && smoothChecksum==0 :
            smoothMagic==SmoothMagic && smoothStrength>=1 && smoothStrength<=3 && smoothChecksum==SmoothChecksum();
    }
    static constexpr uint32_t LayoutMagic = 0x314C4247; // GBL1
    constexpr uint32_t LayoutChecksum() const
    {
        uint32_t hash=(AdvancedChecksum()^LayoutMagic)*16777619u;
        const uint32_t values[]={layout.mask,layout.align,layout.frame,layout.coherent};
        for (auto v : values)
            hash=(hash^v)*16777619u;
        return hash;
    }
    constexpr bool LayoutValid() const
    {
        return layoutMagic==0 ? layout==LayoutPreferences{} && layoutChecksum==0 :
            layoutMagic==LayoutMagic && layout.IsValid() && layoutChecksum==LayoutChecksum();
    }
    static constexpr uint32_t AdvancedMagic = 0x31415647; // GVA1
    [[gnu::always_inline]] constexpr uint32_t AdvancedChecksum() const
    {
        uint32_t hash = (Checksum() ^ AdvancedMagic) * 16777619u;
        hash = (hash ^ advanced.mask) * 16777619u;
        return (hash ^ advanced.enabled) * 16777619u;
    }
    [[gnu::always_inline]] constexpr bool AdvancedValid() const
    {
        return advancedMagic == 0 ?
            advanced.mask == 0 && advanced.enabled == 0 && advancedChecksum == 0 :
            advancedMagic == AdvancedMagic && advanced.IsValid() && advancedChecksum == AdvancedChecksum();
    }

    static constexpr uint32_t Magic = 0x314D4247; // GBM1
    [[gnu::always_inline]] constexpr uint32_t Checksum() const
    {
        uint32_t hash = 2166136261u;
        const uint32_t values[] = { magic, generation, preferences.scaling, preferences.phaseLock,
            preferences.brightness, preferences.color, preferences.forceDSClock };
        for (auto value : values)
            hash = (hash ^ value) * 16777619u;
        return hash;
    }
    [[gnu::always_inline]] constexpr bool IsValid() const
    {
        return magic == Magic && preferences.IsValid() && checksum == Checksum() && AdvancedValid() && LayoutValid() && SmoothValid();
    }
    static constexpr bool IsNewer(uint32_t a, uint32_t b)
    {
        return a != b && (a - b) < 0x80000000u;
    }
};
static_assert(sizeof(MenuSettingsRecord) == 512);
static_assert(offsetof(MenuSettingsRecord, checksum) == 28);
static_assert(offsetof(MenuSettingsRecord, advancedMagic) == 32);

MenuPreferences globalMenuLoad(MenuPreferences fallback);
AdvancedPreferences globalMenuGetAdvanced();
LayoutPreferences globalMenuGetLayout();
// Zero means inherit the JSON strength.
uint32_t globalMenuGetSmoothStrength();
void globalMenuStage(MenuPreferences preferences, AdvancedPreferences advanced = {}, LayoutPreferences layout = {}, uint32_t smoothStrength = 0);
void globalMenuPoll();
bool globalMenuSavePending();
bool globalMenuSaveError();
