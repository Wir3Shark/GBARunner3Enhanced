#pragma once
#include "Application/Settings/DisplaySettings.h"
#include "GbaPhaseLock.h"

class GbaDisplayConfigurationService
{
    GbaPhaseLockMode _phaseLockMode = GbaPhaseLockMode::Off;
    void SetupCaptureOam(const DisplaySettings& displaySettings);
    void SetupCaptureSprite(const DisplaySettings& displaySettings, vu16* oamPtr, int x, int y) const;
    void SetupCenterAndMask(const DisplaySettings& displaySettings);
    void SetupScaling(const DisplaySettings& displaySettings);
    void SetupZeroCopyFit(bool motion, bool coherent);
    void SetupGbaScreen(const DisplaySettings& displaySettings);
    void SetupColorCorrection(const DisplaySettings& displaySettings);
    void SetupGbaScreenBrightness(const DisplaySettings& displaySettings);
public:
    void RestoreScaledViewport(GbaScalingMode mode);
    GbaPhaseLockMode GetPhaseLockMode() const { return _phaseLockMode; }
    void SetPhaseLockMode(GbaPhaseLockMode phase, GbaScalingMode mode)
    {
        if (_phaseLockMode == phase) return;
        _phaseLockMode = phase;
        if (mode == GbaScalingMode::Fit || mode == GbaScalingMode::Stretch)
            RestoreScaledViewport(mode);
    }
    void ApplyDisplaySettings(const DisplaySettings& displaySettings);
};

extern GbaDisplayConfigurationService gGbaDisplayConfigurationService;
