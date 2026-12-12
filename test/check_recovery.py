"""Run with the ESP-IDF 6 Python environment active."""
import hashlib
import os
from pathlib import Path
import runpy
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(os.environ["IDF_PATH"]) / "components/partition_table"))
import gen_esp32part as partitions

root = Path(__file__).resolve().parents[1]
check = runpy.run_path(str(root / "scripts/check-recovery.py"))["check"]


def image(marker):
    data = bytearray(512)
    data[0], data[23], data[100] = 0xe9, 1, marker
    return bytes(data) + hashlib.sha256(data).digest()


class Readback(unittest.TestCase):
    def setUp(self):
        self.flash = bytearray(b"\xff" * 4194304)
        self.boot, self.selected, self.fallback = map(image, (0, 1, 2))
        table = partitions.PartitionTable.from_csv((root / "partitions.csv").read_text()).to_binary()
        for offset, data in ((0, self.boot), (0x8000, table), (0x20000, self.selected), (0x200000, self.fallback)):
            self.flash[offset:offset + len(data)] = data
        for offset, seq in ((0x15000, 3), (0x16000, 2)):
            crc = zlib.crc32(struct.pack("<I", seq), 0xffffffff)
            struct.pack_into("<I20xII", self.flash, offset, seq, 2, crc)

    def test_both_directions(self):
        check(self.flash, self.boot, self.selected, self.fallback)
        crc = zlib.crc32(struct.pack("<I", 4), 0xffffffff)
        struct.pack_into("<I20xII", self.flash, 0x16000, 4, 2, crc)
        check(self.flash, self.boot, self.fallback, self.selected)

    def test_damage(self):
        for offset in (8, 0x15018, 0x1601c, 0x20001, 0x200100):
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                flash = self.flash.copy()
                flash[offset] ^= 1
                check(flash, self.boot, self.selected, self.fallback)


if __name__ == "__main__":
    unittest.main()
