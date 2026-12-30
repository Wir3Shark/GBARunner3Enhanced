#pragma once
// Shared between the physical ARM9 capture IRQ and its bounded PCM helper.
#define CAPTURE_COPY_CHUNKS 4
#define CAPTURE_COPY_CHUNK_BYTES 0x5000
#define CAPTURE_COPY_DMA_CONTROL (0x84000000 | (CAPTURE_COPY_CHUNK_BYTES / 4))
#define CAPTURE_SOUND_LAST_LINE 232

#ifndef __ASSEMBLER__
// Only canonical EWRAM/IWRAM. All four word reads are safe even if
// the source decrements. Exclude ROM/cache, MMIO and mirrored regions.
static inline int captureAudioSafeSource(unsigned address)
{
    const unsigned src = address & ~3u;
    return (src >= 0x0200000Cu && src <= 0x0203FFF0u) ||
           (src >= 0x0300000Cu && src <= 0x03007FF0u);
}
static inline int captureAudioSafeDestination(unsigned address)
{
    const unsigned dst = address & ~3u;
    return dst == 0x040000A0u || dst == 0x040000A4u;
}
#endif
