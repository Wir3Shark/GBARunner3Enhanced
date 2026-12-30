#include "common.h"
#include <libtwl/spi/spiPmic.h>
#include "SystemIpcService.h"
#include "BottomMenuShared.h"
#include "BottomMenuStatus.h"
#include "Sound/SoundThread.h"
#include "Sound/GbaSound7.h"
#include <libtwl/i2c/i2cMcu.h>
#if __has_include(<libtwl/sio/sioRtc.h>)
#include <libtwl/sio/sioRtc.h>
#define MENU_HAS_RTC 1
#endif
#include <nds/arm7/touch.h>
#include <nds/arm7/codec.h>

static volatile BottomMenuShared* volatile sBottomMenu;

// The RTC is sampled only at registration, before the guest starts.
// The IRQ merely advances counters; all MCU I2C occurs in thread context.
static volatile bool sMenuExtras;
static volatile unsigned sClockCode;
static unsigned sClockCycles; // owned by VBlank after initialization
static volatile unsigned sStatusFrames;
static unsigned sBatteryCode, sBatterySampleFrame;
static unsigned sLastPublishedInput, sLastPublishedStatus;
static bool sDiagnosticsRequested;

static void initializeMenuStatus(volatile BottomMenuShared* shared)
{
    sMenuExtras = false;
    sClockCode = 0;
    sClockCycles = 0;
    sStatusFrames = 0;
    sBatterySampleFrame = 0;
    sBatteryCode = 0;
    if ((shared->options & MENU_STATUS_EXTRAS) && isDSiMode())
    {
#ifdef MENU_HAS_RTC
        const unsigned status = rtc_readStatus1();
        rtc_time_t time{};
        rtc_readTime(&time);
        const int seconds = menuDecodeBcd(time.second);
        if (!(status & (RTC_STATUS1_POC | RTC_STATUS1_BLD)) &&
            seconds >= 0 && seconds < 60)
        {
            sClockCode = menuRtcClockCode(time.hour, time.minute,
                (status & RTC_STATUS1_24HOUR) != 0, (time.amPm & 1) != 0);
            sClockCycles = static_cast<unsigned>(seconds) * 16777216u;
        }
#endif
        // BPTWL 0x20 is the live battery/charger status. 0x02 is
        // hardware information, despite the old libtwl macro name.
        sBatteryCode = menuDecodeBattery(mcu_readReg(MCU_REG_POWER_INFO));
        sMenuExtras = true;
    }
    sLastPublishedStatus = menuPackStatus(sClockCode, sBatteryCode);
    shared->status = sLastPublishedStatus;
    sLastPublishedInput = shared->input;
    sDiagnosticsRequested = false;
}

void SystemIpcService::TickMenuStatus()
{
    if (!sMenuExtras) return;
    sStatusFrames = sStatusFrames + 1;
    if (!sClockCode) return;
    sClockCycles += MENU_CLOCK_FRAME_CYCLES;
    if (sClockCycles >= MENU_CLOCK_MINUTE_CYCLES)
    {
        sClockCycles -= MENU_CLOCK_MINUTE_CYCLES;
        sClockCode = sClockCode == 1440 ? 1 : sClockCode + 1;
    }
}

void SystemIpcService::HandleMessage(u32 data)
{
    switch (data & 0xF)
    {
        case SYSTEM_IPC_CMD_REGISTER_BOTTOM_MENU:
        {
            const u32 address = 0x02000000u + ((data >> 4) << 5);
            // Accept only an aligned buffer in the shared 4 MiB main RAM.
            if (address >= 0x02040000u && address <= 0x023FFFC0u)
            {
                auto* shared = reinterpret_cast<volatile BottomMenuShared*>(address);
                initializeMenuStatus(shared);
                sBottomMenu = shared;
            }
            SendResponseMessage(0);
            break;
        }
        case SYSTEM_IPC_CMD_SET_TOP_BACKLIGHT:
        {
            pmic_setTopBacklightEnable((data >> 4) & 1);
            SendResponseMessage(0);
            break;
        }
        case SYSTEM_IPC_CMD_SET_BOTTOM_BACKLIGHT:
        {
            pmic_setBottomBacklightEnable((data >> 4) & 1);
            SendResponseMessage(0);
            break;
        }
    }
}

