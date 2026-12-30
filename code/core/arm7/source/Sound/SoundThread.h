#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void sndt_start(void);
// Peak samples due at a mixer wake and wakes which exhausted the nominal
// half-ring lead. These are timing indicators, not measured audible dropouts.
void sndt_getTimingStats(unsigned* peak, unsigned* late);

#ifdef __cplusplus
}
#endif
