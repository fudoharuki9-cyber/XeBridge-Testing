// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "report.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    const uint8_t pci[4] = {0x49, 0x9a, 0, 0};
    assert(xe_little_endian(pci) == 0x9a49);
    assert(xe_display_class(0x030000));
    assert(xe_display_class(0x038000));
    assert(!xe_display_class(0x060400));
    assert(xe_target_gpu(&(XeGPU){.vendor = 0x8086, .device = 0x9a49}));
    assert(!xe_target_gpu(&(XeGPU){.vendor = 0x10de, .device = 0x9a49}));
    assert(!xe_target_gpu(&(XeGPU){.vendor = 0x8086, .device = 0x9a40}));

    assert(xe_valid_version("15.8.1"));
    assert(xe_valid_version("26.0"));
    assert(!xe_valid_version("26."));
    assert(!xe_valid_version("26.0.1.2"));
    assert(!xe_valid_version("26.0\n"));
    assert(!xe_valid_version("26.1000"));
    assert(xe_valid_build("24H32"));
    assert(xe_valid_build("25A5295e"));
    assert(!xe_valid_build("25Ae"));
    assert(!xe_valid_build("25A1234567"));
    assert(!xe_valid_build("25A12xyz"));

    char model[32];
    xe_intel_cpu_model("11th Gen Intel(R) Core(TM) i7-1185G7 @ 3.00GHz", model);
    assert(strcmp(model, "i7-1185G7") == 0);
    xe_intel_cpu_model("Intel(R) Core(TM) i5-11300H @ 3.10GHz", model);
    assert(strcmp(model, "i5-11300H") == 0);
    xe_intel_cpu_model("Intel(R) Core(TM) i5-11300HX\"secret", model);
    assert(!*model);
    xe_intel_cpu_model("Apple M2 Pro", model);
    assert(!*model);
}
