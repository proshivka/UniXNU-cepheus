"""Offline checks for the cepheus APFS packer. No firmware or phone needed."""
import os
from pathlib import Path
import runpy
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
API = runpy.run_path(str(HERE / "pack-apfs.py"))


class ApfsTests(unittest.TestCase):
    def setUp(self) -> None:
        self.records = [n.to_bytes(20, "big") + bytes((2, 0)) for n in range(275)]
        self.header = struct.pack("<I16sI", 1, bytes(range(16)), len(self.records))

    def test_module_widening(self) -> None:
        data, hashes = API["bundle"](self.header + b"".join(self.records))
        self.assertEqual(struct.unpack_from("<III16sI", data), (1, 8, 2, bytes(range(16)), 275))
        self.assertEqual(hashes, {entry[:20] for entry in self.records})
        self.assertEqual(data[32:], b"".join(entry + bytes(2) for entry in self.records))

    def test_invalid_module(self) -> None:
        for entries in (self.records[:-1], list(reversed(self.records)),
                        [self.records[1]] + self.records[1:],
                        [bytes(22)] + self.records[1:]):
            with self.assertRaises(ValueError):
                API["bundle"](self.header + b"".join(entries))

    def test_adt(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "tree"
            command = [sys.executable, str(HERE / "make-cepheus-adt.py"),
                       "--dram-size", "0x180000000", "--output", str(dest)]
            subprocess.run(command, check=True)
            self.assertIn(b"rd=ufsroot0\0", dest.read_bytes())
            subprocess.run(command + ["--root-device", "md0", "--data-ramdisk",
                                     "--trust-cache", "--ipad-identity"], check=True)
            data = dest.read_bytes()
            self.assertIn(b"rd=md0\0", data)
            self.assertNotIn(b"ufsroot0", data)
            for name in (b"RAMDisk", b"TrustCache"):
                self.assertEqual(data.count(name.ljust(32, b"\0") + struct.pack("<I", 16) + bytes(16)), 1)

    @unittest.skipUnless(os.getenv("CHECK_FAT"), "needs macOS fsck_msdos and mtools")
    def test_fat_sector_size(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp) / "EFI"
            folder = tree / "UniXNU/Payloads"
            folder.mkdir(parents=True)
            (folder / "kernel.macho.trustcache").write_bytes(bytes(range(256)))
            image = Path(tmp) / "fat.img"
            API["format_image"](tree, image)
            with image.open("rb") as stream:
                sector = stream.read(4096)
            self.assertEqual(struct.unpack_from("<H", sector, 11)[0], 4096)
            self.assertEqual(sector[82:90], b"FAT32   ")
            self.assertEqual(image.stat().st_size, 384 << 20)


if __name__ == "__main__":
    unittest.main()
