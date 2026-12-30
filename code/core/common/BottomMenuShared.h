#pragma once
// One cache line per writer. ARM9 flushes request, invalidates input.
// ARM7 only writes input/status; no IPC channel or sync bit is used during gameplay.
struct alignas(32) BottomMenuShared
{
    unsigned request;
    unsigned options; // ARM9-owned, immutable after registration
    unsigned requestPadding[6];
    unsigned input;
    unsigned status;  // ARM7-owned, same cache line as input
    // Read-only snapshot from the ARM7 sound thread; published on request.
    unsigned audioLate;
    unsigned audioPeak;
    unsigned diagnosticsSequence;
    unsigned pcmGapTicks;
    unsigned inputPadding[2];
};
static_assert(sizeof(BottomMenuShared) == 64);
// Immutable option; a hidden menu may sample pen state, not coordinates.
inline constexpr unsigned MENU_OPTION_TOUCH_WAKE = 2;
inline constexpr unsigned MENU_WAKE_SAMPLE_FRAMES = 8;
inline constexpr unsigned MENU_REQUEST_LIGHT = 1;
inline constexpr unsigned MENU_REQUEST_EXIT = 2;
inline constexpr unsigned MENU_REQUEST_TOUCH = 4;
inline constexpr unsigned MENU_REQUEST_STATUS_REFRESH = 8;
inline constexpr unsigned MENU_REQUEST_DIAGNOSTICS = 16;
inline constexpr unsigned MENU_INPUT_X = 1;
inline constexpr unsigned MENU_INPUT_Y = 2;
inline constexpr unsigned MENU_INPUT_PEN = 4;
inline constexpr unsigned MENU_INPUT_COORDS = 8;
// Optional touch status, packed below the existing X/Y coordinates.
inline constexpr unsigned MENU_INPUT_TOUCH_READY = 16;
inline constexpr unsigned MENU_INPUT_TOUCH_CAL_BAD = 32;
inline constexpr unsigned MENU_INPUT_TOUCH_TWL = 64;
inline constexpr unsigned MENU_INPUT_TOUCH_STATUS = 112;
