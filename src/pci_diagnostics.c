// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pci_diagnostics.h"
#include "tgl_snapshot.h"

#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
#include <CoreFoundation/CFNumber.h>
#include <IOKit/IOKitLib.h>
#endif

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#endif

static const char *const status_names[] = {
    [XE_TGL_INCOMPLETE_HEADER] = "incomplete_header",
    [XE_TGL_NO_FUNCTION] = "no_function",
    [XE_TGL_WRONG_DEVICE] = "wrong_device",
    [XE_TGL_WRONG_HEADER] = "wrong_header",
    [XE_TGL_INCOMPLETE_GRAPHICS_CONTROL] = "incomplete_graphics_control",
    [XE_TGL_INVALID_GRAPHICS_CONTROL] = "invalid_graphics_control",
    [XE_TGL_DECODED] = "decoded",
};

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}

static bool read_config(int directory, const char *filename, XeTglPreflight *preflight)
{
    int fd = openat(directory, filename, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return false;
    }
    struct stat info;
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
        close(fd);
        return false;
    }

    uint8_t bytes[XE_TGL_CONFIG_BYTES];
    size_t size = 0;
    ssize_t count = 0;
    while (size < sizeof(bytes)) {
        count = read(fd, bytes + size, sizeof(bytes) - size);
        if (count <= 0) {
            break;
        }
        size += (size_t)count;
    }
    close(fd);
    if (count < 0 && size == 0) {
        return false;
    }
    *preflight = xe_tgl_decode_pci(bytes, size);
    return true;
}

static void print_device(const XeTglPreflight *device, uint64_t bar0_bytes, uint64_t bar2_bytes)
{
    printf("{\"status\":\"%s\"", status_names[device->status]);
    if (device->status >= XE_TGL_INCOMPLETE_GRAPHICS_CONTROL) {
        printf(",\"pci_id\":\"%04x:%04x\",\"revision\":%u,\"memory_decode_enabled\":%s,"
               "\"bus_master_enabled\":%s,\"registers_bar_assigned\":%s,"
               "\"aperture_bar_assigned\":%s",
               (unsigned)XE_VENDOR, (unsigned)XE_DEVICE, (unsigned)device->revision,
               json_bool(device->memory_decode_enabled), json_bool(device->bus_master_enabled),
               json_bool(device->registers_bar_assigned), json_bool(device->aperture_bar_assigned));
    }
    if (bar0_bytes && device->registers_bar_assigned) {
        printf(",\"registers_bar_bytes\":%" PRIu64, bar0_bytes);
    }
    if (bar2_bytes && device->aperture_bar_assigned) {
        printf(",\"aperture_bar_bytes\":%" PRIu64, bar2_bytes);
    }
    if (device->status == XE_TGL_DECODED) {
        printf(",\"stolen_reservation_bytes\":%" PRIu64 ",\"ggtt_table_bytes\":%" PRIu64
               ",\"ggtt_virtual_bytes\":%" PRIu64, device->stolen_reservation_bytes,
               device->ggtt_table_bytes, device->ggtt_virtual_bytes);
        if (bar0_bytes && device->registers_bar_assigned && device->memory_decode_enabled) {
            uint64_t offset;
            printf(",\"ggtt_table_fits_bar0\":%s",
                   json_bool(xe_tgl_ggtt_entry_offset(device, 0, bar0_bytes, &offset)));
        }
    }
    putchar('}');
}

#ifdef __linux__
static FILE *open_attribute(int directory, const char *name)
{
    int fd = openat(directory, name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return NULL;
    }
    FILE *file = fdopen(fd, "r");
    if (!file) {
        close(fd);
    }
    return file;
}

static bool read_identity(int directory, const char *name, unsigned *value)
{
    FILE *file = open_attribute(directory, name);
    if (!file) {
        return false;
    }
    bool success = fscanf(file, "%x", value) == 1;
    fclose(file);
    return success;
}

static void read_resources(int directory, uint64_t bars[3])
{
    // "resource" is text metadata. The resource0/resource2 MMIO files stay closed.
    FILE *file = open_attribute(directory, "resource");
    if (!file) {
        return;
    }
    char line[96];
    for (size_t i = 0; i < 3 && fgets(line, sizeof(line), file); i++) {
        uint64_t start, end, flags;
        if (sscanf(line, "%" SCNx64 " %" SCNx64 " %" SCNx64, &start, &end, &flags) == 3 &&
            (flags & 0x1f00) == 0x0200 && !(flags & 0x30000000) && start && end >= start) {
            bars[i] = end - start + 1;
        }
    }
    fclose(file);
}

