// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tgl_snapshot.h"

enum {
    SNAPSHOT_VERSION = 1,
    MIB = 1024 * 1024,
    MEMORY_DECODE_ON = 1,
    BUS_MASTER_ON = 2,
    REGISTER_BAR_ASSIGNED = 4,
    APERTURE_BAR_ASSIGNED = 8,
    FLAG_MASK = 15,
};

static const uint32_t target_id = ((uint32_t)XE_DEVICE << 16) | XE_VENDOR;

static void save_word(uint8_t *bytes, uint32_t value, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        bytes[i] = (uint8_t)(value >> (i * 8));
    }
}

XeTglCaptureStatus xe_tgl_capture_config(void *context, XeReadConfig32 read_config,
                                         XeClockNanos now, uint64_t timeout_ns, XeTglPreflight *out)
{
    if (!read_config || !now || !timeout_ns || !out) {
        return XE_TGL_CAPTURE_BAD_CONFIG;
    }

    const uint64_t begin = now(context);
    uint32_t identity = read_config(context, 0);
    if (now(context) - begin >= timeout_ns) {
        return XE_TGL_CAPTURE_TIMED_OUT;
    }
    if (identity != target_id) {
        return XE_TGL_CAPTURE_NOT_TARGET;
    }

    uint8_t config[XE_TGL_CONFIG_BYTES] = {0};
    save_word(config, identity, 4);

    // Check header class and type before reading the target-specific PCI word.
    static const uint8_t header_offsets[] = {0x08, 0x0c};
    for (size_t i = 0; i < sizeof(header_offsets); i++) {
        uint8_t offset = header_offsets[i];
        save_word(config + offset, read_config(context, offset), 4);
        if (now(context) - begin >= timeout_ns) {
            return XE_TGL_CAPTURE_TIMED_OUT;
        }
    }
    if (xe_tgl_decode_pci(config, 0x20).status != XE_TGL_INCOMPLETE_GRAPHICS_CONTROL) {
        return XE_TGL_CAPTURE_NOT_TARGET;
    }

    static const uint8_t resource_offsets[] = {0x04, 0x10, 0x14, 0x18, 0x1c, 0x50};
    for (size_t i = 0; i < sizeof(resource_offsets); i++) {
        uint8_t offset = resource_offsets[i];
        size_t available = sizeof(config) - offset;
        save_word(config + offset, read_config(context, offset), available < 4 ? available : 4);
        if (now(context) - begin >= timeout_ns) {
            return XE_TGL_CAPTURE_TIMED_OUT;
        }
    }

    uint32_t current_identity = read_config(context, 0);
    if (now(context) - begin >= timeout_ns) {
        return XE_TGL_CAPTURE_TIMED_OUT;
    }
    if (identity != current_identity) {
        return XE_TGL_CAPTURE_CHANGED;
    }

    XeTglPreflight decoded = xe_tgl_decode_pci(config, sizeof(config));
    if (decoded.status != XE_TGL_DECODED) {
        return XE_TGL_CAPTURE_BAD_CONFIG;
    }
    *out = decoded;
    return XE_TGL_CAPTURE_OK;
}

static bool valid_sizes(uint64_t table_mib, uint64_t stolen_mib)
{
    return (table_mib == 0 || table_mib == 2 || table_mib == 4 || table_mib == 8) &&
           ((stolen_mib <= 239 * 32 && stolen_mib % 32 == 0) ||
            (stolen_mib <= 60 && stolen_mib % 4 == 0));
}

bool xe_tgl_encode_snapshot(const XeTglPreflight *preflight, uint8_t bytes[XE_TGL_SNAPSHOT_BYTES])
{
    if (!preflight || !bytes || preflight->status != XE_TGL_DECODED ||
        preflight->ggtt_table_bytes % MIB || preflight->stolen_reservation_bytes % MIB) {
        return false;
    }
    uint64_t table_mib = preflight->ggtt_table_bytes / MIB;
    uint64_t stolen_mib = preflight->stolen_reservation_bytes / MIB;
    if (!valid_sizes(table_mib, stolen_mib)) {
        return false;
    }

    bytes[0] = SNAPSHOT_VERSION;
    bytes[1] = preflight->revision;
    bytes[2] = (uint8_t)((preflight->memory_decode_enabled ? MEMORY_DECODE_ON : 0) |
                         (preflight->bus_master_enabled ? BUS_MASTER_ON : 0) |
                         (preflight->registers_bar_assigned ? REGISTER_BAR_ASSIGNED : 0) |
                         (preflight->aperture_bar_assigned ? APERTURE_BAR_ASSIGNED : 0));
    bytes[3] = (uint8_t)table_mib;
    save_word(bytes + 4, (uint32_t)stolen_mib, 2);
    return true;
}

bool xe_tgl_decode_snapshot(const uint8_t *bytes, size_t size, XeTglPreflight *out)
{
    if (!bytes || !out || size != XE_TGL_SNAPSHOT_BYTES || bytes[0] != SNAPSHOT_VERSION ||
        (bytes[2] & ~FLAG_MASK)) {
        return false;
    }
    uint64_t table_mib = bytes[3];
    uint64_t stolen_mib = (unsigned)bytes[4] | ((unsigned)bytes[5] << 8);
    if (!valid_sizes(table_mib, stolen_mib)) {
        return false;
    }

    *out = (XeTglPreflight){
        .status = XE_TGL_DECODED,
        .revision = bytes[1],
        .memory_decode_enabled = (bytes[2] & MEMORY_DECODE_ON) != 0,
        .bus_master_enabled = (bytes[2] & BUS_MASTER_ON) != 0,
        .registers_bar_assigned = (bytes[2] & REGISTER_BAR_ASSIGNED) != 0,
        .aperture_bar_assigned = (bytes[2] & APERTURE_BAR_ASSIGNED) != 0,
        .stolen_reservation_bytes = stolen_mib * MIB,
        .ggtt_table_bytes = table_mib * MIB,
        .ggtt_virtual_bytes = table_mib * MIB / XE_GGTT_PTE_BYTES * XE_GGTT_PAGE_BYTES,
    };
    return true;
}
