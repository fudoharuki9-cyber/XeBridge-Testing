// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_REPORT_H
#define XEBRIDGE_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "tgl_preflight.h"

#define XE_MAX_GPUS 32
#define XE_MAX_DISPLAYS 32
#define XE_LOG_LIMIT (1024u * 1024u)
#define XE_VERSION "0.5.0-dev"

typedef struct {
    uint16_t vendor, device;
    uint8_t revision;
    bool revision_known, framebuffer, accelerator, services_known;
} XeGPU;

typedef struct {
    size_t width, height, pixel_width, pixel_height;
    double refresh_hz;
    bool internal;
} XeDisplay;

typedef struct {
    size_t bytes, gpu_init, timeout, panic, link_training, reset;
    bool truncated;
    const char *status;
} XeLog;

typedef struct {
    char os[32], build[24], cpu[32];
    XeGPU gpus[XE_MAX_GPUS];
    XeDisplay displays[XE_MAX_DISPLAYS];
    size_t gpu_count, display_count;
    const char *pci_status, *display_status, *metal_status, *metal_compute_status;
    XeLog log, panic;
} XeReport;

uint32_t xe_little_endian(const uint8_t bytes[4]);
bool xe_display_class(uint32_t code);
bool xe_target_gpu(const XeGPU *gpu);
bool xe_valid_version(const char *value);
bool xe_valid_build(const char *value);
void xe_intel_cpu_model(const char *brand, char model[32]);
XeLog xe_scan_log(const char *path);
void xe_write_report(FILE *out, const XeReport *report);

#ifdef __APPLE__
int xe_graphics_path(void);
void xe_collect_mac(XeReport *report, bool run_metal, bool run_compute);
#endif
#endif
