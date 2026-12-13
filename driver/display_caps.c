// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "display_caps.h"

enum { EDID_DTD_BASE = 54, EDID_DTD_BYTES = 18, DISPLAYID_DTD_BYTES = 20 };

static uint32_t word_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8);
}

static bool checksum_ok(const uint8_t *data, size_t length)
{
    unsigned sum = 0;
    for (size_t i = 0; i < length; i++) {
        sum += data[i];
    }
    return (sum & 0xff) == 0;
}

static void add_timing(XeEdidTimings *result, XeTiming timing)
{
    if (!timing.width || !timing.height || timing.htotal <= timing.width || timing.vtotal <= timing.height) {
        result->partial = true;
        return;
    }
    for (size_t i = 0; i < result->count; i++) {
        XeTiming *mode = &result->modes[i];
        if (mode->width == timing.width && mode->height == timing.height &&
            mode->htotal == timing.htotal && mode->vtotal == timing.vtotal &&
            mode->pixel_clock_khz == timing.pixel_clock_khz && mode->ycbcr420 == timing.ycbcr420) {
            mode->preferred |= timing.preferred;
            return;
        }
    }
    if (result->count == XE_EDID_MAX_MODES) {
        result->partial = true;
        return;
    }
    result->modes[result->count++] = timing;
}

static void edid_dtd(XeEdidTimings *result, const uint8_t *data, bool preferred)
{
    uint32_t pixel_clock = word_le(data) * 10;
    if (!pixel_clock || (data[17] & 0x80)) {
        return;
    }
    uint32_t width = data[2] | ((uint32_t)(data[4] & 0xf0) << 4);
    uint32_t hblank = data[3] | ((uint32_t)(data[4] & 0x0f) << 8);
    uint32_t height = data[5] | ((uint32_t)(data[7] & 0xf0) << 4);
    uint32_t vblank = data[6] | ((uint32_t)(data[7] & 0x0f) << 8);
    add_timing(result, (XeTiming){.width = width, .height = height, .htotal = width + hblank,
                                .vtotal = height + vblank, .pixel_clock_khz = pixel_clock,
                                .preferred = preferred});
}

static bool parse_cta(XeEdidTimings *result, const uint8_t *extension)
{
    uint8_t first = extension[2];
    if (!first) {
        return true;
    }
    if (first < 4 || first > 127) {
        return false;
    }
    for (size_t i = first; i + EDID_DTD_BYTES <= 127; i += EDID_DTD_BYTES) {
        edid_dtd(result, extension + i, false);
    }
    return true;
}

static void displayid_dtd(XeEdidTimings *result, const uint8_t *data, bool type_vii,
                          uint8_t block_revision)
{
    if (data[3] & 0x10) {
        return;
    }
    uint32_t clock = (word_le(data) | ((uint32_t)data[2] << 16)) + 1;
    uint32_t width = word_le(data + 4) + 1;
    uint32_t height = word_le(data + 12) + 1;
    add_timing(result, (XeTiming){.width = width, .height = height,
                                .htotal = width + word_le(data + 6) + 1,
                                .vtotal = height + word_le(data + 14) + 1,
                                .pixel_clock_khz = type_vii ? clock : clock * 10,
                                .preferred = block_revision < 2 && (data[3] & 0x80),
                                .ycbcr420 = block_revision >= 2 && (data[3] & 0x80)});
}

static bool parse_displayid(XeEdidTimings *result, const uint8_t *extension)
{
    size_t end = 5 + (size_t)extension[2];
    uint8_t major = extension[1] >> 4;
    if ((major != 1 && major != 2) || end >= 127 || !checksum_ok(extension + 1, end)) {
        return false;
    }

    for (size_t pos = 5; pos < end;) {
        if (end - pos < 3) {
            return false;
        }
        uint8_t tag = extension[pos];
        uint8_t revision = extension[pos + 1];
        size_t length = extension[pos + 2];
        pos += 3;
        if (length > end - pos) {
            return false;
        }
        if ((major == 1 && tag == 0x03) || (major == 2 && tag == 0x22)) {
            // The supported layouts have 20 bytes per record. Type VII can
            // declare a larger record; leave that layout to a later decoder.
            uint8_t block_revision = revision & 7;
            if (length % DISPLAYID_DTD_BYTES ||
                (tag == 0x22 && ((revision & 0x70) || block_revision > 2))) {
                return false;
            }
            for (size_t i = 0; i < length; i += DISPLAYID_DTD_BYTES) {
                displayid_dtd(result, extension + pos + i, tag == 0x22, block_revision);
            }
        }
        pos += length;
    }
    return true;
}