static bool select_pci_target(int directory)
{
    unsigned vendor, device;
    return read_identity(directory, "vendor", &vendor) && vendor == XE_VENDOR &&
           read_identity(directory, "device", &device) && device == XE_DEVICE;
}

static int print_linux_devices(void)
{
    DIR *devices = opendir("/sys/bus/pci/devices");
    if (!devices) {
        return -1;
    }
    unsigned found = 0;
    int error;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(devices);
        if (!entry) {
            error = errno;
            break;
        }
        if (entry->d_name[0] == '.') {
            continue;
        }
        int directory = openat(dirfd(devices), entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (directory < 0) {
            continue;
        }
        if (select_pci_target(directory)) {
            if (found++) {
                putchar(',');
            }
            XeTglPreflight preflight;
            if (read_config(directory, "config", &preflight)) {
                uint64_t bars[3] = {0};
                read_resources(directory, bars);
                print_device(&preflight, bars[0], bars[2]);
            } else {
                fputs("{\"status\":\"config_unavailable\"}", stdout);
            }
        }
        close(directory);
    }
    closedir(devices);
    return error ? -1 : 0;
}
#endif

#ifdef __APPLE__
static uint64_t bar_length(io_service_t service, CFStringRef key)
{
    CFTypeRef value = IORegistryEntryCreateCFProperty(service, key, kCFAllocatorDefault, 0);
    int64_t bytes = 0;
    if (value) {
        if (CFGetTypeID(value) != CFNumberGetTypeID() ||
            !CFNumberGetValue((CFNumberRef)value, kCFNumberSInt64Type, &bytes)) {
            bytes = 0;
        }
        CFRelease(value);
    }
    return bytes >= 4096 && !(bytes & (bytes - 1)) ? (uint64_t)bytes : 0;
}

static const char *print_macos_devices(void)
{
    CFMutableDictionaryRef matching = IOServiceMatching(XE_TGL_PROVIDER_CLASS);
    if (!matching) {
        return "enumeration_failed";
    }

    io_iterator_t services = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, matching, &services) != KERN_SUCCESS) {
        return "enumeration_failed";
    }
    if (services == IO_OBJECT_NULL) {
        return "not_attached";
    }

    bool found = false;
    io_service_t service;
    while ((service = IOIteratorNext(services))) {
        if (found) {
            putchar(',');
        }
        found = true;
        CFTypeRef property = IORegistryEntryCreateCFProperty(
            service, CFSTR(XE_TGL_SNAPSHOT_PROPERTY), kCFAllocatorDefault, 0);
        XeTglPreflight preflight;
        if (property && CFGetTypeID(property) == CFDataGetTypeID() &&
            CFDataGetLength((CFDataRef)property) == XE_TGL_SNAPSHOT_BYTES &&
            xe_tgl_decode_snapshot(CFDataGetBytePtr((CFDataRef)property), XE_TGL_SNAPSHOT_BYTES, &preflight)) {
            print_device(&preflight, bar_length(service, CFSTR(XE_TGL_BAR0_PROPERTY)),
                         bar_length(service, CFSTR(XE_TGL_BAR2_PROPERTY)));
        } else {
            fputs("{\"status\":\"invalid_provider_snapshot\"}", stdout);
        }
        if (property) {
            CFRelease(property);
        }
        IOObjectRelease(service);
    }

    bool complete = IOIteratorIsValid(services);
    IOObjectRelease(services);
    return !complete ? "enumeration_failed" : found ? "collected" : "not_attached";
}
#endif

int xe_run_pci_preflight(const char *path)
{
#ifdef __APPLE__
    const char *live_source = "macos_iokit";
#else
    const char *live_source = "linux_sysfs";
#endif
    printf("{\"schema_version\":1,\"report_type\":\"tiger_lake_pci_preflight\","
           "\"source\":\"%s\",\"devices\":[", path ? "config_file" : live_source);
    const char *status = "collected";
    int result = 0;
    if (path) {
        XeTglPreflight preflight;
        if (read_config(AT_FDCWD, path, &preflight)) {
            print_device(&preflight, 0, 0);
        } else {
            status = "config_unavailable";
            result = 1;
        }
    } else {
#ifdef __linux__
        if (print_linux_devices() != 0) {
            status = "enumeration_failed";
            result = 1;
        }
#elif defined(__APPLE__)
        status = print_macos_devices();
        result = !strcmp(status, "enumeration_failed") ? 1 : 0;
#else
        status = "unsupported_platform";
        result = 2;
#endif
    }
    printf("],\"status\":\"%s\"}\n", status);
    return fflush(stdout) == EOF || ferror(stdout) ? 1 : result;
}
