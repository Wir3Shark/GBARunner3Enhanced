#include "common.h"
#include <assert.h>
#include <stdio.h>
#include "Emulator/CaptureAudioPolicy.h"
#include "Peripherals/DmaTransfer.h"
#include "GbaSound7.h"
#include "GbaTimer.h"

dma_state_t dma_state;
void dma_serviceCaptureSound(void);
static unsigned issued, serviced[4];
static bool pending[4];

void dma_dmaSound(u32 channel)
{
    assert(channel == 1 || channel == 2);
    if (pending[channel])
    {
        pending[channel] = false;
        ++serviced[channel];
    }
}
void ipc_triggerArm7Irq(void) { ++issued; }
void gbs_init(void) {}
static void tick(void)
{
    s16 left, right;
    gbas_updateMixer(&left, &right);
}
int main(void)
{
    _Static_assert(CAPTURE_COPY_CHUNKS * CAPTURE_COPY_CHUNK_BYTES == 256*160*2, "full frame");
    _Static_assert(CAPTURE_COPY_DMA_CONTROL == 0x84001400, "20 KiB DMA control");
    _Static_assert(CAPTURE_SOUND_LAST_LINE < 263, "VBlank checkpoint limit");
    assert(captureAudioSafeSource(0x02010000));
    assert(captureAudioSafeSource(0x03001000));
    assert(!captureAudioSafeSource(0x08000000));
    assert(!captureAudioSafeSource(0x02200000));
    assert(!captureAudioSafeSource(0x02000008));
    assert(!captureAudioSafeSource(0x03007ff4));
    assert(!captureAudioSafeDestination(0x04000084));
    dma_state.channels[1].curSrc=0x02001000;
    dma_state.channels[1].curDst=0x040000a0;
    dma_state.channels[2].curSrc=0x03001000;
    dma_state.channels[2].curDst=0x040000a4;
    pending[1]=pending[2]=true;
    dma_serviceCaptureSound(); // inactive channels
    assert(serviced[1]==0 && serviced[2]==0);
    dma_state.dmaFlags=DMA_FLAG_SOUND(1)|DMA_FLAG_SOUND(2);
    dma_serviceCaptureSound();
    assert(serviced[1]==1 && serviced[2]==1);
    dma_serviceCaptureSound(); // same hardware IF, no duplicate request
    assert(serviced[1]==1 && serviced[2]==1);
    pending[1]=pending[2]=true;
    dma_state.channels[1].curSrc=0x08000000;
    dma_state.channels[2].curDst=0x04000084;
    dma_serviceCaptureSound();
    assert(serviced[1]==1 && serviced[2]==1);
    assert(pending[1] && pending[2]);
    dma_state.channels[1].curSrc=0x02001000;
    dma_serviceCaptureSound();
    assert(serviced[1]==2 && serviced[2]==1);
    puts("PASS: capture burst coverage, DMA control, valid RAM/FIFO gating, inactive and repeated requests, ROM/MMIO deferral (mock service)");

    gbas_shared_t sound={0};
    gbas_init(&sound);
    assert(gbas_getPcmGapTicks()==0);
    gbas_setTimerReload(0,0xfe00); // one overflow per 512 ticks
    gbas_setTimerControl(0,GBAT_CONTROL_ENABLED);
    gbas_setSoundCntHHi(3); // A routed L/R, B disabled
    tick(); // master disabled
    assert(gbas_getPcmGapTicks()==0 && issued==0);
    sound.masterEnable=true;
    tick(); // timer now overflowing
    assert(gbas_getPcmGapTicks()==1 && issued==2);
    tick(); // same pending requests, no new IRQ
    assert(gbas_getPcmGapTicks()==2 && issued==2);
    sound.directChannels[0].fifo[0]=0x01020304u;
    sound.directChannels[0].writeOffset=1;
    sound.directChannels[0].dmaRequest=false;
    for (int i=0; i<4; ++i) tick(); // four available samples
    assert(gbas_getPcmGapTicks()==2);
    tick(); // no more samples
    assert(gbas_getPcmGapTicks()==3);
    gbas_setSoundCntHHi(0); // no routed channels
    tick();
    assert(gbas_getPcmGapTicks()==3);
    gbas_setSoundCntHHi(0x30); // B only
    tick();
    assert(gbas_getPcmGapTicks()==4);
    sound.masterEnable=false;
    tick();
    assert(gbas_getPcmGapTicks()==4);
    gbas_init(&sound);
    assert(gbas_getPcmGapTicks()==0);
    puts("PASS: actual ARM7 mixer PCM gap count, routed/unrouted channels, queued samples, master-off, reset");
    return 0;
}
