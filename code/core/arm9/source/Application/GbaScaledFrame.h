#pragma once
#include "Application/Settings/DisplaySettings.h"
// Startup only; no new runtime transfer or callback;
// the existing zero-copy bank switch uses a preselected BG mode. Call after renderer setup, before guest execution.
void gba_resetScaledFrame();
void gba_setupScaledFrame(const DisplaySettings& settings,int bottom,bool zeroCopy);
