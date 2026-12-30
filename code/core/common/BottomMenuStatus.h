#pragma once

// One packed ARM7-owned word, in the same cache line as menu input.
// Clock code: 0=unavailable, otherwise minutes since midnight + 1.
// Battery code: 0=unavailable, 1=empty, 2..5=1..4 bars, 6=charging.
inline constexpr unsigned MENU_STATUS_CLOCK_MASK = 0x7FF;
inline constexpr unsigned MENU_STATUS_BATTERY_SHIFT = 11;
inline constexpr unsigned MENU_STATUS_BATTERY_MASK = 7;
inline constexpr unsigned MENU_STATUS_EXTRAS = 1;

constexpr unsigned menuPackStatus(unsigned clock, unsigned battery)
{
    return (clock <= 1440 ? clock : 0) |
        ((battery <= 6 ? battery : 0) << MENU_STATUS_BATTERY_SHIFT);
}
constexpr unsigned menuClockCode(unsigned status)
{
    const unsigned clock = status & MENU_STATUS_CLOCK_MASK;
    return clock <= 1440 ? clock : 0;
}
constexpr unsigned menuBatteryCode(unsigned status)
{
    const unsigned battery = (status >> MENU_STATUS_BATTERY_SHIFT) & MENU_STATUS_BATTERY_MASK;
    return battery <= 6 ? battery : 0;
}
constexpr int menuDecodeBcd(unsigned value)
{
    return (value >> 4) <= 9 && (value & 15) <= 9 ?
        static_cast<int>((value >> 4) * 10 + (value & 15)) : -1;
}
constexpr unsigned menuRtcClockCode(unsigned hourBcd, unsigned minuteBcd, bool mode24, bool pm)
{
    const int hour = menuDecodeBcd(hourBcd);
    const int minute = menuDecodeBcd(minuteBcd);
    if (hour < 0 || minute < 0 || minute > 59 ||
        (mode24 ? hour > 23 : hour > 12))
        return 0;
    return static_cast<unsigned>((mode24 ? hour : hour % 12 + (pm ? 12 : 0)) * 60 + minute + 1);
}
constexpr unsigned menuDecodeBattery(unsigned raw)
{
    if (raw == 0xFF || raw == 0) return 0; // libtwl returns 0 after I2C failure
    if (raw & 0x80) return 6;
    // Battery flags occupy the low nibble. Accept transitional values
    // as well as the five canonical readings used by the DSi menu.
    switch (raw & 0x0F)
    {
        case 0x01: case 0x02: case 0x04: return 1;
        case 0x03: case 0x05: case 0x06: case 0x08: return 2;
        case 0x07: case 0x09: case 0x0A: case 0x0C: return 3;
        case 0x0B: case 0x0D: case 0x0E: return 4;
        case 0x0F: return 5;
        default: return 0;
    }
}
// GBARunner3 already matches the GBA's 280896 cycles per frame against
// its 16,777,216 Hz system clock. No new hardware timer or RTC polling.
inline constexpr unsigned MENU_CLOCK_FRAME_CYCLES = 280896;
inline constexpr unsigned MENU_CLOCK_MINUTE_CYCLES = 16777216u * 60;
inline constexpr unsigned MENU_BATTERY_REFRESH_FRAMES = 3584; // just over one minute
