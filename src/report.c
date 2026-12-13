// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "report.h"

#include <fcntl.h>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

uint32_t xe_little_endian(const uint8_t bytes[4])
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

bool xe_display_class(uint32_t code)
{
    return (code >> 16) == 3;
}

bool xe_target_gpu(const XeGPU *gpu)
{
    return gpu->vendor == XE_VENDOR && gpu->device == XE_DEVICE;
}

static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool upper(char c) { return c >= 'A' && c <= 'Z'; }

bool xe_valid_version(const char *value)
{
    size_t groups = 1, digits = 0;
    for (; *value; value++) {
        if (*value == '.' && digits && groups < 3) {
            groups++;
            digits = 0;
        } else if (digit(*value) && digits < 3) {
            digits++;
        } else {
            return false;
        }
    }
    return groups >= 2 && digits > 0;
}

bool xe_valid_build(const char *value)
{
    if (strlen(value) < 4 || !digit(value[0]) || !digit(value[1]) || !upper(value[2])) {
        return false;
    }
    const char *end = value + 3;
    while (digit(*end) && end < value + 9) {
        end++;
    }
    if (end == value + 3) {
        return false;
    }
    return *end == '\0' || (*end >= 'a' && *end <= 'z' && end[1] == '\0');
}

void xe_intel_cpu_model(const char *brand, char model[32])
{
    model[0] = '\0';
    const char *core = strstr(brand, "Intel(R) Core(TM) i");
    if (!core) {
        return;
    }
    const char *start = core + strlen("Intel(R) Core(TM) ");
    if (!start[1] || !strchr("3579", start[1]) || start[2] != '-') {
        return;
    }
    const char *end = start + 3;
    while (digit(*end) && end < start + 8) {
        end++;
    }
    if (end < start + 7) {
        return;
    }
    if (end[0] == 'G' && (end[1] == '1' || end[1] == '4' || end[1] == '7')) {
        end += 2;
    } else {
        while (upper(*end) && end < start + 11) {
            end++;
        }
    }
    if (*end == '\0' || *end == ' ') {
        size_t length = (size_t)(end - start);
        memcpy(model, start, length);
        model[length] = '\0';
    }
}

static void count_events(XeLog *log, const char *line)
{
    bool gpu = strstr(line, "i915") || strstr(line, "irisxe") ||
               strstr(line, "xebridge") || strstr(line, "guc") ||
               strstr(line, "framebuffer") || strstr(line, "nmxgpu") ||
               strstr(line, "whateverxe") || strstr(line, "appleinteltgl");
    log->gpu_init += gpu && (strstr(line, "init") || strstr(line, "start") || strstr(line, "attach"));
    log->timeout += gpu && (strstr(line, "timeout") || strstr(line, "timed out"));
    log->link_training += gpu && (strstr(line, "link train") || strstr(line, "link_train"));
    log->reset += gpu && strstr(line, "reset");
    log->panic += strstr(line, "panic(") || strstr(line, "\"panicstring\"") ||
                  strstr(line, "kernel panic");
}

XeLog xe_scan_log(const char *path)
{
    XeLog log = {.status = "unavailable"};
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return log;
    }

    struct stat file;
    if (fstat(fd, &file) || !S_ISREG(file.st_mode)) {
        close(fd);
        return log;
    }

    FILE *input = fdopen(fd, "r");
    if (!input) {
        close(fd);
        return log;
    }

    char line[4096];
    size_t used = 0;
    int byte;
    log.status = "scanned";
    while (log.bytes < XE_LOG_LIMIT && (byte = fgetc(input)) != EOF) {
        log.bytes++;
        if (byte == '\n' || used == sizeof(line) - 1) {
            line[used] = '\0';
            count_events(&log, line);
            used = 0;
        }
        if (byte != '\n') {
            line[used++] = (char)(upper((char)byte) ? byte + ('a' - 'A') : byte == 0 ? ' ' : byte);
        }
    }
    if (log.bytes == XE_LOG_LIMIT) {
        log.truncated = fgetc(input) != EOF;
    }
    if (used) {
        line[used] = '\0';
        count_events(&log, line);
    }
    if (ferror(input)) {
        log.status = "read_error";
    }
    fclose(input);
    return log;
}

static void write_log(FILE *out, const XeLog *log)
{
    fprintf(out, "{\"status\":\"%s\",\"bytes\":%zu,\"truncated\":%s,\"gpu_init\":%zu,"
                 "\"timeout\":%zu,\"panic\":%zu,\"link_training\":%zu,\"reset\":%zu}",
            log->status, log->bytes, log->truncated ? "true" : "false", log->gpu_init,
            log->timeout, log->panic, log->link_training, log->reset);
}

static void write_optional_string(FILE *out, const char *value)
{
    if (*value) {
        fprintf(out, "\"%s\"", value);
    } else {
        fputs("null", out);
    }
}

static const char *observed(bool value, bool known)
{
    return known ? (value ? "true" : "false") : "null";
}

void xe_write_report(FILE *out, const XeReport *report)
{
    fputs("{\n  \"schema_version\":1,\n  \"tool_version\":\"" XE_VERSION "\",\n  \"os_version\":", out);
    write_optional_string(out, report->os);
    fputs(",\n  \"os_build\":", out);
    write_optional_string(out, report->build);
    fputs(",\n  \"intel_cpu_model\":", out);
    write_optional_string(out, report->cpu);
    fprintf(out, ",\n  \"pci_status\":\"%s\",\n  \"pci_display_devices\":[", report->pci_status);
    for (size_t i = 0; i < report->gpu_count; i++) {
        const XeGPU *gpu = &report->gpus[i];
        fprintf(out, "%s{\"pci_id\":\"%04x:%04x\",\"revision\":",
                i ? "," : "", (unsigned)gpu->vendor, (unsigned)gpu->device);
        if (gpu->revision_known) {
            fprintf(out, "%u", (unsigned)gpu->revision);
        } else {
            fputs("null", out);
        }
        fprintf(out, ",\"target_match\":%s,\"framebuffer_service\":%s,\"accelerator_service\":%s}",
                observed(xe_target_gpu(gpu), true), observed(gpu->framebuffer, gpu->services_known),
                observed(gpu->accelerator, gpu->services_known));
    }
    fprintf(out, "],\n  \"display_status\":\"%s\",\n  \"active_displays\":[", report->display_status);
    for (size_t i = 0; i < report->display_count; i++) {
        const XeDisplay *d = &report->displays[i];
        fprintf(out, "%s{\"internal\":%s,\"logical_width\":%zu,\"logical_height\":%zu,"
                     "\"pixel_width\":%zu,\"pixel_height\":%zu,\"refresh_hz\":",
                i ? "," : "", observed(d->internal, true), d->width, d->height, d->pixel_width, d->pixel_height);
        if (isfinite(d->refresh_hz) && d->refresh_hz > 0) {
            fprintf(out, "%.3f", d->refresh_hz);
        } else {
            fputs("null", out);
        }
        fputc('}', out);
    }
    fprintf(out, "],\n  \"metal_draw\":\"%s\",\n  \"metal_compute\":\"%s\",\n  \"gpu_log\":",
            report->metal_status, report->metal_compute_status);
    write_log(out, &report->log);
    fputs(",\n  \"panic_log\":", out);
    write_log(out, &report->panic);
    fputs("\n}\n", out);
}
