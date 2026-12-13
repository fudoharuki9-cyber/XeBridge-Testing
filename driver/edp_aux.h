// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_EDP_AUX_H
#define XEBRIDGE_EDP_AUX_H
#include "display_caps.h"

enum { XE_DPCD_LINK_BYTES = 0x205 };
typedef enum { XE_AUX_ERROR, XE_AUX_ACK, XE_AUX_DEFER } XeAuxReply;

typedef struct {
    // ACK requires an exact byte count. The adapter must bound each transfer.
    XeAuxReply (*read)(void *, uint32_t, uint8_t *, size_t, uint64_t deadline);
    uint64_t (*now)(void *);
    void (*pause)(void *);
} XeAuxOps;

bool xe_aux_link(const XeAuxOps *ops, void *context, uint64_t deadline, XeDpCaps *active);
bool xe_dpcd_link(const uint8_t *bytes, size_t size, XeDpCaps *active);
#endif
