#ifndef J2ME_CPROF_H
#define J2ME_CPROF_H

#include <stdint.h>

/* Program-counter sampling profiler (console: !cprof start|stop|dump, host: tools/dev/cprof.py). */
bool j2me_cprof_start(void);
void j2me_cprof_stop(void);
uint32_t j2me_cprof_count(int core);
const uint32_t *j2me_cprof_samples(int core);

#endif
