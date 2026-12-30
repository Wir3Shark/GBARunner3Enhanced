#pragma once
#include "ColorProfiles.h"

#define COLOR_LUT_SIZE      (1 << 15)

extern u16 gColorLut[COLOR_LUT_SIZE];

void clut_initColorCorrection(const ColorProfile* preset, int gammaIndex);
void clut_disableColorCorrection();

// Menu-only: generate a portion of an inactive table, then publish a
// completed table and refresh the main engine from the original palette.
void clut_buildColorCorrectionRange(u16* destination, const ColorProfile* preset,
    int gammaIndex, unsigned first, unsigned end);
void clut_activateColorCorrectionLut(u16* lut);
