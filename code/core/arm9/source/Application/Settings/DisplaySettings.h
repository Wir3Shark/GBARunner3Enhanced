#pragma once
#include "Enums/GbaScreen.h"
#include "Enums/GbaColorCorrection.h"
#include "Enums/GbaBorderImage.h"
#include "Enums/GbaScalingMode.h"

#define DISPLAY_SETTINGS_GBA_SCREEN_BRIGHTNESS_MIN  1
#define DISPLAY_SETTINGS_GBA_SCREEN_BRIGHTNESS_MAX  16

#define DISPLAY_SETTINGS_GBA_DISPLAY_GAMMA_MIN      0
#define DISPLAY_SETTINGS_GBA_DISPLAY_GAMMA_MAX      4

class DisplaySettings
{
public:
    /// @brief Specifies the DS screen to display the GBA game on.
    GbaScreen gbaScreen = GbaScreen::Top;

    /// @brief Specifies the type of color correction to use.
    GbaColorCorrection gbaColorCorrection = GbaColorCorrection::None;

    /// @brief Specifies the precomputed display gamma setting if color correction is enabled.
    ///        Should be a value between 0 (brightest) and 4 (darkest).
    u16 gbaDisplayGamma = DISPLAY_SETTINGS_GBA_DISPLAY_GAMMA_MIN;

    /// @brief Specifies the master brightness setting to use for the display the GBA game on.
    ///        Should be a value between 1 (darkest) and 16 (brightest).
    u16 gbaScreenBrightness = DISPLAY_SETTINGS_GBA_SCREEN_BRIGHTNESS_MAX;

    /// @brief Specifies whether centering and masking of the GBA screen should be enabled.
    ///        This requires display capture with double buffering and adds 1 frame of latency.
    bool16 enableCenterAndMask = true;

    // Opt-in hidden pen check. Uses the alignment space before scalingMode.
    // Keep off if the codec causes audio clicks.
    bool16 enableBottomMenuTouchWake = false;

    /// @brief Optional hardware scaling of the native GBA viewport.
    ///        Takes precedence over enableCenterAndMask and custom borders.
    GbaScalingMode scalingMode = GbaScalingMode::None;

    // Quick menu; opt in explicitly.
    bool16 enableBottomMenu = false;

    // Off by default for the audio diagnostic.
    bool16 enableBottomMenuTouch = false;

    // Optional clock and battery status. Disable for a pure UI-only test.
    bool16 enableBottomMenuStatusExtras = true;

    // Latest physical scanline on which to begin the 80 KiB display copy.
    // Lower values prefer retaining the previous complete frame to a late copy.
    u16 captureVBlankDeadline = 220;

    // Independent diagnostic for bitmap modes 3-5. Never permits a later
    // start than the normal capture deadline.
    u16 bitmapCaptureVBlankDeadline = 208;

    // Reserve ARM9 bus priority only while the bitmap FIFO menu is visible.
    // Disable if the temporary priority change causes sound disturbances.
    bool16 enableBitmapMenuArm9Priority = true;

    // Internal Anti-Shimmer mode: 0 off, 1 FOCUS, 2 uniform SEAMLESS, 3 SMOOTH (Fit only).
    // Native always bypasses phase lock. On by default. The legacy
    // enableVerticalPhaseLock JSON key is no longer needed.
    u16 enablePhaseLock = 1;

    // Sample the scroll shadow for the frame just captured, before the
    // guest VBlank IRQ. False restores the v0.10.3 arm-time behavior.
    bool16 phaseLockSampleCompletedFrame = true;

    bool UsesScaling() const { return scalingMode != GbaScalingMode::None; }
    bool UsesDisplayCapture() const { return UsesScaling() || enableCenterAndMask; }

    /// @brief Horizontal centering offset to be used when enableCenterAndMask is true.
    u16 centerOffsetX = 8;

    /// @brief Vertical centering offset to be used when enableCenterAndMask is true.
    u16 centerOffsetY = 16;

    /// @brief Width of the visible screen area when enableCenterAndMask is true.
    u16 maskWidth = 240;

    /// @brief Height of the visible screen area when enableCenterAndMask is true.
    u16 maskHeight = 160;

    /// @brief Type of border image to be used when enableCenterAndMask is true.
    GbaBorderImage borderImage = GbaBorderImage::Game;

    // Touch-first navigation. X toggles the menu; X+Y remains escape.
    // If touch is disabled or calibration fails, buttons are always usable.
    bool16 enableBottomMenuButtonNavigation = false;

    // Experimental fixed, bank-coherent Fit sampler; only with Focus.
    // Restart required. Off retains the validated motion Fit.
    bool16 enableCoherentFit = false;

    // Scaled viewport alignment and optional static lower bezel.
    // Only Native and Fit on the top screen; applied at launch.
    bool16 alignGameTop = false;
    u16 scaledFrame = 0; // 0 none, 1 classic, 2 custom BMP

    // Experimental Smooth Fit: 1 light, 2 balanced, 3 strong. JSON only.
    // Ignored by every other anti-shimmer mode.
    u16 smoothFitStrength = 2;

};
