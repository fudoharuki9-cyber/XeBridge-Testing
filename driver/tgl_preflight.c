// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tgl_preflight.h"

enum {
    PCI_COMMAND = 0x04,
    PCI_REVISION = 0x08,
    PCI_CLASS_BASE = 0x0b,
    PCI_HEADER_TYPE = 0x0e,
    PCI_BAR0 = 0x10,
    PCI_BAR2 = 0x18,
    TGL_GRAPHICS_CONTROL = 0x50,
    MIB = 1024 * 1024,
    GTT_WINDOW_START = 8 * MIB
};

static uint16_t read_word(const uint8_t *register_bytes)
{
    return (uint16_t)(register_bytes[0] | (uint16_t)register_bytes[1] << 8);
}

static bool assigned_64_bit_bar(const uint8_t *bar, bool prefetchable)
{
    const uint8_t flags = prefetchable ? 0x0c : 0x04;
    if ((bar[0] & 0x0f) != flags) {
        return false;
    }

    // All implemented address bits must not be zero or all ones.
    bool nonzero = (bar[0] & 0xf0) != 0;
    bool all_ones = (bar[0] & 0xf0) == 0xf0;
    for (size_t i = 1; i < 8; i++) {
        nonzero |= bar[i] != 0;
        all_ones &= bar[i] == 0xff;
    }
    return nonzero && !all_ones;
}

XeTglPreflight xe_tgl_decode_pci(const uint8_t *config, size_t size)
{
    XeTglPreflight result = {.status = XE_TGL_INCOMPLETE_HEADER};
    if (!config || size < 4) {
        return result;
    }
    uint16_t vendor = read_word(config);
    if (vendor == 0xffff) {
        result.status = XE_TGL_NO_FUNCTION;
        return result;
    }
    if (vendor != XE_VENDOR || read_word(config + 2) != XE_DEVICE) {
        result.status = XE_TGL_WRONG_DEVICE;
        return result;
    }
    if (size < PCI_BAR2 + 8) {
        return result;
    }
    if ((config[PCI_HEADER_TYPE] & 0x7f) != 0 || config[PCI_CLASS_BASE] != 0x03) {
        result.status = XE_TGL_WRONG_HEADER;
        return result;
    }

    uint16_t command = read_word(config + PCI_COMMAND);
    result.revision = config[PCI_REVISION];
    result.memory_decode_enabled = (command & 0x02) != 0;
    result.bus_master_enabled = (command & 0x04) != 0;
    result.registers_bar_assigned = assigned_64_bit_bar(config + PCI_BAR0, false);
    result.aperture_bar_assigned = assigned_64_bit_bar(config + PCI_BAR2, true);
    result.status = XE_TGL_INCOMPLETE_GRAPHICS_CONTROL;
    if (size < XE_TGL_CONFIG_BYTES) {
        return result;
    }

    uint16_t graphics_control = read_word(config + TGL_GRAPHICS_CONTROL);
    unsigned stolen_code = graphics_control >> 8;
    unsigned ggtt_code = (graphics_control >> 6) & 0x03;
    if (stolen_code == 0xff) {
        result.status = XE_TGL_INVALID_GRAPHICS_CONTROL;
        return result;
    }
    unsigned stolen_mib = stolen_code < 0xf0 ? 32 * stolen_code : 4 * (stolen_code - 0xef);
    result.stolen_reservation_bytes = (uint64_t)stolen_mib * MIB;
    result.ggtt_table_bytes = ggtt_code ? (uint64_t)MIB << ggtt_code : 0;
    result.ggtt_virtual_bytes = result.ggtt_table_bytes / XE_GGTT_PTE_BYTES * XE_GGTT_PAGE_BYTES;
    result.status = XE_TGL_DECODED;
    return result;
}

bool xe_tgl_ggtt_entry_offset(const XeTglPreflight *preflight, uint64_t gpu_address,
                              uint64_t bar0_bytes, uint64_t *byte_offset)
{
    if (!preflight || !byte_offset || preflight->status != XE_TGL_DECODED ||
        !preflight->registers_bar_assigned || !preflight->memory_decode_enabled ||
        gpu_address % XE_GGTT_PAGE_BYTES || gpu_address >= preflight->ggtt_virtual_bytes ||
        bar0_bytes < GTT_WINDOW_START ||
        preflight->ggtt_table_bytes > bar0_bytes - GTT_WINDOW_START) {
        return false;
    }
    *byte_offset = GTT_WINDOW_START + gpu_address / XE_GGTT_PAGE_BYTES * XE_GGTT_PTE_BYTES;
    return true;
}
