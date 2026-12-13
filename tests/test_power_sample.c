// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "power_sample.h"

#include <assert.h>
#include <stddef.h>

int main(void)
{
    uint64_t power = 0;
    assert(xe_rapl_average_mw(1000000, 2000000, 10000000, 1000000000, &power) && power == 1000);
    assert(xe_rapl_average_mw(9500000, 500000, 10000000, 1000000000, &power) && power == 1000);
    assert(xe_rapl_average_mw(500000, 500000, 10000000, 1000000000, &power) && !power);
    assert(!xe_rapl_average_mw(0, 1, 10, 0, &power));
    assert(!xe_rapl_average_mw(0, 1, 0, 1, &power));
    assert(!xe_rapl_average_mw(0, 11, 10, 1, &power));
    assert(!xe_rapl_average_mw(11, 0, 10, 1, &power));
    assert(!xe_rapl_average_mw(0, UINT64_MAX, UINT64_MAX, 1, &power));
    assert(!xe_rapl_average_mw(0, 1, 10, 1, NULL));
}
