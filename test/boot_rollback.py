"""Boot the C3 recovery build on disposable flash in Espressif esp-emu 1.4.0."""

import argparse
import socket
import struct
import subprocess
import time
import zlib
from pathlib import Path
from tempfile import TemporaryDirectory

NEW, PENDING, VALID, ABORTED = 0, 1, 2, 4
SECTOR = 4096


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def flash_image(build, damaged):
    for config in ("bootloader/config/sdkconfig.h", "config/sdkconfig.h"):
        require("#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1" in (build / config).read_text().splitlines(),
                f"Missing rollback in {config}")
    table = (build / "partition_table/partition-table.bin").read_bytes()
    parts = {}
    for magic, _, _, offset, size, label, _ in struct.iter_unpack("<HBBII16sI", table):
        if magic != 0x50AA:
            break
        parts[label.rstrip(b"\0").decode()] = (offset, size)
    flash = bytearray(b"\xff" * (4 << 20))
    boot = (build / "bootloader/bootloader.bin").read_bytes()
    app = (build / "matter_cn105.bin").read_bytes()
    require(len(boot) <= 0x8000 and len(table) <= SECTOR, "Unexpected boot layout")
    flash[:len(boot)] = boot
    flash[0x8000:0x8000 + len(table)] = table
    data, length = parts["otadata"]
    require(length == 2 * SECTOR, "Expected two otadata sectors")
    # Use identical binaries to avoid a dependency on historical release assets.
    # Sequence 3 selects ota_0 for trial. Sequence 2 selects ota_1 for recovery.
    for i, (seq, state) in enumerate(((3, NEW), (2, VALID))):
        offset, capacity = parts[f"ota_{i}"]
        require(len(app) <= capacity and offset + capacity <= len(flash), "App does not fit")
        flash[offset:offset + len(app)] = app
        crc = zlib.crc32(struct.pack("<I", seq), 0xffffffff)
        struct.pack_into("<I20xII", flash, data + i * SECTOR, seq, state, crc)
    if damaged:
        flash[parts["ota_1"][0]] ^= 1
    return flash, data, parts["ota_0"][0], parts["ota_1"][0]


def run(build, emulator, mode):
    flash, data, trial, previous = flash_image(build, mode == "damaged")
    with TemporaryDirectory() as directory, socket.socket() as sock:
        root = Path(directory)
        (root / "flash.bin").write_bytes(flash)
        sock.bind(("127.0.0.1", 0))
        address = sock.getsockname()
        sock.close()
        log = root / "boot.log"
        args = [emulator, "--chip", "esp32c3", "--firmware", "flash.bin", "--elf",
                str(build / "matter_cn105.elf"), "--control-tcp", f"127.0.0.1:{address[1]}",
                "--net", "user", "--timeout", "420"]
        with log.open("wb") as output:
            process = subprocess.Popen(args, cwd=root, stdout=output, stderr=subprocess.STDOUT)

        def control(command):
            with socket.create_connection(address, timeout=5) as client:
                client.sendall((command + "\n").encode())
                reply = client.recv(256)
                require(reply.strip() == b"ok", f"Control command failed: {command} {reply!r}")

        def wait(message, seconds=45):
            deadline = time.monotonic() + seconds
            while time.monotonic() < deadline:
                if message in log.read_bytes():
                    return
                require(process.poll() is None, f"Emulator stopped before {message!r}")
                time.sleep(0.25)
            raise RuntimeError(f"Timed out waiting for {message!r}")

        def check_slots(expected):
            control(f"read-region {data} {2 * SECTOR} slots.bin")
            blob = (root / "slots.bin").read_bytes()
            rows = []
            for i in (0, SECTOR):
                seq, state, crc = struct.unpack_from("<I20xII", blob, i)
                require(crc == zlib.crc32(blob[i:i + 4], 0xffffffff), "Invalid otadata CRC")
                rows.append((seq, state))
            require(rows == [(3, expected), (2, VALID)], f"Unexpected otadata {rows}")

        try:
            wait(f"Loaded app from partition at offset {trial:#x}".encode())
            if mode == "damaged":
                wait(b"No verified rollback slot")
                check_slots(PENDING)
                print("Damaged fallback detected. Trial remains unconfirmed.")
                return
            time.sleep(2)
            check_slots(PENDING)
            if mode == "timeout":
                wait(b"OTA health deadline expired", 365)
            else:
                control("reset")
            wait(f"Loaded app from partition at offset {previous:#x}".encode())
            check_slots(ABORTED)
            print(f"{mode}: booted {trial:#x} PENDING, then {previous:#x} VALID. Trial ABORTED.")
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--emulator", default="esp-emu")
    parser.add_argument("--timeout-test", action="store_true")
    args = parser.parse_args()
    for case in ["reset", "damaged"] + (["timeout"] if args.timeout_test else []):
        run(args.build.resolve(), args.emulator, case)
