# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
CC ?= cc
PYTHON ?= python3
CFLAGS ?= -O2
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Isrc -Idriver
WARN := -Wall -Wextra -Werror
HOST_OS := $(shell uname -s)
TARGET_ARCH ?= x86_64
BUILD := build
SOURCES := src/main.c src/linux_drm.c driver/edp_aux.c src/power_sample.c src/display_diagnostics.c driver/display_caps.c src/report.c src/pci_diagnostics.c driver/tgl_preflight.c driver/tgl_snapshot.c
HEADERS := $(wildcard src/*.h driver/*.h)

ifeq ($(HOST_OS),Darwin)
CPPFLAGS += -D_DARWIN_C_SOURCE
ARCH := -arch $(TARGET_ARCH) -mmacosx-version-min=15.0
MAC_OBJECT := $(BUILD)/macos.o
FRAMEWORKS := -framework CoreGraphics -framework Metal -framework IOSurface -framework Foundation -framework IOKit
endif

.PHONY: all test clean
all: $(BUILD)/xebridge-diag

$(BUILD):
	mkdir -p "$@"

$(BUILD)/macos.o: src/macos.m $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) -fobjc-arc -fblocks -c $< -o "$@"

$(BUILD)/xebridge-diag: $(SOURCES) $(HEADERS) $(MAC_OBJECT) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) $(SOURCES) $(MAC_OBJECT) $(LDFLAGS) $(FRAMEWORKS) -o "$@"

$(BUILD)/test-report: tests/test_report.c src/report.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) tests/test_report.c src/report.c $(LDFLAGS) -o "$@"

$(BUILD)/test-power-sample: tests/test_power_sample.c src/power_sample.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) tests/test_power_sample.c src/power_sample.c $(LDFLAGS) -o "$@"

$(BUILD)/test-display-caps: tests/test_display_caps.c driver/display_caps.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) tests/test_display_caps.c driver/display_caps.c $(LDFLAGS) -o "$@"

$(BUILD)/test-tgl-preflight: tests/test_tgl_preflight.c driver/tgl_preflight.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) tests/test_tgl_preflight.c driver/tgl_preflight.c $(LDFLAGS) -o "$@"

$(BUILD)/test-tgl-snapshot: tests/test_tgl_snapshot.c driver/tgl_snapshot.c driver/tgl_preflight.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(ARCH) tests/test_tgl_snapshot.c driver/tgl_snapshot.c driver/tgl_preflight.c $(LDFLAGS) -o "$@"

test: all $(BUILD)/test-report $(BUILD)/test-power-sample $(BUILD)/test-display-caps $(BUILD)/test-tgl-preflight $(BUILD)/test-tgl-snapshot
	./$(BUILD)/test-report
	./$(BUILD)/test-power-sample
	./$(BUILD)/test-display-caps
	./$(BUILD)/test-tgl-preflight
	./$(BUILD)/test-tgl-snapshot
	$(PYTHON) tests/test_cli.py $(BUILD)/xebridge-diag

clean:
	rm -f $(BUILD)/xebridge-diag $(BUILD)/macos.o $(BUILD)/test-report $(BUILD)/test-power-sample $(BUILD)/test-display-caps $(BUILD)/test-tgl-preflight $(BUILD)/test-tgl-snapshot
