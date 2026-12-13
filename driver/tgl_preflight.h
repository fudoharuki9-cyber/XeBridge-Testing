// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_TGL_PREFLIGHT_H
#define XEBRIDGE_TGL_PREFLIGHT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define XE_VENDOR 0x8086
#define XE_DEVICE 0x9a49

// PCI type-0 header through the Tiger Lake graphics control word at 0x50.
enum { XE_TGL_CONFIG_BYTES = 0x52, XE_GGTT_PAGE_BYTES = 4096, XE_GGTT_PTE_BYTES = 8 };

typedef enum {
    XE_TGL_INCOMPLETE_HEADER,
    XE_TGL_NO_FUNCTION,
    XE_TGL_WRONG_DEVICE,
    XE_TGL_WRONG_HEADER,
    XE_TGL_INCOMPLETE_GRAPHICS_CONTROL,
    XE_TGL_INVALID_GRAPHICS_CONTROL,
    XE_TGL_DECODED,
} XeTglConfigStatus;

typedef struct {
    XeTglConfigStatus status;
    uint8_t revision;
    bool memory_decode_enabled;
    bool bus_master_enabled;
    bool registers_bar_assigned;
    bool aperture_bar_assigned;
    uint64_t stolen_reservation_bytes;
    uint64_t ggtt_table_bytes;
    uint64_t ggtt_virtual_bytes;
} XeTglPreflight;

// Pure PCI configuration decode. BAR address bits are checked and then discarded.
XeTglPreflight xe_tgl_decode_pci(const uint8_t *config, size_t size);

// Return a BAR0-relative PTE offset for a page-aligned GGTT virtual address.
// This does not reserve the entry, map the BAR, or read or write the hardware.
bool xe_tgl_ggtt_entry_offset(const XeTglPreflight *preflight, uint64_t gpu_address,
                              uint64_t bar0_bytes, uint64_t *byte_offset);
#endif
