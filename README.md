# XeBridge Testing — 0.5.0-dev baseline preview

**Research diagnostics only. This is not a working Iris Xe graphics driver.** The initial round asks for voluntary hardware inventory reports from existing installations. No kext, EFI, installer, binary, third-party graphics driver, or firmware is included. No sudo, network upload, driver replacement or system security changes are needed.

## Target hardware

Intel Tiger Lake Iris Xe, PCI ID 8086:9A49, especially Surface Pro 8 and Surface Pro 7+. Other laptops with that physical PCI ID are welcome. Target macOS: Sequoia 15 and Tahoe 26 on x86_64. An existing Linux installation on the same hardware can provide a useful independent PCI baseline; do not install another OS just for this test.

## What changed in 0.5

Linux volunteers can check the active driver, runtime power state and available DRM nodes. On macOS, the optional `--graphics-path` check inspects the existing graphics stack without submitting command buffers. Both checks are local.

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
./build/xebridge-diag --linux-drm > drm.json
```

Review the JSON before sharing. The tool does not transmit anything. Do not share raw logs, EFI, config.plist, hardware serial numbers, UUIDs, account information or addresses. If a command fails or needs privilege, stop and report the error without escalating. The first round excludes optional Metal workloads and kext tests. No reboot is required.

## Report a result

Use the Hardware baseline issue template. Include the PC model, CPU, physical PCI ID, OS version/build, existing graphics stack and OpenCore version if applicable. Share only reviewed JSON and fields you consent to make public. A missing or partial result is useful too. No live hardware has yet validated XeBridge's native GPU execution.

## Provenance and status

This is a source-only subset of XeBridge 0.5.0-dev, source revision 67ff576ceafd23669983be26e6abd9b35a32b854. Most implementation and tests were generated with OpenAI Codex / ChatGPT, not independently audited by a graphics-driver expert. On 2026-12-13, the isolated kit passed `make test` on an M2 Pro running macOS 26.7.3, using arm64 and x86_64 under Rosetta. In a QEMU x86_64 Linux guest, all five C tests passed. The CLI reported 0.5.0-dev and read PCI and DRM metadata for a simulated 8086:9a49 device. Real Tiger Lake hardware remains unverified. Any graphics acceleration or 120 Hz claim is outside this test. No Apple, Intel or Microsoft affiliation is implied.

License: PolyForm Noncommercial 1.0.0; source available for permitted noncommercial use, not an OSI open-source license. See LICENSE and THIRD_PARTY_NOTICES.md. Please report security issues without posting sensitive information.

[日本語](README.ja.md) · [Volunteer recruitment information](RECRUITMENT.md)
