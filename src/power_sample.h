// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_POWER_SAMPLE_H
#define XEBRIDGE_POWER_SAMPLE_H
#include <stdbool.h>
#include <stdint.h>

// Average package power over a bounded sampling period. Supports a single wrap.
bool xe_rapl_average_mw(uint64_t initial_uj, uint64_t final_uj, uint64_t range_uj,
                        uint64_t elapsed_ns, uint64_t *power_mw);
int xe_run_power_sample(unsigned seconds);
#endif
