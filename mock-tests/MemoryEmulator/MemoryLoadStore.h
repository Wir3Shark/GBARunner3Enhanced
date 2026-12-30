#pragma once
#include "common.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef void (*handler_t)(void);
void memu_setLoad8Handler(int,handler_t);
void memu_setLoad16Handler(int,handler_t);
void memu_setLoad32Handler(int,handler_t);
void memu_setStore8Handler(int,handler_t);
void memu_setStore16Handler(int,handler_t);
void memu_setStore32Handler(int,handler_t);
void memu_load8Vram012(void); void memu_load16Vram012(void); void memu_load32Vram012(void);
void memu_load8Vram345(void); void memu_load16Vram345(void); void memu_load32Vram345(void);
void memu_store8Vram012(void); void memu_store16Vram012(void); void memu_store32Vram012(void);
void memu_store8Vram3(void); void memu_store16Vram3(void); void memu_store32Vram3(void);
void memu_store8Vram4(void); void memu_store16Vram4(void); void memu_store32Vram4(void);
void memu_store8Vram5(void); void memu_store16Vram5(void); void memu_store32Vram5(void);
void memu_store32FromC(u32,u32);
#ifdef __cplusplus
}
#endif
