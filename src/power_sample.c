// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "power_sample.h"

#include <inttypes.h>
#include <stdio.h>

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#endif

bool xe_rapl_average_mw(uint64_t initial_uj, uint64_t final_uj, uint64_t range_uj,
                        uint64_t elapsed_ns, uint64_t *power_mw)
{
    if (!range_uj || initial_uj > range_uj || final_uj > range_uj || !elapsed_ns || !power_mw) {
        return false;
    }
    uint64_t delta = final_uj >= initial_uj ? final_uj - initial_uj : range_uj - initial_uj + final_uj;
    if (delta > UINT64_MAX / 1000000) {
        return false;
    }
    *power_mw = delta * 1000000 / elapsed_ns;
    return true;
}

#ifdef __linux__
enum { MAX_PACKAGES = 16 };

typedef struct {
    int energy_fd;
    uint64_t range_uj, initial_uj, initial_ns;
} XeRaplPackage;

static bool indexed_name(const char *name, const char *prefix)
{
    const size_t length = strlen(prefix);
    if (strncmp(name, prefix, length) || name[length] < '0' || name[length] > '9') {
        return false;
    }
    const char *digit = name + length;
    while (*digit >= '0' && *digit <= '9') {
        digit++;
    }
    return *digit == '\0' || (*digit == '\n' && !digit[1]);
}

static int open_meter(int directory, const char *name)
{
    return openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
}

static bool read_counter(int fd, uint64_t *value)
{
    char digits[32];
    ssize_t count = pread(fd, digits, sizeof(digits), 0);
    if (count <= 0 || count == (ssize_t)sizeof(digits)) {
        return false;
    }
    size_t end = (size_t)count;
    if (digits[end - 1] == '\n') {
        end--;
    }
    if (end == 0) {
        return false;
    }

    uint64_t number = 0;
    for (size_t i = 0; i < end; i++) {
        if (digits[i] < '0' || digits[i] > '9') {
            return false;
        }
        unsigned digit = (unsigned)(digits[i] - '0');
        if (number > (UINT64_MAX - digit) / 10) {
            return false;
        }
        number = number * 10 + digit;
    }
    *value = number;
    return true;
}

static bool monotonic_ns(uint64_t *value)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        return false;
    }
    *value = (uint64_t)time.tv_sec * 1000000000 + (uint64_t)time.tv_nsec;
    return true;
}

static bool capture_package(int directory, XeRaplPackage *package)
{
    int name_fd = open_meter(directory, "name");
    if (name_fd < 0) {
        return false;
    }
    char name[32] = {0};
    ssize_t count = read(name_fd, name, sizeof(name) - 1);
    close(name_fd);
    if (count <= 0 || !indexed_name(name, "package-")) {
        return false;
    }

    int range_fd = open_meter(directory, "max_energy_range_uj");
    if (range_fd < 0) {
        return false;
    }
    bool has_range = read_counter(range_fd, &package->range_uj);
    close(range_fd);
    if (!has_range || !package->range_uj) {
        return false;
    }

    int energy_fd = open_meter(directory, "energy_uj");
    if (energy_fd < 0) {
        return false;
    }
    if (!read_counter(energy_fd, &package->initial_uj) || !monotonic_ns(&package->initial_ns)) {
        close(energy_fd);
        return false;
    }
    package->energy_fd = energy_fd;
    return true;
}

static size_t open_packages(XeRaplPackage packages[MAX_PACKAGES], bool *partial)
{
    DIR *meters = opendir("/sys/class/powercap");
    if (!meters) {
        return 0;
    }
    size_t count = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(meters);
        if (!entry) {
            *partial |= errno != 0;
            break;
        }
        if (!indexed_name(entry->d_name, "intel-rapl:")) {
            continue;
        }
        if (count == MAX_PACKAGES) {
            *partial = true;
            break;
        }
        int directory = openat(dirfd(meters), entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (directory < 0) {
            *partial = true;
            continue;
        }
        if (capture_package(directory, &packages[count])) {
            count++;
        } else {
            *partial = true;
        }
        close(directory);
    }
    closedir(meters);
    return count;
}

static const char *sample_packages(unsigned seconds)
{
    bool partial = false;
    XeRaplPackage packages[MAX_PACKAGES];
    size_t count = open_packages(packages, &partial);
    if (!count) {
        return "unavailable";
    }

    struct timespec delay = {.tv_sec = (time_t)seconds};
    int status;
    do {
        status = nanosleep(&delay, &delay);
    } while (status < 0 && errno == EINTR);

    size_t written = 0;
    for (size_t i = 0; i < count; i++) {
        XeRaplPackage *package = &packages[i];
        uint64_t final_uj, final_ns, average;
        bool measured = status == 0 && read_counter(package->energy_fd, &final_uj) &&
                        monotonic_ns(&final_ns) && final_ns > package->initial_ns &&
                        xe_rapl_average_mw(package->initial_uj, final_uj, package->range_uj,
                                           final_ns - package->initial_ns, &average);
        close(package->energy_fd);
        if (!measured) {
            partial = true;
            continue;
        }
        printf("%s{\"sample_us\":%" PRIu64 ",\"average_milliwatts\":%" PRIu64 "}",
               written++ ? "," : "", (final_ns - package->initial_ns) / 1000, average);
    }
    return written ? (partial ? "partial" : "collected") : "unavailable";
}
#endif

int xe_run_power_sample(unsigned seconds)
{
    printf("{\"schema_version\":1,\"report_type\":\"intel_rapl_package_power\","
           "\"requested_seconds\":%u,\"packages\":[", seconds);
#ifdef __linux__
    const char *status = sample_packages(seconds);
#else
    const char *status = "unsupported_platform";
#endif
    printf("],\"status\":\"%s\"}\n", status);
    return fflush(stdout) == EOF || ferror(stdout) ? 1 : 0;
}
