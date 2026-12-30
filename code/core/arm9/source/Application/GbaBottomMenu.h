#pragma once
#include <stdint.h>
#include "Application/Settings/DisplaySettings.h"
void gba_initializeBottomMenu(const DisplaySettings& settings, bool isDsi, bool forceDSClock, uint32_t advancedBase = 0);
