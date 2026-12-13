// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "display_diagnostics.h"
#include "edp_aux.h"

#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static bool read_capture(const char *path, uint8_t *bytes, size_t capacity, size_t *size)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) {
        return false;
    }
    struct stat file;
    if (fstat(fd, &file) || !S_ISREG(file.st_mode)) {
        close(fd);
        return false;
    }

    *size = 0;
    while (*size < capacity) {
        ssize_t count = read(fd, bytes + *size, capacity - *size);
        if (count <= 0) {
            close(fd);
            return count == 0;
        }
        *size += (size_t)count;
    }
    close(fd);
    return true;
}

int xe_run_display_report(const char *edid_path, const char *dpcd_path)
{
    uint8_t edid[XE_EDID_MAX_BYTES + 1];
    size_t size;
    XeEdidTimings timings;
    bool read_edid = read_capture(edid_path, edid, sizeof(edid), &size);
    bool has_edid = read_edid && xe_edid_timings(edid, size, &timings);
    const char *status = has_edid ? (timings.partial ? "partial" : "parsed")
                                 : read_edid ? "invalid_edid" : "edid_unavailable";

    uint8_t dpcd[XE_DPCD_LINK_BYTES];
    XeDpCaps caps;
    bool read_dpcd = dpcd_path && read_capture(dpcd_path, dpcd, sizeof(dpcd), &size);
    bool has_caps = read_dpcd && xe_dp_caps(dpcd, size, &caps);
    const char *dp_status = has_caps ? "parsed" : read_dpcd ? "invalid_or_unsupported"
                                           : dpcd_path ? "unavailable" : "not_provided";
    XeDpCaps link;
    bool full = has_caps && size == sizeof(dpcd);
    bool locked = full && xe_dpcd_link(dpcd, size, &link);
    uint64_t payload = has_caps ? xe_dp_payload_kbps(&caps) : 0;

    printf("{\"schema_version\":1,\"report_type\":\"display_timing_preflight\","
           "\"timing_scope\":\"progressive_detailed_timings\",\"status\":\"%s\","
           "\"dp_status\":\"%s\"", status, dp_status);
    if (has_edid) {
        printf(",\"declared_edid_blocks\":%zu,\"valid_edid_blocks\":%zu",
               timings.declared_blocks, timings.valid_blocks);
    }
    if (has_caps) {
        printf(",\"dp_lanes\":%u,\"dp_max_lane_rate_kbps\":%" PRIu32 ",\"dp_payload_kbps\":%" PRIu64,
               (unsigned)caps.lane_count, caps.max_lane_rate_kbps, payload);
    }
    if (full) {
        printf(",\"link_snapshot\":\"%s\"", locked ? "locked" : "unconfirmed");
    }
    if (locked) {
        printf(",\"link_lanes\":%u,\"link_lane_rate_kbps\":%" PRIu32 ",\"link_payload_kbps\":%" PRIu64,
               (unsigned)link.lane_count, link.max_lane_rate_kbps, xe_dp_payload_kbps(&link));
    }
    fputs(",\"modes\":[", stdout);
    for (size_t i = 0; has_edid && i < timings.count; i++) {
        const XeTiming *mode = &timings.modes[i];
        printf("%s{\"width\":%" PRIu32 ",\"height\":%" PRIu32 ",\"refresh_millihz\":%" PRIu32
               ",\"pixel_clock_khz\":%" PRIu32 ",\"preferred\":%s,\"ycbcr420\":%s",
               i ? "," : "", mode->width, mode->height, xe_timing_refresh_millihz(mode),
               mode->pixel_clock_khz, mode->preferred ? "true" : "false", mode->ycbcr420 ? "true" : "false");
        if (has_caps && !mode->ycbcr420) {
            uint64_t rgb24 = 24 * (uint64_t)mode->pixel_clock_khz;
            printf(",\"rgb_24bpp_kbps\":%" PRIu64 ",\"within_sink_payload_ceiling\":%s",
                   rgb24, rgb24 <= payload ? "true" : "false");
        }
        putchar('}');
    }
    puts("]}");
    if (fflush(stdout) == EOF || ferror(stdout)) {
        return 1;
    }
    return has_edid && (!dpcd_path || has_caps) ? 0 : 1;
}
