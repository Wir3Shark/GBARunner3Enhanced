#pragma once
#ifdef __cplusplus
#include <cstdint>
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t;
using vu16 = volatile u16; using vu32 = volatile u32; using bool16 = u16;
#else
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef volatile u16 vu16; typedef volatile u32 vu32;
#endif
