// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tgl_preflight.h"

#include <assert.h>

int main(void)
{
    static const uint64_t mib = 1024 * 1024;
    uint8_t config[XE_TGL_CONFIG_BYTES] = {
        [0] = 0x86, [1] = 0x80, [2] = 0x49, [3] = 0x9a,
        [4] = 0x06, [8] = 1, [0x0b] = 3, [0x0e] = 0x80,
        [0x10] = 4, [0x14] = 0x61, [0x18] = 0x0c, [0x1c] = 0x62,
        [0x50] = 0xc0, [0x51] = 0x02,
    };
    assert(xe_tgl_decode_pci(NULL, sizeof(config)).status == XE_TGL_INCOMPLETE_HEADER);
    assert(xe_tgl_decode_pci(config, 3).status == XE_TGL_INCOMPLETE_HEADER);
    assert(xe_tgl_decode_pci(config, 31).status == XE_TGL_INCOMPLETE_HEADER);

    XeTglPreflight preflight = xe_tgl_decode_pci(config, 64);
    assert(preflight.status == XE_TGL_INCOMPLETE_GRAPHICS_CONTROL);
    assert(preflight.revision == 1 && preflight.aperture_bar_assigned);
    assert(preflight.memory_decode_enabled && preflight.bus_master_enabled);

    preflight = xe_tgl_decode_pci(config, sizeof(config));
    assert(preflight.status == XE_TGL_DECODED);
    assert(preflight.stolen_reservation_bytes == 64 * mib);
    assert(preflight.ggtt_table_bytes == 8 * mib);
    assert(preflight.ggtt_virtual_bytes == 4096 * mib);

    uint64_t offset = 0;
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 0, 15 * mib, &offset));
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 1, 16 * mib, &offset));
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 4096 * mib, 16 * mib, &offset));
    assert(xe_tgl_ggtt_entry_offset(&preflight, 0, 16 * mib, &offset));
    assert(offset == 8 * mib);
    assert(xe_tgl_ggtt_entry_offset(&preflight, 4096 * mib - 4096, 16 * mib, &offset));
    assert(offset == 16 * mib - 8);

    config[4] = 0;
    config[0x50] = 0x40;
    config[0x51] = 0xfe;
    preflight = xe_tgl_decode_pci(config, sizeof(config));
    assert(!preflight.memory_decode_enabled && !preflight.bus_master_enabled);
    assert(preflight.stolen_reservation_bytes == 60 * mib);
    assert(preflight.ggtt_table_bytes == 2 * mib && preflight.ggtt_virtual_bytes == 1024 * mib);
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 0, 16 * mib, &offset));

    config[4] = 2;
    config[0x50] = 0;
    config[0x51] = 0xf0;
    preflight = xe_tgl_decode_pci(config, sizeof(config));
    assert(preflight.stolen_reservation_bytes == 4 * mib);
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 0, 16 * mib, &offset));
    config[0x50] = 0x80;
    config[0x14] = 0;
    preflight = xe_tgl_decode_pci(config, sizeof(config));
    assert(preflight.ggtt_table_bytes == 4 * mib && !preflight.registers_bar_assigned);
    assert(!xe_tgl_ggtt_entry_offset(&preflight, 0, 16 * mib, &offset));

    config[0x51] = 0xff;
    assert(xe_tgl_decode_pci(config, sizeof(config)).status == XE_TGL_INVALID_GRAPHICS_CONTROL);
    config[0x0e] = 1;
    assert(xe_tgl_decode_pci(config, sizeof(config)).status == XE_TGL_WRONG_HEADER);
    config[0x0e] = 0;
    config[0x0b] = 6;
    assert(xe_tgl_decode_pci(config, sizeof(config)).status == XE_TGL_WRONG_HEADER);
    config[2] = 0x40;
    assert(xe_tgl_decode_pci(config, sizeof(config)).status == XE_TGL_WRONG_DEVICE);
    config[0] = config[1] = 0xff;
    assert(xe_tgl_decode_pci(config, sizeof(config)).status == XE_TGL_NO_FUNCTION);
}
