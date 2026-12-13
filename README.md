# XeBridge Testing — baseline preview

**Research diagnostics only. This is not a working Iris Xe graphics driver.** The initial round asks for voluntary hardware inventory reports from existing installations. No kext, EFI, installer, binary, third-party graphics driver, or firmware is included. No sudo, network upload, driver replacement or system security changes are needed.

## Target hardware

Intel Tiger Lake Iris Xe, PCI ID 8086:9A49, especially Surface Pro 8 and Surface Pro 7+. Other laptops with that physical PCI ID are welcome. Target macOS: Sequoia 15 and Tahoe 26 on x86_64. An existing Linux installation on the same hardware can provide a useful independent PCI baseline; do not install another OS just for this test.

## Build and run

Review the source first. Use existing compiler tools (macOS Command Line Tools or a Linux C compiler and make). Python 3 is needed only for the CLI tests.

```sh
make
make test
```

On an existing Intel macOS installation, in a local graphical session:

```sh
umask 077
./build/xebridge-diag > baseline.json
```

Or on existing Linux:

```sh
umask 077
./build/xebridge-diag --pci-preflight > pci.json
```

Review the JSON before sharing. The tool does not transmit anything. Do not share raw logs, EFI, config.plist, hardware serial numbers, UUIDs, account information or addresses. If a command fails or needs privilege, stop and report the error without escalating. The first round excludes optional Metal workloads and kext tests. No reboot is required.

## Report a result

Use the Hardware baseline issue template. Include the PC model, CPU, physical PCI ID, OS version/build, existing graphics stack and OpenCore version if applicable. Share only reviewed JSON and fields you consent to make public. A missing or partial result is useful too. No live hardware has yet validated XeBridge's native GPU execution.

## Provenance and status

This is a source-only subset of XeBridge 0.3.0-dev, source revision 2bcd284d406fd4c91aeac02b090f98f02f024d10. Most implementation and tests were generated with OpenAI Codex / ChatGPT, not independently audited by a graphics-driver expert. The isolated kit's C source and Makefile were rebuilt and tested on Linux x86_64 with GCC 14.2.0: five C unit test executables and the CLI test script passed on 2026-12-13. The exact subset has not been rebuilt on macOS in this environment; the parent project reports successful macOS SDK builds. There has been no target-hardware validation. Any graphics acceleration or 120 Hz claim is outside this test. No Apple, Intel or Microsoft affiliation is implied.

License: PolyForm Noncommercial 1.0.0; source available for permitted noncommercial use, not an OSI open-source license. See LICENSE and THIRD_PARTY_NOTICES.md. Please report security issues without posting sensitive information.

[日本語](README.ja.md) · [Volunteer recruitment information](RECRUITMENT.md)
