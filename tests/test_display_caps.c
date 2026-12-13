// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "display_caps.h"

#include <assert.h>
#include <string.h>

static void word(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
}

static void fix_checksum(uint8_t *block, size_t size)
{
    unsigned sum = 0;
    for (size_t i = 0; i + 1 < size; i++) {
        sum += block[i];
    }
    block[size - 1] = (uint8_t)(0u - sum);
}

static void base_dtd(uint8_t *data, uint32_t clock)
{
    word(data, clock / 10);
    data[2] = 1920 & 0xff;
    data[3] = 280 & 0xff;
    data[4] = 0x71;
    data[5] = 1080 & 0xff;
    data[6] = 45;
    data[7] = 0x40;
}

int main(void)
{
    uint8_t edid[4 * XE_EDID_BLOCK_BYTES] = {0};
    memset(edid + 1, 0xff, 6);
    edid[18] = 1;
    edid[19] = 4;
    edid[126] = 3;
    base_dtd(edid + 54, 148500);
    fix_checksum(edid, XE_EDID_BLOCK_BYTES);

    uint8_t *cta = edid + XE_EDID_BLOCK_BYTES;
    cta[0] = 2;
    cta[1] = 3;
    cta[2] = 4;
    base_dtd(cta + 4, 297000);
    fix_checksum(cta, XE_EDID_BLOCK_BYTES);

    uint8_t *section = edid + 2 * XE_EDID_BLOCK_BYTES;
    section[0] = 0x70;
    section[1] = 0x20;
    section[2] = 23;
    section[5] = 0x22;
    section[6] = 1;
    section[7] = 20;
    uint8_t *dtd = section + 8;
    const uint32_t clock = 716400 - 1;
    word(dtd, clock);
    dtd[2] = (uint8_t)(clock >> 16);
    dtd[3] = 0x80;
    word(dtd + 4, 2880 - 1);
    word(dtd + 6, 120 - 1);
    word(dtd + 12, 1920 - 1);
    word(dtd + 14, 70 - 1);
    fix_checksum(section + 1, 28);
    fix_checksum(section, XE_EDID_BLOCK_BYTES);

    uint8_t *type_i = edid + 3 * XE_EDID_BLOCK_BYTES;
    memcpy(type_i, section, XE_EDID_BLOCK_BYTES);
    type_i[1] = 0x13;
    type_i[5] = 0x03;
    word(type_i + 8, 71640 - 1);
    type_i[10] = (uint8_t)((71640 - 1) >> 16);
    fix_checksum(type_i + 1, 28);
    fix_checksum(type_i, XE_EDID_BLOCK_BYTES);

    XeEdidTimings timings;
    assert(xe_edid_timings(edid, sizeof(edid), &timings));
    assert(!timings.partial && timings.count == 3 && timings.valid_blocks == 4);
    assert(timings.modes[0].preferred && timings.modes[0].width == 1920);
    assert(xe_timing_refresh_millihz(&timings.modes[0]) == 60000);
    assert(xe_timing_refresh_millihz(&timings.modes[1]) == 120000);
    assert(timings.modes[2].width == 2880 && timings.modes[2].height == 1920);
    assert(timings.modes[2].preferred && xe_timing_refresh_millihz(&timings.modes[2]) == 120000);

    assert(xe_edid_timings(edid, 130, &timings) && timings.partial && timings.count == 1);
    section[6] = 2;
    fix_checksum(section + 1, 28);
    fix_checksum(section, XE_EDID_BLOCK_BYTES);
    assert(xe_edid_timings(edid, sizeof(edid), &timings) && timings.count == 4);
    assert(timings.modes[2].ycbcr420 && !timings.modes[2].preferred);
    assert(!timings.modes[3].ycbcr420 && timings.modes[3].preferred);

    section[6] = 0x40; // Revisions announcing extended Type VII records are skipped.
    fix_checksum(section + 1, 28);
    fix_checksum(section, XE_EDID_BLOCK_BYTES);
    assert(xe_edid_timings(edid, sizeof(edid), &timings) && timings.partial && timings.count == 3);
    assert(xe_edid_timings(edid, 3 * XE_EDID_BLOCK_BYTES, &timings) && timings.partial && timings.count == 2);
    cta[2] = 128;
    fix_checksum(cta, XE_EDID_BLOCK_BYTES);
    assert(xe_edid_timings(edid, sizeof(edid), &timings) && timings.partial && timings.count == 2);
    cta[127] ^= 1;
    assert(xe_edid_timings(edid, sizeof(edid), &timings) && timings.partial && timings.valid_blocks == 3);
    edid[16] ^= 1;
    assert(!xe_edid_timings(edid, sizeof(edid), &timings));

    XeDpCaps caps;
    uint8_t dpcd[XE_DPCD_CAP_BYTES] = {[0] = 0x14, [1] = 30, [2] = 0x84, [6] = 1};
    assert(xe_dp_caps(dpcd, 16, &caps) && caps.lane_count == 4 && !caps.from_rate_table);
    assert(xe_dp_payload_kbps(&caps) == 25920000);
    dpcd[1] = 0;
    assert(!xe_dp_caps(dpcd, 16, &caps));
    word(dpcd + 16, 2700000 / 200);
    word(dpcd + 18, 5400000 / 200);
    assert(xe_dp_caps(dpcd, sizeof(dpcd), &caps) && caps.from_rate_table);
    assert(xe_dp_payload_kbps(&caps) == 17280000);
    dpcd[14] = 0x80;
    assert(!xe_dp_caps(dpcd, sizeof(dpcd), &caps));
    dpcd[14] = 0;
    dpcd[2] = 3;
    assert(!xe_dp_caps(dpcd, sizeof(dpcd), &caps));
}
