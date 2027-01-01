"""Run with python -m unittest discover -s scripts -p test_pack_console.py."""
from pathlib import Path
import runpy
import struct
import unittest

from uefi_firmware import efi_compressor

api = runpy.run_path(str(Path(__file__).with_name("pack-console.py")))


class ConsoleImageTests(unittest.TestCase):
    def setUp(self) -> None:
        self.template = bytearray(6144)
        struct.pack_into("<8s9I", self.template, 0, b"ANDROID!", 4, 0, 5, 0, 0, 0, 0, 2048, 1)
        self.template[2048:2052] = b"UEFI"
        self.template[4096:4101] = b"dummy"
        self.template[576:596] = api["digest"](b"UEFI", b"dummy")

    def test_round_trip(self) -> None:
        raw = bytes(range(256)) * 4096 + bytes(1048576)
        payload = api["pack"](raw)
        result = api["repack"](self.template, payload)
        self.assertEqual(len(result) % 2048, 0)
        self.assertEqual(result[2048:4096], self.template[2048:4096])
        size, = struct.unpack_from("<I", result, 16)
        self.assertEqual(size % 512, 0)
        disk = result[4096:4096+size]
        self.assertEqual(struct.unpack_from("<8sQII", disk), (b"UNXNFAT1", len(raw), 1048576, 2))
        restored = bytearray()
        for index in range(2):
            start, length = struct.unpack_from("<II", disk, 24 + index*8)
            restored.extend(efi_compressor.EfiDecompress(disk[start:start+length], length))
        self.assertEqual(restored, raw)

    def test_corrupt_firmware(self) -> None:
        self.template[2048] ^= 1
        with self.assertRaises(ValueError):
            api["repack"](self.template, bytes(512))

    def test_oversize(self) -> None:
        with self.assertRaises(ValueError):
            api["repack"](self.template, bytes(25 << 20))

    def test_gpt_rejects_regular_kernel(self) -> None:
        from tempfile import TemporaryDirectory
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            kernel = root / "mach"
            kernel.write_bytes(b"nabu-ufs-register-probe")
            with self.assertRaisesRegex(ValueError, "GPT kernel"):
                api["payload"](root, kernel, root / "unused.adt", gpt=True)

    def test_mount_rejects_gpt_kernel(self) -> None:
        from tempfile import TemporaryDirectory
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            kernel = root / "mach"
            kernel.write_bytes(b"cepheus-ufs-gpt GPT OK BOTH CRC PASS")
            with self.assertRaisesRegex(ValueError, "UFS mount kernel"):
                api["payload"](root, kernel, root / "unused.adt", ufs_ro=True)

    def test_v3_requires_original_trust_cache(self) -> None:
        from tempfile import TemporaryDirectory
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            kernel = root / "mach"
            kernel.write_bytes(b"cepheus-ufs-ro CEPHEUS UFS RO V3 UFS APFS RO ROOT OK "
                               b"UFS RO PID1 EXEC LAUNCHD MAIN CONFIRMED")
            with self.assertRaisesRegex(ValueError, "requires the original"):
                api["payload"](root / "missing", kernel, root / "unused", ufs_ro=True)
            cache = root / "cache"
            cache.write_bytes(bytes(6097))
            with self.assertRaisesRegex(ValueError, "differs from"):
                api["payload"](root / "invalid", kernel, root / "unused", ufs_ro=True,
                               trust_cache=cache)
