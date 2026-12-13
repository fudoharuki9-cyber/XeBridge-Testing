// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "edp_aux.h"
#include <string.h>

enum { LINK_BW = 0x100, RATE_SET = 0x115, LANE_STATUS = 0x202 };

bool xe_dpcd_link(const uint8_t *bytes, size_t size, XeDpCaps *active)
{
    XeDpCaps caps;
    if (!active || size < XE_DPCD_LINK_BYTES || !xe_dp_caps(bytes, size, &caps)) {
        return false;
    }
    unsigned lanes = bytes[LINK_BW + 1] & 31;
    if ((lanes != 1 && lanes != 2 && lanes != 4) || lanes > caps.lane_count ||
        !(bytes[LANE_STATUS + 2] & 1)) {
        return false;
    }
    for (unsigned i = 0; i < lanes; i++) {
        unsigned status = bytes[LANE_STATUS + i / 2] >> ((i % 2) * 4);
        if ((status & 7) != 7) { // clock recovery, channel EQ and symbol lock
            return false;
        }
    }
    uint32_t rate = 0;
    unsigned bw = bytes[LINK_BW];
    if (caps.from_rate_table) {
        if (bw || bytes[RATE_SET] > 7) {
            return false;
        }
        for (unsigned i = 0; i <= bytes[RATE_SET]; i++) {
            unsigned offset = 16 + i * 2;
            uint32_t next = (bytes[offset] | bytes[offset + 1] << 8) * 200u;
            if (next <= rate || next < 1620000) {
                return false;
            }
            rate = next;
        }
    } else if (bw == 6 || bw == 10 || bw == 20 || bw == 30) {
        rate = bw * 270000;
    }
    if (!rate || rate > caps.max_lane_rate_kbps) {
        return false;
    }
    *active = (XeDpCaps){rate, (uint8_t)lanes, caps.from_rate_table};
    return true;
}

static bool read_block(const XeAuxOps *ops, void *ctx, uint64_t deadline,
                       uint8_t *capture, unsigned address, size_t bytes)
{
    for (unsigned attempt = 0; attempt < 8 && ops->now(ctx) < deadline; attempt++) {
        XeAuxReply reply = ops->read(ctx, address, capture + address, bytes, deadline);
        if (ops->now(ctx) >= deadline) {
            return false;
        }
        if (reply != XE_AUX_DEFER) {
            return reply == XE_AUX_ACK;
        }
        ops->pause(ctx);
    }
    return false;
}

bool xe_aux_link(const XeAuxOps *ops, void *ctx, uint64_t deadline, XeDpCaps *active)
{
    if (!ops || !ops->now || !ops->pause || !ops->read || !active) {
        return false;
    }
    uint8_t captures[2][XE_DPCD_LINK_BYTES] = {0};
    for (unsigned i = 0; i < 2; i++) {
        uint8_t *p = captures[i];
        if (!read_block(ops, ctx, deadline, p, 0, 16) ||
            (!p[1] && !read_block(ops, ctx, deadline, p, 16, 16)) ||
            !read_block(ops, ctx, deadline, p, LINK_BW, 2) ||
            (!p[1] && !read_block(ops, ctx, deadline, p, RATE_SET, 1)) ||
            !read_block(ops, ctx, deadline, p, LANE_STATUS, 3)) {
            return false;
        }
    }
    return !memcmp(captures[0], captures[1], XE_DPCD_LINK_BYTES) &&
           xe_dpcd_link(captures[0], XE_DPCD_LINK_BYTES, active);
}
