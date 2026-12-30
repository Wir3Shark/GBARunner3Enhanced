#include "common.h"
#include "Emulator/CaptureAudioPolicy.h"
#include "DmaTransfer.h"

extern void dma_dmaSound(u32 channel);

// Called only with physical DMA3 idle, in the existing IRQ context,
// for a pending ARM7 sync IRQ. Leave REG_IF to the regular VM handler.
// dma_dmaSound is the original service routine: tests dmaRequest,
// transfers exactly 16 bytes, clears the request and handles guest DMA IRQs.
// Only active RAM-to-FIFO channels are eligible; ROM/SD or unusual MMIO
// sources/destinations must wait for the normal ARM7 IRQ handler.
__attribute__((section(".ewram.text"), noinline))
void dma_serviceCaptureSound(void)
{
    for (u32 channel = 1; channel <= 2; ++channel)
    {
        if ((dma_state.dmaFlags & DMA_FLAG_SOUND(channel)) &&
            captureAudioSafeSource(dma_state.channels[channel].curSrc) &&
            captureAudioSafeDestination(dma_state.channels[channel].curDst))
            dma_dmaSound(channel);
    }
}
