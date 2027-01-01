"""Pack a cepheus Mu boot v1 image with a read-only UniXNU FAT initrd.

Requires mtools and uefi_firmware. Firmware must support UNXNFAT1.
"""
import argparse
import hashlib
import lzma
import re
import runpy
import uuid
import zlib
import zipfile
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from uefi_firmware import efi_compressor as efi

MIB = 1 << 20
CONFIG = """version = 1
[boot]
timeout = 3
fallback_timeout = 5
default = "console"
[kits]
autoload = false
[ui]
title = "Mi 9 XNU console"
console = "auto"
[[entry]]
id = "console"
title = "XNU RAM console"
type = "xnu"
path = "Payloads/kernel.macho"
initrd = "Payloads/ramdisk.img"
args = "-v serial=3 debug=0x14e -enable_kprintf_spam sheng-smp=0 rd=md0"
"""


def digest(kernel: bytes, ramdisk: bytes) -> bytes:
    h = hashlib.sha1()
    for data in (kernel, ramdisk, b"", b""):
        h.update(data)
        h.update(struct.pack("<I", len(data)))
    return h.digest()


def verify_firmware(image: bytes) -> None:
    """Check the compressed FV, since the stock boot header is identical."""
    size, = struct.unpack_from("<I", image, 8)
    decoder = zlib.decompressobj(31)
    fd = decoder.decompress(image[2048:2048+size], 4 * MIB)
    if not decoder.eof or b"Boot Initrd" not in fd:
        raise ValueError("Missing cepheus initrd reservation")
    guid = uuid.UUID("ee4e5898-3914-4259-9d6e-dc7bd79403cf").bytes_le
    for match in re.finditer(re.escape(guid), fd):
        offset = match.end()
        if fd[offset:offset+4] != bytes.fromhex("18000100"):
            continue
        decoder_lz = lzma.LZMADecompressor(memlimit=64 * MIB)
        volume = decoder_lz.decompress(fd[offset+4:], max_length=16 * MIB)
        markers = (b"UNXNFAT1", b"UniXNURamDiskDxe", b"DarwinBoot", b"UniXNUDxe")
        if decoder_lz.eof and all(marker in volume for marker in markers):
            return
    raise ValueError("Missing UniXNU compressed initrd support")


def repack(image: bytes, ramdisk: bytes) -> bytes:
    size, _, old, _, second, _, _, page, version = struct.unpack_from("<9I", image, 8)
    if (image[:8], page, version, second, old) != (b"ANDROID!", 2048, 1, 0, 5):
        raise ValueError("Expected unmodified cepheus UEFI v1 image")
    offset = page + size + (-size % page)
    kernel = image[page:page + size]
    if (len(image) != offset + page or image[offset:offset+5] != b"dummy"
            or image[576:596] != digest(kernel, b"dummy") or any(image[1632:1644])):
        raise ValueError("Unexpected boot sections or checksum")
    if not 0 < len(ramdisk) <= 24 * MIB:
        raise ValueError("Packed initrd exceeds the tested recovery footprint")
    result = bytearray(image[:offset])
    struct.pack_into("<I", result, 16, len(ramdisk))
    result[576:596] = digest(kernel, ramdisk)
    return bytes(result) + ramdisk + bytes(-len(ramdisk) % page)


def pack(fat: bytes) -> bytes:
    count = len(fat) // MIB
    result = bytearray(struct.pack("<8sQII", b"UNXNFAT1", len(fat), MIB, count))
    result.extend(bytes(count * 8))
    for index in range(count):
        raw = fat[index*MIB:(index+1)*MIB]
        data = efi.EfiCompress(raw, len(raw))
        if efi.EfiDecompress(data, len(data)) != raw:
            raise ValueError(f"EFI round trip failed for chunk {index}")
        struct.pack_into("<II", result, 24 + 8*index, len(result), len(data))
        result.extend(data)
        result.extend(bytes(-len(result) % 8))
    return bytes(result) + bytes(-len(result) % 512)


def system_cache(ipsw: Path) -> bytes:
    # Only unchanged 21H461 modules, in OS, SystemOS and AppOS order.
    modules = []
    with zipfile.ZipFile(ipsw) as archive:
        for member, digest in (
            ("76040", "da88460e6e513438d5307e5c526f76497a74754476a24da29f239f0c90120fc2"),
            ("76034", "d121ba89167e03aafd00fa687c30cd8ebc4ccafd10c1408adb2ba3de12403651"),
            ("75188", "9b38e7599a211cf892573e5157969e07b0830c629f8db2ca75102c421e5c6a29"),
        ):
            module = archive.read(f"Firmware/044-{member}-038.dmg.trustcache")[23:]
            if hashlib.sha256(module).hexdigest() != digest:
                raise ValueError(f"Unexpected original trust module {member}")
            modules.append(module)
    return struct.pack("<4I", 3, 16, 16+len(modules[0]), 16+len(modules[0])+len(modules[1])) + b"".join(modules)


