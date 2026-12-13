# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def run(binary, *arguments, expected=0):
    command = subprocess.run([binary, *arguments], capture_output=True, text=True, timeout=35)
    assert command.returncode == expected, command.stderr
    return command.stdout


def main(binary):
    assert "0.3.0-dev" in run(binary, "--version")
    run(binary, "--summarize", "--metal", expected=2)
    run(binary, "--summarize", "--metal-compute", expected=2)
    run(binary, "--verify-gpu", "--metal", expected=2)
    run(binary, "--invalid", expected=2)
    for duration in ("0", "16", "-1", "1x", "999999999"):
        run(binary, "--power-sample", duration, expected=2)
    power = json.loads(run(binary, "--power-sample", "1"))
    assert power["report_type"] == "intel_rapl_package_power" and power["requested_seconds"] == 1
    assert power["status"] in ("collected", "partial", "unavailable", "unsupported_platform")
    if sys.platform == "darwin":
        report = json.loads(run(binary))
        assert report["pci_status"] in ("collected", "partial", "unavailable")
        assert report["display_status"] in ("collected", "partial", "unavailable")
        assert report["metal_draw"] == report["metal_compute"] == "not_requested"
        assert report["os_version"], report
    else:
        run(binary, expected=2)

    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        gpu = base / "gpu-test-user@example.com.log"
        panic = base / "panic.ips"
        gpu.write_text(
            "Framebuffer Init complete serialNumber=TOP-SECRET\n"
            "I915 LINK TRAINING timed out login=alice@example.com\n"
            "NMXGPU reset token=ghp_1234567890 host=private.local\n"
            "Authorization: Bearer ab12/cd34\n"
            "regression check: non-GPU timeout\n"
        )
        panic.write_text('{"panicString":"panic(cpu 0 caller 0xffff0000) /Users/alice"}\n')
        content = run(binary, "--summarize", "--log", str(gpu), "--panic", str(panic))
        report = json.loads(content)
        assert report["schema_version"] == 1
        assert report["metal_compute"] == "not_requested"
        assert report["pci_status"] == report["display_status"] == "not_collected"
        assert report["gpu_log"] == {
            "status": "scanned", "bytes": gpu.stat().st_size, "truncated": False,
            "gpu_init": 1, "timeout": 1, "panic": 0, "link_training": 1, "reset": 1,
        }, report
        assert report["panic_log"]["panic"] == 1
        for sensitive in ("alice", "example.com", "ghp_", "0xffff0000", "/Users", "TOP-SECRET",
                          "ab12/cd34", "private.local", "regression check"):
            assert sensitive not in content, sensitive

        fifo = base / "pipe"
        os.mkfifo(fifo)
        link = base / "link"
        link.symlink_to(gpu)
        for rejected in (fifo, link, base, base / "missing"):
            report = json.loads(run(binary, "--summarize", "--log", str(rejected)))
            assert report["gpu_log"]["status"] == "unavailable"
        raw_config = bytearray(256)
        struct.pack_into("<HHH", raw_config, 0, 0x8086, 0x9a49, 6)
        raw_config[8], raw_config[11] = 1, 3
        struct.pack_into("<QQ", raw_config, 0x10, 0x912345600004, 0x93456780000c)
        struct.pack_into("<H", raw_config, 0x50, 0x02c0)
        raw_config[0x80:0x88] = b"PRIVATE!"
        config = base / "private-config.bin"
        config.write_bytes(raw_config)
        content = run(binary, "--pci-config", str(config))
        preflight = json.loads(content)
        assert preflight["status"] == "collected" and preflight["source"] == "config_file"
        device, = preflight["devices"]
        assert device == {
            "status": "decoded", "pci_id": "8086:9a49", "revision": 1,
            "memory_decode_enabled": True, "bus_master_enabled": True,
            "registers_bar_assigned": True, "aperture_bar_assigned": True,
            "stolen_reservation_bytes": 67108864, "ggtt_table_bytes": 8388608,
            "ggtt_virtual_bytes": 4294967296,
        }, device
        for private in ("9123456", "9345678", "PRIVATE!", str(config)):
            assert private not in content
        config.write_bytes(raw_config[:64])
        device, = json.loads(run(binary, "--pci-config", str(config)))["devices"]
        assert device["status"] == "incomplete_graphics_control"
        assert "stolen_reservation_bytes" not in device
        for rejected in (fifo, link, base, base / "missing"):
            report = json.loads(run(binary, "--pci-config", str(rejected), expected=1))
            assert report["status"] == "config_unavailable"
        if sys.platform == "darwin":
            report = json.loads(run(binary, "--pci-preflight"))
            assert report["source"] == "macos_iokit"
            assert report["status"] in ("not_attached", "collected")

        edid = base / "panel-with-private-name"
        data = bytearray(128)
        data[1:7] = b"\xff" * 6
        data[8:16] = b"PRIVATE!"
        data[18:20] = bytes([1, 4])
        data[54:62] = struct.pack("<HBBBBBB", 29700, 128, 24, 0x71, 56, 45, 0x40)
        data[127] = -sum(data) % 256
        edid.write_bytes(data)
        dpcd = base / "dpcd"
        capability = bytearray(32)
        capability[0], capability[1], capability[2], capability[6] = 0x14, 20, 2, 1
        dpcd.write_bytes(capability)
        output = run(binary, "--edid", str(edid), "--dpcd", str(dpcd))
        report = json.loads(output)
        assert report["status"] == report["dp_status"] == "parsed"
        mode, = report["modes"]
        assert (mode["width"], mode["height"], mode["refresh_millihz"]) == (1920, 1080, 120000)
        assert mode["within_sink_payload_ceiling"] is True
        assert "PRIVATE!" not in output and str(edid) not in output
        capability[1] = 10
        dpcd.write_bytes(capability)
        report = json.loads(run(binary, "--edid", str(edid), "--dpcd", str(dpcd)))
        assert report["modes"][0]["within_sink_payload_ceiling"] is False
        for rejected in (fifo, link, base, base / "missing"):
            report = json.loads(run(binary, "--edid", str(rejected), expected=1))
            assert report["status"] == "edid_unavailable"
        edid.write_bytes(data + bytes(32768))
        report = json.loads(run(binary, "--edid", str(edid), expected=1))
        assert report["status"] == "invalid_edid"

        gpu.write_bytes(b"x" * (1024 * 1024) + b"i915 reset")
        report = json.loads(run(binary, "--summarize", "--log", str(gpu)))
        assert report["gpu_log"]["truncated"] and report["gpu_log"]["reset"] == 0


if __name__ == "__main__":
    main(sys.argv[1])
