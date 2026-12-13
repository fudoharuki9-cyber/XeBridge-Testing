// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "report.h"
#include "display_diagnostics.h"
#include "power_sample.h"
#include "pci_diagnostics.h"
#include "linux_drm.h"

#include <signal.h>
#include <string.h>
#include <unistd.h>

static void usage(FILE *out)
{
    fputs("Usage: xebridge-diag [--log FILE] [--panic FILE] [--metal] [--metal-compute]\n"
          "       xebridge-diag --summarize [--log FILE] [--panic FILE]\n"
          "       xebridge-diag --pci-config FILE | --pci-preflight\n"
          "       xebridge-diag --linux-drm | --drm-snapshot PCI_DIRECTORY\n"
          "       xebridge-diag --edid FILE [--dpcd FILE]\n"
          "       xebridge-diag --power-sample SECONDS (Linux, 1–15)\n"
          "       xebridge-diag --graphics-path (macOS, no command buffers)\n"
          "       xebridge-diag --verify-gpu (macOS, opt-in Metal draw and compute)\n"
          "       xebridge-diag --help | --version\n"
          "Report is written to stdout. Log content and paths are omitted. No network access.\n"
          "--pci-preflight reads Linux sysfs or an already attached macOS XeBridge provider.\n"
          "--metal and --metal-compute run opt-in workloads on the matching PCI device (macOS only).\n", out);
}

static void deadline_expired(int signal_number)
{
    (void)signal_number;
    static const char message[] = "Diagnostic collection exceeded 30 seconds.\n";
    (void)write(STDERR_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

int main(int argc, char **argv)
{
    const char *gpu_log = NULL, *panic_log = NULL;
    bool summarize = false, metal = false, compute = false;
    if (argc == 2 && !strcmp(argv[1], "--help")) {
        usage(stdout);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts("XeBridge diagnostics " XE_VERSION);
        return 0;
    }

    struct sigaction timeout = {.sa_handler = deadline_expired};
    if (sigemptyset(&timeout.sa_mask) || sigaction(SIGALRM, &timeout, NULL)) {
        fputs("Could not set the diagnostic deadline.\n", stderr);
        return 1;
    }
    alarm(30);
    if (argc == 2 && !strcmp(argv[1], "--linux-drm")) {
        return xe_linux_drm(NULL);
    }
    if (argc == 3 && !strcmp(argv[1], "--drm-snapshot")) {
        return xe_linux_drm(argv[2]);
    }
#ifdef __APPLE__
    if (argc == 2 && !strcmp(argv[1], "--graphics-path")) {
        return xe_graphics_path();
    }
#endif

    if (argc == 2 && !strcmp(argv[1], "--pci-preflight")) {
        return xe_run_pci_preflight(NULL);
    }
    if (argc == 3 && !strcmp(argv[1], "--pci-config")) {
        return xe_run_pci_preflight(argv[2]);
    }

    if (argc == 3 && !strcmp(argv[1], "--edid")) {
        return xe_run_display_report(argv[2], NULL);
    }
    if (argc == 5 && !strcmp(argv[1], "--edid") && !strcmp(argv[3], "--dpcd")) {
        return xe_run_display_report(argv[2], argv[4]);
    }

    if (argc == 3 && !strcmp(argv[1], "--power-sample")) {
        unsigned seconds = 0;
        const char *digit = argv[2];
        for (; *digit >= '0' && *digit <= '9' && seconds <= 15; digit++) {
            seconds = seconds * 10 + (unsigned)(*digit - '0');
        }
        if (*digit || !seconds || seconds > 15) {
            usage(stderr);
            return 2;
        }
        return xe_run_power_sample(seconds);
    }

    bool verify = argc == 2 && !strcmp(argv[1], "--verify-gpu");
    if (verify) {
        metal = compute = true;
    }
    for (int i = 1; !verify && i < argc; i++) {
        if (!strcmp(argv[i], "--log") && i + 1 < argc && !gpu_log) {
            gpu_log = argv[++i];
        } else if (!strcmp(argv[i], "--panic") && i + 1 < argc && !panic_log) {
            panic_log = argv[++i];
        } else if (!strcmp(argv[i], "--summarize") && !summarize) {
            summarize = true;
        } else if (!strcmp(argv[i], "--metal") && !metal) {
            metal = true;
        } else if (!strcmp(argv[i], "--metal-compute") && !compute) {
            compute = true;
        } else {
            usage(stderr);
            return 2;
        }
    }
    if (summarize && (metal || compute)) {
        usage(stderr);
        return 2;
    }

#ifndef __APPLE__
    if (!summarize) {
        fputs("Live device collection requires macOS. Use --pci-preflight on Linux or --summarize for local log files.\n", stderr);
        return 2;
    }
#endif
    XeReport report = {
        .pci_status = "not_collected", .display_status = "not_collected",
        .metal_status = "not_requested", .metal_compute_status = "not_requested",
        .log.status = "not_provided", .panic.status = "not_provided"
    };
#ifdef __APPLE__
    if (!summarize) {
        xe_collect_mac(&report, metal, compute);
    }
#endif
    if (gpu_log) {
        report.log = xe_scan_log(gpu_log);
    }
    if (panic_log) {
        report.panic = xe_scan_log(panic_log);
    }
    xe_write_report(stdout, &report);
    if (fflush(stdout) == EOF || ferror(stdout)) {
        return 1;
    }
    if (verify && (strcmp(report.metal_status, "pixels_verified") ||
                   strcmp(report.metal_compute_status, "values_verified"))) {
        return 3;
    }
    return 0;
}
