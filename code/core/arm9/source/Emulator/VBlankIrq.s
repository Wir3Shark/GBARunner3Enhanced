.section ".itcm", "ax"
.altmacro

#include "AsmMacros.inc"
#include "CaptureAudioPolicy.h"
#include "ZeroCopyFitPolicy.h"

arm_func emu_vblankIrq
    ldr r13, emu_zeroCopyFitState
    cmp r13, #ZERO_COPY_FIT_OFF
    bne updateZeroCopyFit
    ldr r13, emu_scaledCaptureEnabled
    cmp r13, #0
    bne updateScaledDisplayCapture

    // For center and mask display capture has to be enabled every frame
    // and the buffers need to be swapped
jumpToCaptureUpdate:
    nop

updateDisplayCaptureVramC:
    ldr lr,= 0x84808036
    mov r13, #0x04000000
    strh lr, [r13, #0x66]! // REG_DISPCAPCNT
    mov lr, lr, lsr #16
    add r13, r13, #(0x242 - 0x66)
    strh lr, [r13]
    ldr r13, jumpToUpdateDisplayCaptureVramDInstruction
    b checkSaveWrite

updateDisplayCaptureVramD:
    ldr lr,= 0x80848037
    mov r13, #0x04000000
    strh lr, [r13, #0x66]! // REG_DISPCAPCNT
    mov lr, lr, lsr #16
    add r13, r13, #(0x242 - 0x66)
    strh lr, [r13], -r13 // r13 becomes 0

checkSaveWrite:
    str r13, jumpToCaptureUpdate

    // This is replaced by a nop when no vblank dma is in use
.global emu_vblankDmaJumpInstruction
emu_vblankDmaJumpInstruction:
    b vblankDma

    // This is replaced by a nop when save needs to be checked
.global emu_vblankIrqSkipSaveCheckInstruction
emu_vblankIrqSkipSaveCheckInstruction:
    b emu_vblankIrqReturn
#ifndef GBAR3_TEST
    ldr r13,= gGbaSaveShared
    mcr p15, 0, r13, c7, c6, 1 // invalidate range
    ldrb lr, [r13]
    cmp lr, #3 // GBA_SAVE_STATE_WRITE
    bne emu_vblankIrqReturn

    ldr sp,= dtcmIrqStackEnd
    push {r0-r3,r12}
    bl sav_writeSaveToFile
    pop {r0-r3,r12}
    b emu_vblankIrqReturn
#endif

jumpToUpdateDisplayCaptureVramDInstruction:
    add pc, pc, #(updateDisplayCaptureVramD - jumpToCaptureUpdate - 8)

vblankDma:
    ldr sp,= dtcmIrqStackEnd
    push {r0-r3,r12}
#ifndef GBAR3_TEST
    // These are replaced by nops when not active
.global emu_vblankDmaJumpInstructions
emu_vblankDmaJumpInstructions:
    bl dma_dma0Transfer
    bl dma_dma1Transfer
    bl dma_dma2Transfer
    bl dma_dma3Transfer
#endif
    pop {r0-r3,r12}
    b emu_vblankIrqSkipSaveCheckInstruction

// Use completed captured bank directly. No framebuffer DMA3.
// Optional lightweight phase callback only in Focus mode. Change mappings
// between completed captures, during a safe physical VBlank window.
updateZeroCopyFit:
    mov r13, #0x04000000
    ldrh lr, [r13, #0x66]
    tst lr, #0x8000
    bne zeroCopyFitSkipped
    ldrh lr, [r13, #6]
    cmp lr, #192
    blo zeroCopyFitSkipped
    cmp lr, #ZERO_COPY_FIT_LAST_LINE
    bhi zeroCopyFitSkipped
    ldr lr, emu_zeroCopyFitState
    cmp lr, #ZERO_COPY_FIT_INITIAL
    bne zeroCopyFitSwap
    // First arm: no completed capture, both banks already LCDC.
    cmp lr, #ZERO_COPY_FIT_CAPTURE_C // NE selects C below
    b zeroCopyFitArm

zeroCopyFitSwap:
    // EQ: C completed, display C as BG and capture into D.
    // NE: D completed, display D as OBJ and capture into C.
    // Preserve the compare flags through all the non-S loads/stores
    // and address calculations, so both paths share one register sequence.
    cmp lr, #ZERO_COPY_FIT_CAPTURE_C
    add r13, r13, #0x200
    ldreq lr,=ZERO_COPY_FIT_C_BG_D_LCDC
    ldrne lr,=ZERO_COPY_FIT_C_LCDC_D_OBJ
    strh lr, [r13, #0x42]
    ldr r13,=0x04001000
    ldreq lr,emu_zeroCopyBgMode
    ldrne lr,=ZERO_COPY_FIT_OBJ_MODE
    str lr, [r13]
    mov r13, #0x04000000

zeroCopyFitArm:
    ldreq lr,=ZERO_COPY_FIT_ARM_D
    ldrne lr,=ZERO_COPY_FIT_ARM_C
    strh lr, [r13, #0x66]
    moveq lr, #ZERO_COPY_FIT_CAPTURE_D
    movne lr, #ZERO_COPY_FIT_CAPTURE_C
    str lr, emu_zeroCopyFitState

zeroCopyFitMotion:
#ifndef GBAR3_TEST
    // Keep ITCM usage bounded. LR names the next capture bank, or zero
    // for a skipped frame. EWRAM handles optional motion/menu services.
    ldr pc,=zeroCopyMotionThunk
#else
    b emu_vblankDmaJumpInstruction
#endif
zeroCopyFitSkipped:
    mov lr, #0
    b zeroCopyFitMotion

// Scaling path: capture in D at offset zero, then DMA the native 160 rows
// (with their 256-pixel stride) to the sub-engine bitmap in C. Both banks
// retain their mappings, so BG3 can display every frame without OBJ seams.
// DMA3 is physical DS DMA, not the separately emulated guest GBA DMA.
updateScaledDisplayCapture:
    mov r13, #0x04000000
#ifndef GBAR3_TEST
    // Prime the menu FIFO before the 80 KiB capture copy and drawing.
    // This is the physical VBlank IRQ, not the GBA's virtual VBlank.
    // Do not enter uncached menu code during normal gameplay or VRAM display.
    ldr lr, emu_bottomMenuFifoActive
    cmp lr, #0
    beq scaledCaptureAfterMenuArm
    ldr sp,= dtcmIrqStackEnd
    push {r0-r3,r12,lr}
    bl gba_bottomMenuArmVBlank
    pop {r0-r3,r12,lr}
    mov r13, #0x04000000
scaledCaptureAfterMenuArm:
#endif
    ldrh lr, [r13, #0x66]
    tst lr, #0x8000
    bne captureBusy // capture still in progress

    ldr lr, emu_scaledCaptureEnabled
    cmp lr, #1
    beq armScaledDisplayCapture // first VBlank: no completed frame yet

    // Skip a late presentation rather than copying during active scanout.
    ldrh lr, [r13, #6] // physical VCOUNT
    cmp lr, #192
    blo captureSkipped
    // The bitmap deadline is pre-clamped to the normal deadline during
    // setup. Select it only for GBA modes 3-5, even if the menu is closed.
    ldr r13,= emu_ioRegisters
    ldrb r13, [r13]
    and r13, r13, #7
    sub r13, r13, #3
    cmp r13, #2
    ldrls r13, emu_bitmapCaptureDeadline
    ldrhi r13, emu_scaledCaptureDeadline
    cmp lr, r13
    mov r13, #0x04000000
    bhi captureSkipped

    ldr lr, [r13, #0xDC] // DMA3CNT
    tst lr, #0x80000000
    bne captureSkipped // do not disturb another transfer

#ifndef GBAR3_TEST
    // Four complete 20 KiB bursts. DMA3 is idle at each checkpoint.
    // Keep the guest registers and the saved IRQ mask (r4) intact.
    // Physical IF bit16 is only observed here; the normal VM IRQ
    // handler owns acknowledgement. No nested IRQs are enabled.
    ldr sp,= dtcmIrqStackEnd
    push {r0-r3,r5-r8,r12,lr}
    ldr r5,= 0x06860000
    ldr r6,= 0x06200000
    mov r7, #CAPTURE_COPY_CHUNKS
    mov r8, #0x04000000
scaledCaptureChunk:
    str r5, [r8, #0xD4]
    str r6, [r8, #0xD8]
    ldr r0,= CAPTURE_COPY_DMA_CONTROL
    str r0, [r8, #0xDC]
    nop
    nop
waitScaledCaptureChunk:
    ldr r0, [r8, #0xDC]
    tst r0, #0x80000000
    bne waitScaledCaptureChunk
    // No cache/shared audio accesses when the ARM7 sync IRQ is absent.
    ldr r0, [r8, #0x214]
    tst r0, #(1 << 16)
    beq scaledCaptureNextChunk
    // Late frames finish their full copy without extra sound work.
    // Do not abandon a half-written framebuffer.
    ldrh r0, [r8, #6]
    cmp r0, #192
    blo scaledCaptureNextChunk
    cmp r0, #CAPTURE_SOUND_LAST_LINE
    bhi scaledCaptureNextChunk
    bl dma_serviceCaptureSound
scaledCaptureNextChunk:
    add r5, r5, #CAPTURE_COPY_CHUNK_BYTES
    add r6, r6, #CAPTURE_COPY_CHUNK_BYTES
    subs r7, r7, #1
    bne scaledCaptureChunk
    pop {r0-r3,r5-r8,r12,lr}
    mov r13, #0x04000000
#else
    ldr lr,= 0x06860000 // LCDC VRAM D
    str lr, [r13, #0xD4] // DMA3SAD
    ldr lr,= 0x06200000 // sub BG VRAM C
    str lr, [r13, #0xD8] // DMA3DAD
    ldr lr,= 0x84005000 // immediate, 32-bit, 0x5000 words = 80 KiB
    str lr, [r13, #0xDC]
    nop
    nop
waitScaledCaptureDma:
    ldr lr, [r13, #0xDC]
    tst lr, #0x80000000
    bne waitScaledCaptureDma
#endif
#ifndef GBAR3_TEST
    // Cheap physical scanline high-water mark; a wrapped value is 263+line.
    // Registers r0-r12 and r4's guest IRQ mask remain untouched.
    ldrh lr, [r13, #6]
    cmp lr, #192
    addlo lr, lr, #256
    addlo lr, lr, #7
    ldr r13, emu_captureMaxEnd
    cmp lr, r13
    strhi lr, emu_captureMaxEnd
    mov r13, #0x04000000
    mov lr, #1 // a new frame was presented
    b checkPhaseLock
#else
    b armScaledDisplayCapture
#endif

captureBusy:
#ifndef GBAR3_TEST
    ldr lr, emu_captureSkipped
    add lr, lr, #1
    str lr, emu_captureSkipped
#endif
    b pollScaledMenu

captureSkipped:
#ifndef GBAR3_TEST
    ldr lr, emu_captureSkipped
    add lr, lr, #1
    str lr, emu_captureSkipped
#endif
    b armScaledDisplayCapture

armScaledDisplayCapture:
#ifndef GBAR3_TEST
    mov lr, #0 // no new frame presented
checkPhaseLock:
    ldr r13, emu_phaseLockEnabled
    cmp r13, #0
    beq armScaledDisplayCaptureRaw
    ldr sp,= dtcmIrqStackEnd
    push {r0-r3,r12,lr}
    mov r0, lr
    bl gba_phaseLockOnCapture
    pop {r0-r3,r12,lr}
armScaledDisplayCaptureRaw:
    mov r13, #0x04000000
#endif
    mov lr, #2
    str lr, emu_scaledCaptureEnabled
    ldr lr,= 0x8033 // enable, size 256x192, bank D, source A
    strh lr, [r13, #0x66]
    // Copy/arm capture first; input drawing must not delay its start.
pollScaledMenu:
#ifndef GBAR3_TEST
    ldr lr, emu_bottomMenuEnabled
    cmp lr, #0
    beq emu_vblankDmaJumpInstruction
    ldrh lr, [r13, #6]
    cmp lr, #192
    blo emu_vblankDmaJumpInstruction
    cmp lr, #244
    bhi emu_vblankDmaJumpInstruction
    // Gate in EWRAM to avoid growing ITCM or entering the C++ menu
    // while it is dormant. Continue guest DMA/save from the dispatcher.
    ldr pc,=bottomMenuDispatch
#else
    b emu_vblankDmaJumpInstruction
#endif

.align 2
.global emu_scaledCaptureEnabled
emu_scaledCaptureEnabled:
    .word 0
.global emu_zeroCopyFitState
emu_zeroCopyFitState:
    .word 0
.global emu_zeroCopyMotionEnabled
emu_zeroCopyMotionEnabled:
    .word 0
.global emu_bottomMenuEnabled
emu_bottomMenuEnabled:
    .word 0
.global emu_bottomMenuFifoActive
emu_bottomMenuFifoActive:
    .word 0
.global emu_captureSkipped
emu_captureSkipped:
    .word 0
.global emu_captureMaxEnd
emu_captureMaxEnd:
    .word 0
.global emu_phaseLockEnabled
emu_phaseLockEnabled:
    .word 0
.global emu_scaledCaptureDeadline
emu_scaledCaptureDeadline:
    .word 220
.global emu_bitmapCaptureDeadline
emu_bitmapCaptureDeadline:
    .word 208
.global emu_zeroCopyBgMode
emu_zeroCopyBgMode:
    .word ZERO_COPY_FIT_BG_MODE

.pool

#ifndef GBAR3_TEST
// Cold, once-per-frame optional motion callback wrapper. This section
// is copied to main RAM by the existing core startup code. Use literal
// absolute jumps to/from ITCM, since ARM B/BL cannot be assumed to
// reach across the two regions.
.section ".ewram.text", "ax"
.align 2
.arm
zeroCopyMotionThunk:
    // Preserve the original motion callback's deadline and never sample
    // when the capture was skipped. Menu work is independent of capture.
    cmp lr, #0
    beq zeroCopyCountSkip
    ldr r13,=emu_zeroCopyMotionEnabled
    ldr r13,[r13]
    cmp r13,#0
    beq zeroCopyMenuService
    mov r13, #0x04000000
    ldrh r13, [r13, #6]
    cmp r13, #220
    bhi zeroCopyMenuService
    ldr sp,=dtcmIrqStackEnd
    push {r0-r3,r12,lr}
    mov r0, lr // state names the NEXT capture bank
    bl gba_zeroCopyMotionOnCapture
    pop {r0-r3,r12,lr}
zeroCopyMenuService:
    ldr r13,=emu_bottomMenuEnabled
    ldr r13,[r13]
    cmp r13,#0
    ldreq pc,=emu_vblankDmaJumpInstruction
    // The existing FIFO path reserves DMA0 only for a visible bitmap
    // menu. Rearm it every physical VBlank even on skipped captures.
    ldr r13,=emu_bottomMenuFifoActive
    ldr r13,[r13]
    cmp r13,#0
    beq zeroCopyPollMenu
    ldr sp,=dtcmIrqStackEnd
    push {r0-r3,r12,lr}
    bl gba_bottomMenuArmVBlank
    pop {r0-r3,r12,lr}
zeroCopyPollMenu:
    // Reuse the existing VCOUNT gate, menu input/draw and guest DMA/save
    // continuation. Never enter the legacy framebuffer-copy branch.
    mov r13,#0x04000000
    ldr pc,=pollScaledMenu

// Fast path for both display backends. No stack traffic, C++ calls or
// renderer changes on idle frames. Invalidate the ARM7-owned input
// cache line once before reading; the C++ path snapshots again on work.
bottomMenuDispatch:
    ldr r13,=emu_bottomMenuWorkFlags
    ldr r13,[r13]
    cmp r13,#0
    beq bottomMenuHidden
    tst r13,#1
    bne bottomMenuRun
    // Visible, idle: check both input and status; no C++ if unchanged.
    ldr r13,=gba_bottomMenuShared+32
    mcr p15,0,r13,c7,c6,1
    ldr lr,[r13]
    ldr r13,=emu_bottomMenuLastInput
    ldr r13,[r13]
    cmp lr,r13
    bne bottomMenuRun
    ldr r13,=gba_bottomMenuShared+36
    ldr lr,[r13]
    ldr r13,=emu_bottomMenuLastStatus
    ldr r13,[r13]
    cmp lr,r13
    ldreq pc,=emu_vblankDmaJumpInstruction
    b bottomMenuRun
bottomMenuHidden:
    // Closed and dormant: only the input word matters. Keep this
    // branch short and avoid a second work-flag or status load.
    ldr r13,=gba_bottomMenuShared+32
    mcr p15,0,r13,c7,c6,1
    ldr lr,[r13]
    ldr r13,=emu_bottomMenuLastInput
    ldr r13,[r13]
    cmp lr,r13
    ldreq pc,=emu_vblankDmaJumpInstruction
bottomMenuRun:
    ldr sp,=dtcmIrqStackEnd
    push {r0-r3,r12,lr}
    bl gba_bottomMenuVBlank
    pop {r0-r3,r12,lr}
    ldr pc,=emu_vblankDmaJumpInstruction

// Reuse CAP SKIP for zero-copy. No instrumentation on successful frames
// and no counter update if the menu is disabled; keep timing overhead
// isolated to skips where the frame was already not presented.
zeroCopyCountSkip:
    ldr r13,=emu_bottomMenuEnabled
    ldr r13,[r13]
    cmp r13,#0
    ldreq pc,=emu_vblankDmaJumpInstruction
    ldr r13,=emu_captureSkipped
    ldr lr,[r13]
    add lr,lr,#1
    str lr,[r13]
    b zeroCopyMenuService
.pool
#endif
.end
