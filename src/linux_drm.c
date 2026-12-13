// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "linux_drm.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    const char *driver, *power;
    bool group;
    int vectors, cards, renders, render_minor;
} Drm;

static int folder(int parent, const char *name)
{
    return openat(parent, name, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
}

// Only fixed-size, single-line sysfs values. Never open config, resourceN,
// debugfs, /dev/dri or a symbolic link in a supplied snapshot.
static bool attribute(int dir, const char *name, const char *expected)
{
    struct stat st;
    if (dir < 0 || fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode)) return false;
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    char bytes[32];
    ssize_t n = !fstat(fd, &st) && S_ISREG(st.st_mode) ? read(fd, bytes, sizeof(bytes)) : -1;
    close(fd);
    if (n <= 0 || (size_t)n == sizeof(bytes)) return false;
    if (bytes[n-1] == '\n') n--;
    return (size_t)n == strlen(expected) && !memcmp(bytes, expected, (size_t)n);
}

static bool target(int fd)
{
    return attribute(fd, "vendor", "0x8086") && attribute(fd, "device", "0x9a49") &&
           (attribute(fd, "class", "0x030000") || attribute(fd, "class", "0x038000"));
}

static const char *driver_name(int fd)
{
    char path[512];
    ssize_t n = readlinkat(fd, "driver", path, sizeof(path));
    if (n <= 0 || (size_t)n == sizeof(path) || memchr(path, 0, (size_t)n)) return "unknown";
    path[n] = 0;
    const char *leaf = strrchr(path, '/');
    leaf = leaf ? leaf + 1 : path;
    return !strcmp(leaf, "i915") ? "i915" : !strcmp(leaf, "xe") ? "xe" : "other";
}

static int number(const char *s)
{
    if (!*s || (s[0] == '0' && s[1])) return -1;
    int n = 0;
    while (*s) {
        if (*s < '0' || *s > '9' || n > 100000) return -1;
        n = n * 10 + (*s++ - '0');
    }
    return n;
}

static void scan(int fd, Drm *d, bool msi)
{
    int sub = folder(fd, msi ? "msi_irqs" : "drm");
    if (sub < 0) return;
    DIR *dir = fdopendir(sub);
    if (!dir) {
        close(sub);
        return;
    }
    int cards = 0, renders = 0, vectors = 0, minor = -1;
    for (unsigned i = 0; i < 4096; i++) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (!errno) {
                if (msi) d->vectors = vectors;
                else {
                    d->cards = cards;
                    d->renders = renders;
                    d->render_minor = renders == 1 ? minor : -1;
                }
            }
            break;
        }
        const char *name = entry->d_name;
        if (msi) {
            struct stat st;
            if (number(name) >= 0 && !fstatat(sub, name, &st, AT_SYMLINK_NOFOLLOW) &&
                S_ISREG(st.st_mode)) vectors++;
            continue;
        }
        bool render = !strncmp(name, "renderD", 7);
        if (!render && strncmp(name, "card", 4)) continue;
        int index = number(name + (render ? 7 : 4));
        if (index < 0 || index > 1048575 || (render && index < 128)) continue;
        int node = folder(sub, name);
        if (node < 0) continue;
        char dev[24];
        snprintf(dev, sizeof(dev), "226:%d", index);
        if (attribute(node, "dev", dev)) {
            if (render) {
                renders++;
                minor = index;
            } else cards++;
        }
        close(node);
    }
    closedir(dir);
}

static bool inspect(int fd, Drm *d)
{
    if (!target(fd)) return false;
    *d = (Drm){driver_name(fd), "unknown", false, -1, -1, -1, -1};
    struct stat st;
    d->group = !fstatat(fd, "iommu_group", &st, AT_SYMLINK_NOFOLLOW) && S_ISLNK(st.st_mode);
    int power = folder(fd, "power");
    if (power >= 0) {
        const char *states[] = {"active", "suspended", "suspending", "resuming", "unsupported", "error"};
        for (unsigned i = 0; i < sizeof(states)/sizeof(states[0]); i++) {
            if (attribute(power, "runtime_status", states[i])) {
                d->power = states[i];
                break;
            }
        }
        close(power);
    }
    scan(fd, d, true);
    scan(fd, d, false);
    return target(fd) && !strcmp(d->driver, driver_name(fd));
}

static const char *collect(const char *snapshot, Drm *d)
{
    if (snapshot) {
        int fd = folder(AT_FDCWD, snapshot);
        if (fd < 0) return "unavailable";
        bool ok = inspect(fd, d);
        close(fd);
        return ok ? "collected" : "invalid_snapshot";
    }
#if defined(__linux__) || defined(XE_TEST_SYSFS)
#ifdef XE_TEST_SYSFS
    DIR *pci = opendir("devices");
#else
    DIR *pci = opendir("/sys/bus/pci/devices");
#endif
    if (!pci) return "unavailable";
    unsigned found = 0;
    const char *status = "not_found";
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(pci);
        if (!entry) {
            if (errno) status = "unavailable";
            break;
        }
        if (entry->d_name[0] == '.') continue;
        // PCI enumeration in the kernel's own sysfs uses directory symlinks.
        int fd = openat(dirfd(pci), entry->d_name, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
        if (fd < 0) {
            status = "unavailable";
            break;
        }
        if (target(fd)) {
            found++;
            status = found > 1 ? "ambiguous" : inspect(fd, d) ? "collected" : "unstable";
        }
        close(fd);
        if (found > 1 || !strcmp(status, "unstable")) break;
    }
    closedir(pci);
    return status;
#else
    return "unsupported_platform";
#endif
}

bool xe_linux_render_matches(int64_t major_number, int64_t minor_number)
{
    Drm d;
    return major_number == 226 && minor_number >= 128 &&
           !strcmp(collect(NULL, &d), "collected") && !strcmp(d.driver, "i915") &&
           d.renders == 1 && d.render_minor == minor_number;
}

int xe_linux_drm(const char *snapshot)
{
    Drm d;
    const char *status = collect(snapshot, &d);
    printf("{\"schema_version\":1,\"report_type\":\"linux_drm\",\"source\":\"%s\",\"status\":\"%s\"",
           snapshot ? "snapshot" : "sysfs", status);
    if (!strcmp(status, "collected")) {
        printf(",\"driver\":\"%s\",\"runtime_pm\":\"%s\",\"iommu_group_link\":%s",
               d.driver, d.power, d.group ? "true" : "false");
        if (d.cards >= 0) printf(",\"primary_nodes\":%d,\"render_nodes\":%d", d.cards, d.renders);
        if (d.vectors >= 0) printf(",\"msi_vectors\":%d", d.vectors);
    }
    puts("}");
    return fflush(stdout) == EOF || ferror(stdout) || strcmp(status, "collected") ? 1 : 0;
}
