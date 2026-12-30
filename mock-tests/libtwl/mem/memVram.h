#pragma once
#ifdef __cplusplus
extern "C" {
#endif
enum { MEM_VRAM_AB_LCDC=0, MEM_VRAM_AB_MAIN_BG_40000=1,
       MEM_VRAM_FG_MAIN_OBJ_00000=2, MEM_VRAM_FG_MAIN_BG_10000=3 };
void mem_setVramBMapping(int);
void mem_setVramFMapping(int);
#ifdef __cplusplus
}
#endif
#ifdef __cplusplus
extern "C" {
#endif
enum { MEM_VRAM_D_LCDC=4, MEM_VRAM_C_SUB_BG_00000=5, MEM_VRAM_C_LCDC=6, MEM_VRAM_H_LCDC=0x80 };
void mem_setVramDMapping(int);
void mem_setVramCMapping(int);
void mem_setVramHMapping(int);
#ifdef __cplusplus
}
#endif
