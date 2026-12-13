// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_DISPLAY_CAPS_H
#define XEBRIDGE_DISPLAY_CAPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { XE_EDID_BLOCK_BYTES = 128, XE_EDID_MAX_BYTES = 256 * XE_EDID_BLOCK_BYTES,
       XE_EDID_MAX_MODES = 64, XE_DPCD_CAP_BYTES = 32 };

typedef struct {
    uint32_t width, height, htotal, vtotal, pixel_clock_khz;
    bool preferred, ycbcr420;
} XeTiming;

typedef struct {
    XeTiming modes[XE_EDID_MAX_MODES];
    size_t count, valid_blocks, declared_blocks;
    bool partial;
} XeEdidTimings;

typedef struct {
    uint32_t max_lane_rate_kbps;
    uint8_t lane_count;
    bool from_rate_table;
} XeDpCaps;

// Extract progressive explicit pixel timings, without copying identifying EDID data.
bool xe_edid_timings(const uint8_t *bytes, size_t size, XeEdidTimings *out);
uint32_t xe_timing_refresh_millihz(const XeTiming *timing);

// Decode the captured legacy/eDP receiver capabilities at DPCD offsets 0x000–0x01f.
bool xe_dp_caps(const uint8_t *bytes, size_t size, XeDpCaps *out);
uint64_t xe_dp_payload_kbps(const XeDpCaps *caps);
#endif