bool SystemIpcService::UpdateBottomMenu()
{
    volatile BottomMenuShared* shared = sBottomMenu;
    if (!shared)
        return false;
    static bool initialized = false;
    static bool touchAvailable = false;
    static bool bottomLight = false;
    static unsigned touchInput = 0;
    static unsigned touchCooldown = 0;
    static bool waitForWakeRelease = false;
    const unsigned request = shared->request;
    const bool wantLight = (request & MENU_REQUEST_LIGHT) != 0;
    const bool lightChanged = wantLight != bottomLight;
    if (lightChanged)
    {
        pmic_setBottomBacklightEnable(wantLight);
        bottomLight = wantLight;
    }
    const u16 ext = *reinterpret_cast<volatile u16*>(0x04000136);
    unsigned input = ((ext & 1) ? 0u : MENU_INPUT_X) |
                     ((ext & 2) ? 0u : MENU_INPUT_Y);
    // By default no touch SPI while hidden. Optional touch wake uses
    // only a throttled pen check (no coordinate conversion).
    const bool touchWake = (shared->options & MENU_OPTION_TOUCH_WAKE) != 0;
    if (!wantLight && !touchWake)
    {
        // Hidden fast path: X/Y register sample, changed-input publish,
        // and changed-minute status only. No touch/diagnostic/battery
        // service; preserve release state and reset handling.
        touchCooldown = 0;
        touchInput = 0;
        waitForWakeRelease = false;
        if (sLastPublishedInput != input)
        {
            sLastPublishedInput = input;
            shared->input = input;
        }
        if (sMenuExtras)
        {
            const unsigned status = menuPackStatus(sClockCode,sBatteryCode);
            if (sLastPublishedStatus != status)
            {
                sLastPublishedStatus = status;
                shared->status = status;
            }
        }
        sDiagnosticsRequested = false;
        return (request & MENU_REQUEST_EXIT) != 0;
    }
    if ((wantLight && (request & MENU_REQUEST_TOUCH)) ||
        (!wantLight && touchWake && !(request & MENU_REQUEST_EXIT)))
    {
        if (!initialized)
        {
            touchAvailable = PersonalData->calX1 != PersonalData->calX2 &&
                             PersonalData->calY1 != PersonalData->calY2;
            if (touchAvailable)
                touchInit();
            initialized = true;
        }
        const bool twlTouch = cdcIsAvailable();
        if (!wantLight)
        {
            // Preserve pen state when closing with a touch, so holding
            // Resume cannot generate a new wake edge. Never read XY here.
            touchInput &= MENU_INPUT_PEN;
            waitForWakeRelease = false;
            if (lightChanged)
                touchCooldown = MENU_WAKE_SAMPLE_FRAMES - 1;
            if (touchAvailable && !twlTouch)
                touchInput = ext & 0x40 ? 0 : MENU_INPUT_PEN;
            else if (touchAvailable && touchCooldown)
                --touchCooldown;
            else if (touchAvailable)
            {
                touchCooldown = MENU_WAKE_SAMPLE_FRAMES - 1;
                touchInput = touchPenDown() ? MENU_INPUT_PEN : 0;
            }
        }
        else
        {
            if (lightChanged && touchWake)
            {
                waitForWakeRelease = (touchInput & MENU_INPUT_PEN) != 0;
                touchCooldown = 2; // avoid extra codec traffic at backlight transition
            }
            input |= twlTouch ? MENU_INPUT_TOUCH_TWL : 0;
            input |= touchAvailable ? MENU_INPUT_TOUCH_READY : MENU_INPUT_TOUCH_CAL_BAD;
            if (touchAvailable && !twlTouch)
            {
                // Legacy DS-compatible pen state is a direct register bit.
                // Avoid the libnds critical section for the idle pen check.
                if (ext & 0x40)
                {
                    touchCooldown = 0;
                    touchInput = 0;
                    waitForWakeRelease = false;
                }
                else if (waitForWakeRelease)
                    touchInput = MENU_INPUT_PEN;
                else if (!(touchInput & MENU_INPUT_COORDS) && !touchCooldown)
                {
                    touchCooldown = 2;
                    touchPosition pos{};
                    touchInput = MENU_INPUT_PEN;
                    touchReadXY(&pos);
                    if (pos.rawx && pos.rawy && pos.px < 256 && pos.py < 192)
                        touchInput |= MENU_INPUT_COORDS |
                            (static_cast<unsigned>(pos.px) << 8) |
                            (static_cast<unsigned>(pos.py) << 16);
                }
                else if (touchCooldown)
                    --touchCooldown;
            }
            else if (touchAvailable && twlTouch)
            {
                // DSi codec pen detection still needs SPI; sample at 20 Hz.
                // Reuse the first valid coordinate until release, not every frame.
                if (touchCooldown)
                    --touchCooldown;
                else
                {
                    touchCooldown = 2;
                    if (!touchPenDown())
                    {
                        touchInput = 0;
                        waitForWakeRelease = false;
                    }
                    else if (waitForWakeRelease)
                        touchInput = MENU_INPUT_PEN;
                    else if (!(touchInput & MENU_INPUT_COORDS))
                    {
                        touchPosition pos{};
                        touchInput = MENU_INPUT_PEN;
                        touchReadXY(&pos);
                        if (pos.rawx && pos.rawy && pos.px < 256 && pos.py < 192)
                            touchInput |= MENU_INPUT_COORDS |
                                (static_cast<unsigned>(pos.px) << 8) |
                                (static_cast<unsigned>(pos.py) << 16);
                    }
                }
            }
        }
        input |= touchInput;
    }
    else
    {
        touchCooldown = 0;
        touchInput = 0;
        waitForWakeRelease = false;
    }
    // A slow MCU retry must never run each frame, on a pen press, when
    // hidden, or on the bandwidth-sensitive bitmap/FIFO path.
    if (sMenuExtras && wantLight && !lightChanged &&
        (request & MENU_REQUEST_STATUS_REFRESH) && !(input & MENU_INPUT_PEN))
    {
        const unsigned now = sStatusFrames;
        if (now - sBatterySampleFrame >= MENU_BATTERY_REFRESH_FRAMES)
        {
            sBatterySampleFrame = now;
            const unsigned battery = menuDecodeBattery(mcu_readReg(MCU_REG_POWER_INFO));
            // A failed transaction returns zero; preserve the last
            // known reading rather than flickering to '?' on a retry.
            if (battery) sBatteryCode = battery;
        }
    }
    if (sMenuExtras)
    {
        // Publish new minutes even when hidden, so opening a FIFO menu
        // never starts with the previous menu session's time.
        const unsigned status = menuPackStatus(sClockCode, sBatteryCode);
        if (sLastPublishedStatus != status)
        {
            sLastPublishedStatus = status;
            shared->status = status;
        }
    }
    // Avoid writing the shared bus every frame when no input has changed.
    if (sLastPublishedInput != input)
    {
        sLastPublishedInput = input;
        shared->input = input;
    }
    // Snapshot once on entry to the Debug page, not every VBlank.
    const bool diagnostics = (request & (MENU_REQUEST_LIGHT | MENU_REQUEST_DIAGNOSTICS)) ==
        (MENU_REQUEST_LIGHT | MENU_REQUEST_DIAGNOSTICS);
    if (diagnostics && !sDiagnosticsRequested)
    {
        unsigned peak, late;
        sndt_getTimingStats(&peak, &late);
        shared->audioPeak = peak;
        shared->audioLate = late;
        shared->pcmGapTicks = gbas_getPcmGapTicks();
        shared->diagnosticsSequence = shared->diagnosticsSequence + 1;
    }
    sDiagnosticsRequested = diagnostics;
    return (shared->request & MENU_REQUEST_EXIT) != 0;
}
