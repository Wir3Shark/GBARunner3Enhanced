#pragma once

#include <nds/ndstypes.h>
#include "Core/Math/fixed.h"
#include "Application/Settings/Enums/GbaColorCorrection.h"

struct ColorProfile
{
    fix32<12> matrix[3][3]; // 3x3 correction matrix
    fix32<12> luminance;    // Luminance factor
    bool vivid = false; // legacy neutral saturation path
    bool correctedVivid = false; // AGB-001 matrix, then luma-preserving output chroma
};

const ColorProfile* cprof_getColorProfile(GbaColorCorrection colorProfile);
