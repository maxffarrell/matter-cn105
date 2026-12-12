"""Offline readback check for unencrypted 4 MiB ESP32-C3 controllers."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import sys
import zlib


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check(flash, bootloader, active, fallback):
    sys.path.insert(0, str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
    import gen_esp32part as partitions

    require(len(flash) == 4 * 1024 * 1024, "Expected a full 4 MiB flash read")
    require(bootloader[:1] == b"\xe9" and len(bootloader) <= 0x8000 and flash.startswith(bootloader),
            "Installed bootloader differs from the trusted rollback-enabled build")
    partitions.offset_part_table = 0x8000
    table = partitions.PartitionTable.from_binary(flash[0x8000:0x9000])
    table.verify()
    require(all(p.offset + p.size <= len(flash) for p in table), "Partition outside flash")
    apps = sorted((p for p in table if p.type == 0), key=lambda p: p.subtype)
    require([p.subtype for p in apps] == [16, 17], "Expected exactly ota_0 and ota_1")
    metadata = next(table.find_by_type("data", "ota"), None)
    require(metadata and metadata.size == 8192, "Expected two OTA metadata sectors")
    rows = []
    for offset in (metadata.offset, metadata.offset + 4096):
        seq, state, crc = struct.unpack_from("<I20xII", flash, offset)
        require(0 < seq < 0xffffffff and crc == zlib.crc32(flash[offset:offset + 4], 0xffffffff),
                "Invalid OTA sequence or CRC")
        require(state == 2, "Both images must be confirmed VALID")
        rows.append((seq, (seq - 1) % 2))
    rows.sort(reverse=True)
    require(rows[0][1] != rows[1][1], "Both records select the same slot")
    for role, (_, index), expected in zip(("selected", "fallback"), rows, (active, fallback)):
        slot = apps[index]
        require(len(expected) >= 256 and expected[0] == 0xe9 and expected[23] == 1 and
                hashlib.sha256(expected[:-32]).digest() == expected[-32:], f"Invalid {role} reference image")
        require(len(expected) <= slot.size and flash.startswith(expected, slot.offset),
                f"{role} slot differs from trusted reference")
        print(f"{role} ota_{index} at {slot.offset:#x}, {slot.size} bytes, SHA256 {hashlib.sha256(expected).hexdigest()}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for field in ("read1", "read2", "bootloader", "selected", "fallback"):
        cli.add_argument(field, type=Path)
    args = cli.parse_args()
    try:
        require(not args.read1.samefile(args.read2), "Supply two independent flash reads")
        data = args.read1.read_bytes()
        require(data == args.read2.read_bytes(), "Flash reads differ")
        check(data, args.bootloader.read_bytes(), args.selected.read_bytes(), args.fallback.read_bytes())
    except (ValueError, OSError, KeyError, ImportError) as error:
        sys.exit(f"Recovery check failed: {error}")