bool xe_edid_timings(const uint8_t *bytes, size_t size, XeEdidTimings *out)
{
    if (!bytes || !out || size < XE_EDID_BLOCK_BYTES || size > XE_EDID_MAX_BYTES ||
        bytes[0] != 0 || bytes[7] != 0 || bytes[18] != 1 || bytes[19] > 4 ||
        !checksum_ok(bytes, XE_EDID_BLOCK_BYTES)) {
        return false;
    }
    for (size_t i = 1; i <= 6; i++) {
        if (bytes[i] != 0xff) {
            return false;
        }
    }

    out->count = 0;
    out->valid_blocks = 1;
    out->declared_blocks = (size_t)bytes[126] + 1;
    out->partial = size != out->declared_blocks * XE_EDID_BLOCK_BYTES;
    for (size_t i = EDID_DTD_BASE; i + EDID_DTD_BYTES <= 126; i += EDID_DTD_BYTES) {
        bool preferred = i == EDID_DTD_BASE && (bytes[19] >= 4 || (bytes[24] & 2));
        edid_dtd(out, bytes + i, preferred);
    }
    for (size_t i = 1; i < out->declared_blocks && i < size / XE_EDID_BLOCK_BYTES; i++) {
        const uint8_t *extension = bytes + i * XE_EDID_BLOCK_BYTES;
        if (!checksum_ok(extension, XE_EDID_BLOCK_BYTES)) {
            out->partial = true;
            continue;
        }
        out->valid_blocks++;
        bool parsed = false;
        if (extension[0] == 0x02) {
            parsed = parse_cta(out, extension);
        } else if (extension[0] == 0x70) {
            parsed = parse_displayid(out, extension);
        }
        out->partial |= !parsed;
    }
    return true;
}

uint32_t xe_timing_refresh_millihz(const XeTiming *timing)
{
    uint64_t pixels = (uint64_t)timing->htotal * timing->vtotal;
    if (!pixels) {
        return 0;
    }
    uint64_t rate = ((uint64_t)timing->pixel_clock_khz * 1000000 + pixels / 2) / pixels;
    return rate <= UINT32_MAX ? (uint32_t)rate : 0;
}

bool xe_dp_caps(const uint8_t *bytes, size_t size, XeDpCaps *out)
{
    if (!bytes || !out || size < 16 || bytes[0] < 0x10 || bytes[0] > 0x14 ||
        !(bytes[6] & 1) || (bytes[14] & 0x80)) {
        return false;
    }
    uint8_t lanes = bytes[2] & 0x1f;
    if (lanes != 1 && lanes != 2 && lanes != 4) {
        return false;
    }

    uint32_t rate = 0;
    if (bytes[1] == 0 && size >= XE_DPCD_CAP_BYTES) {
        for (size_t i = 16; i < XE_DPCD_CAP_BYTES; i += 2) {
            uint32_t standard_rate = word_le(bytes + i) * 200;
            if (!standard_rate) {
                break;
            }
            if (standard_rate < 1620000 || standard_rate > 8100000) {
                return false;
            }
            if (standard_rate > rate) {
                rate = standard_rate;
            }
        }
    } else if (bytes[1] == 6 || bytes[1] == 10 || bytes[1] == 20 || bytes[1] == 30) {
        rate = (uint32_t)bytes[1] * 270000;
    }
    if (!rate) {
        return false;
    }
    *out = (XeDpCaps){.max_lane_rate_kbps = rate, .lane_count = lanes,
                     .from_rate_table = bytes[1] == 0};
    return true;
}

uint64_t xe_dp_payload_kbps(const XeDpCaps *caps)
{
    return (uint64_t)caps->max_lane_rate_kbps * caps->lane_count * 8 / 10;
}
