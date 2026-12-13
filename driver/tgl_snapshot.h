// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_TGL_SNAPSHOT_H
#define XEBRIDGE_TGL_SNAPSHOT_H

#include "tgl_preflight.h"

enum { XE_TGL_SNAPSHOT_BYTES = 6 };
#define XE_TGL_SNAPSHOT_PROPERTY "XeBridgePreflightV1"
#define XE_TGL_BAR0_PROPERTY "XeBridgeBAR0Bytes"
#define XE_TGL_BAR2_PROPERTY "XeBridgeBAR2Bytes"
#define XE_TGL_PROVIDER_CLASS "XeBridgeReadOnly"

typedef uint32_t (*XeReadConfig32)(void *context, uint8_t offset);
typedef uint64_t (*XeClockNanos)(void *context);

typedef enum {
    XE_TGL_CAPTURE_OK,
    XE_TGL_CAPTURE_NOT_TARGET,
    XE_TGL_CAPTURE_TIMED_OUT,
    XE_TGL_CAPTURE_CHANGED,
    XE_TGL_CAPTURE_BAD_CONFIG,
} XeTglCaptureStatus;

#ifdef __cplusplus
extern "C" {
#endif

// These operations read configuration only. The clock must be monotonic.
XeTglCaptureStatus xe_tgl_capture_config(void *context, XeReadConfig32 read_config,
                                         XeClockNanos now, uint64_t timeout_ns, XeTglPreflight *out);

// Versioned, allowlisted IORegistry payload. It never contains raw PCI bytes.
bool xe_tgl_encode_snapshot(const XeTglPreflight *preflight, uint8_t bytes[XE_TGL_SNAPSHOT_BYTES]);
bool xe_tgl_decode_snapshot(const uint8_t *bytes, size_t size, XeTglPreflight *out);

#ifdef __cplusplus
}
#endif
#endif
