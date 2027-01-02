#pragma once
#include "Application/Settings/Enums/GbaScalingMode.h"
#include "Application/Settings/Enums/GbaColorCorrection.h"

enum class MenuAction { None, Darker, Brighter, ColorPrevious, ColorNext, Clock, Advanced, Exit, Resume, Cancel, Confirm };

// Tile geometry shared by the actual drawing and touch hitboxes.
// Two equal 112x24 px buttons separated by a 16px gutter, with
// an 8px spacer below them before the non-interactive footer.
inline constexpr unsigned kBrightRow = 3;
inline constexpr unsigned kColorRow = 6;
inline constexpr unsigned kClockRow = 9;
inline constexpr unsigned kAdvancedRow = 12;
inline constexpr int kMenuActionXLeft = 1;
inline constexpr int kMenuActionXRight = 17;
inline constexpr int kMenuActionWidth = 14;
inline constexpr int kMenuActionRow = 19;
inline constexpr int kMenuActionHeight = 3;
inline constexpr int kMenuActionLabelRow = kMenuActionRow + 1;

constexpr MenuAction menuActionHit(int x, int y, bool isDsi, bool confirm)
{
    if (y < kMenuActionRow * 8 || y >= (kMenuActionRow + kMenuActionHeight) * 8)
        return MenuAction::None;
    if (!isDsi && !confirm)
        return MenuAction::Resume;
    if (x >= kMenuActionXLeft * 8 && x < (kMenuActionXLeft + kMenuActionWidth) * 8)
        return confirm ? MenuAction::Cancel : MenuAction::Exit;
    if (x >= kMenuActionXRight * 8 && x < (kMenuActionXRight + kMenuActionWidth) * 8)
        return confirm ? MenuAction::Confirm : MenuAction::Resume;
    return MenuAction::None;
}

constexpr MenuAction menuHit(int x, int y, bool isDsi, bool confirm)
{
    if (x < 8 || x >= 248 || y < 0 || y >= 192)
        return MenuAction::None;
    if (confirm)
        return menuActionHit(x, y, isDsi, true);
    const bool left = x >= 72 && x < 104;
    const bool right = x >= 208 && x < 248;
    if (y >= int(kBrightRow*8) && y < int((kBrightRow+3)*8))
    {
        if (left) return MenuAction::Darker;
        if (right) return MenuAction::Brighter;
    }
    if (y >= int(kColorRow*8) && y < int((kColorRow+3)*8))
    {
        if (left) return MenuAction::ColorPrevious;
        if (right) return MenuAction::ColorNext;
    }
    if (isDsi && y >= int(kClockRow*8) && y < int((kClockRow+3)*8))
        return MenuAction::Clock;
    if (isDsi && y >= int(kAdvancedRow*8) && y < int((kAdvancedRow+3)*8))
        return MenuAction::Advanced;
    return menuActionHit(x, y, isDsi, false);
}
constexpr MenuAction nextMenuFocus(MenuAction current, bool isDsi, bool confirm)
{
    if (confirm)
        return current == MenuAction::Cancel ? MenuAction::Confirm : MenuAction::Cancel;
    if (current == MenuAction::Clock) return MenuAction::Advanced;
    if (current == MenuAction::Advanced) return MenuAction::Exit;
    if (current == MenuAction::Resume || current == MenuAction::None)
        return MenuAction::Darker;
    if (!isDsi && current == MenuAction::ColorNext)
        return MenuAction::Resume;
    return static_cast<MenuAction>(static_cast<int>(current) + 1);
}

constexpr GbaScalingMode nextMenuScale(GbaScalingMode mode)
{
    switch (mode)
    {
        case GbaScalingMode::Native: return GbaScalingMode::Fit;
        case GbaScalingMode::Fit: return GbaScalingMode::Stretch;
        default: return GbaScalingMode::Native;
    }
}
constexpr unsigned menuBrightness(unsigned current, MenuAction action)
{
    if (action == MenuAction::Brighter && current < 16) return current + 1;
    if (action == MenuAction::Darker && current > 1) return current - 1;
    return current;
}

constexpr GbaColorCorrection nextMenuColorProfile(GbaColorCorrection profile, MenuAction action)
{
    constexpr unsigned count = static_cast<unsigned>(GbaColorCorrection::Agb001Vivid) + 1;
    const unsigned index = static_cast<unsigned>(profile);
    if (action == MenuAction::ColorPrevious)
        return static_cast<GbaColorCorrection>((index + count - 1) % count);
    if (action == MenuAction::ColorNext)
        return static_cast<GbaColorCorrection>((index + 1) % count);
    return profile;
}

constexpr const char* menuColorName(GbaColorCorrection profile)
{
    switch (profile)
    {
        case GbaColorCorrection::Agb001: return "GBA AGB001";
        case GbaColorCorrection::Ags101: return "SP AGS101";
        case GbaColorCorrection::Oxy001: return "GB MICRO";
        case GbaColorCorrection::Ntr001: return "DS PHAT";
        case GbaColorCorrection::Usg001: return "DS LITE";
        case GbaColorCorrection::Psp01g: return "PSP 1000";
        case GbaColorCorrection::NswIps: return "SWITCH IPS";
        case GbaColorCorrection::NswOle: return "SWITCH OLED";
        case GbaColorCorrection::VbaEmu: return "VBA";
        case GbaColorCorrection::NoCash: return "NOCASH";
        case GbaColorCorrection::mGba01: return "MGBA";
        case GbaColorCorrection::Vivid: return "VIVID";
        case GbaColorCorrection::Agb001Vivid: return "AGB VIVID";
        default: return "ORIGINAL";
    }
}
