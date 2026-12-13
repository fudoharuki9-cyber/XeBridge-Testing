// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#ifndef XEBRIDGE_LINUX_DRM_H
#define XEBRIDGE_LINUX_DRM_H
#include <stdbool.h>
#include <stdint.h>

int xe_linux_drm(const char *snapshot);
// Compare a Vulkan DRM node with a unique target in live Linux sysfs.
bool xe_linux_render_matches(int64_t major_number, int64_t minor_number);
#endif
