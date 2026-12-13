// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tgl_snapshot.h"

#include <assert.h>

typedef struct {
    uint32_t words[21];
    uint8_t reads[10];
    unsigned count, change_after;
    uint64_t ticks, ticks_per_read;
} TestPci;

static uint32_t read_test_config(void *context, uint8_t offset)
{
    TestPci *pci = context;
    assert(pci->count < sizeof(pci->reads) && offset % 4 == 0 && offset <= 0x50);
    pci->ticks += pci->ticks_per_read;
    pci->reads[pci->count++] = offset;
    if (offset == 0 && pci->count >= pci->change_after) {
        return UINT32_MAX;
    }
    return pci->words[offset / 4];
}

static uint64_t now(void *context)
{
    TestPci *pci = context;
    return pci->ticks;
}

int main(void)
{
    const TestPci target = {
        .words = {[0] = UINT32_C(0x9a498086), [1] = 0x6, [2] = 0x03000004,
                  [4] = 0xee000004, [6] = 0xd000000c, [20] = 0x02c0},
        .change_after = 11, .ticks_per_read = 1,
    };
    TestPci pci = target;
    XeTglPreflight result;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 15, &result) == XE_TGL_CAPTURE_OK);
    assert(pci.count == 10 && pci.reads[9] == 0);
    assert(result.revision == 4 && result.ggtt_virtual_bytes == 4294967296u);
    uint8_t payload[XE_TGL_SNAPSHOT_BYTES];
    assert(xe_tgl_encode_snapshot(&result, payload));
    assert(payload[0] == 1 && payload[1] == 4 && payload[2] == 15 && payload[3] == 8 &&
           payload[4] == 64 && payload[5] == 0);

    XeTglPreflight decoded;
    assert(xe_tgl_decode_snapshot(payload, sizeof(payload), &decoded));
    assert(decoded.revision == result.revision && decoded.ggtt_virtual_bytes == result.ggtt_virtual_bytes);
    assert(decoded.registers_bar_assigned && decoded.aperture_bar_assigned);
    assert(!xe_tgl_decode_snapshot(payload, sizeof(payload) - 1, &decoded));
    payload[2] = 16;
    assert(!xe_tgl_decode_snapshot(payload, sizeof(payload), &decoded));
    payload[2] = 15;
    payload[3] = 1;
    assert(!xe_tgl_decode_snapshot(payload, sizeof(payload), &decoded));
    result.ggtt_table_bytes = 4;
    assert(!xe_tgl_encode_snapshot(&result, payload));

    pci = target;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 3, &result) == XE_TGL_CAPTURE_TIMED_OUT);
    assert(pci.count == 3 && result.ggtt_table_bytes == 4);
    pci = target;
    pci.words[0] = 0x9a408086u;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 15, &result) == XE_TGL_CAPTURE_NOT_TARGET);
    assert(pci.count == 1);
    pci = target;
    pci.words[2] = 0x06000000;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 15, &result) == XE_TGL_CAPTURE_NOT_TARGET);
    assert(pci.count == 3);
    pci = target;
    pci.change_after = 10;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 15, &result) == XE_TGL_CAPTURE_CHANGED);
    pci = target;
    pci.words[20] = 0xffff;
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 15, &result) == XE_TGL_CAPTURE_BAD_CONFIG);
    assert(xe_tgl_capture_config(&pci, read_test_config, now, 0, &result) == XE_TGL_CAPTURE_BAD_CONFIG);
}