def payload(work: Path, kernel: Path, adt: Path, *, gpt: bool = False, ufs_ro: bool = False,
            trust_cache: Path | None = None, system: Path | None = None,
            data_disk: Path | None = None) -> bytes:
    folder = work / "EFI/UniXNU/Payloads"
    folder.mkdir(parents=True)
    image = kernel.read_bytes()
    config = CONFIG
    if system is not None:
        if gpt or ufs_ro or trust_cache or not data_disk or any(m not in image for m in (
                b"CEPHEUS UFS RO V5", b"SYSTEM LAUNCHD EXEC", b"RAM DATA RW OK",
                b"cepheus-ufs-ro", b"LAUNCHD MAIN CONFIRMED")):
            raise ValueError("Expected V5 system kernel and RAM Data")
        disk = data_disk.read_bytes()
        if len(disk) != 128*MIB or disk[32:48] != struct.pack("<4sIQ", b"NXSB",4096,32768):
            raise ValueError("Expected 128 MiB APFS Data")
        (folder / "ramdisk.img").write_bytes(disk)
        (folder / "kernel.macho.trustcache").write_bytes(system_cache(system))
        config = config.replace("XNU RAM console", "Mi 9 System RO V5").replace(
            " rd=md0", " rd=md0 cepheus-ufs-ro=1")
    elif ufs_ro:
        if gpt or any(marker not in image for marker in
                      (b"cepheus-ufs-ro", b"CEPHEUS UFS RO V3", b"UFS APFS RO ROOT OK",
                       b"UFS RO PID1 EXEC", b"LAUNCHD MAIN CONFIRMED")):
            raise ValueError("Expected the read-only cepheus UFS mount kernel")
        if trust_cache is None:
            raise ValueError("V3 requires the original Update RestoreTrustCache.im4p")
        api = runpy.run_path(str(Path(__file__).with_name("pack-apfs.py")))
        cache, _ = api["bundle"](api["pinned"](trust_cache, api["TC_SHA384"])[23:])
        (folder / "kernel.macho.trustcache").write_bytes(cache)
        config = config.replace("XNU RAM console", "Mi 9 UFS RO PID1").replace(
            " rd=md0", " rd=md0 cepheus-ufs-ro=1")
    elif gpt:
        if b"GPT OK BOTH CRC PASS" not in image or b"cepheus-ufs-gpt" not in image:
            raise ValueError("Expected the read-only cepheus GPT kernel")
        config = config.replace("XNU RAM console", "Mi 9 GPT read only").replace(
            " rd=md0", " rd=md0 cepheus-ufs-gpt=1")
    (folder.parent / "unixnu.toml").write_text(config)
    (folder / "kernel.macho").write_bytes(image)
    original = adt.read_bytes()
    if original.count(b"rd=ufsroot0\0") != 1:
        raise ValueError("Expected stock cepheus ADT boot arguments")
    # Keep the ADT property length and alignment intact.
    fixed = work / "console.adt"
    fixed.write_bytes(original.replace(b"rd=ufsroot0\0", b"rd=md0".ljust(12, b"\0")))
    subprocess.run([sys.executable, str(Path(__file__).with_name("adt-add-ramdisk.py")),
                    str(fixed), str(folder / "kernel.macho.adt"),
                    *(["--trust-cache"] if ufs_ro or system else [])], check=True)
    fat = work / "fat.img"
    formats = [(fat, 224)] if system else [(fat, 96), (folder / "ramdisk.img", 4)]
    for target, size in formats:
        subprocess.run(["mformat", "-i", str(target), "-C", "-T", str(size*2048),
                        "-v", "CONSOLE", "::"], check=True)
    subprocess.run(["mcopy", "-i", str(fat), "-s", str(work / "EFI"), "::/"], check=True)
    for file in folder.parent.rglob("*"):
        if file.is_file():
            actual = subprocess.check_output(["mtype", "-i", str(fat), "::/" + str(file.relative_to(work))])
            if actual != file.read_bytes():
                raise ValueError(f"FAT verification failed for {file.name}")
    return pack(fat.read_bytes())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("firmware", "kernel", "adt", "output"):
        parser.add_argument(name, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--ufs-ro", action="store_true", help="Mount the UFS APFS window read-only")
    mode.add_argument("--system", type=Path, help="Local 21H461 IPSW for V5")
    parser.add_argument("--data-disk", type=Path, help="Disposable 128 MiB APFS Data seed")
    mode.add_argument("--gpt", action="store_true", help="Enable the RAM-only GPT reader")
    parser.add_argument("--trust-cache", type=Path, help="Local 21H461 Update RestoreTrustCache.im4p")
    args = parser.parse_args()
    if bool(args.system) != bool(args.data_disk):
        parser.error("--system and --data-disk must be supplied together")
    if args.ufs_ro != (args.trust_cache is not None):
        parser.error("--ufs-ro and --trust-cache must be supplied together")
    firmware = args.firmware.read_bytes()
    verify_firmware(firmware)
    with tempfile.TemporaryDirectory() as tmp:
        data = payload(Path(tmp), args.kernel, args.adt, gpt=args.gpt, ufs_ro=args.ufs_ro,
                       trust_cache=args.trust_cache, system=args.system, data_disk=args.data_disk)
        image = repack(firmware, data)
        with args.output.open("xb") as out:
            out.write(image)
        print(f"{len(image)} bytes, SHA256 {hashlib.sha256(image).hexdigest()}")


if __name__ == "__main__":
    main()
