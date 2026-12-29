"""Build the cepheus FAT32 payload locally, without accessing any device.

Inputs: the Update identity of iPad7,1 build 21H461, and the APFS CI kernel.
Requires Python 3.11+, mtools, 7zz and macOS codesign/fsck_msdos.
"""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

RAM_SHA384 = "48fa46830f8a33cc3451fdcbe5cba981a5c9274aafe4fec1fc630abf103f5f92630e988a1bd1baaeaa73e71fa7c873a3"
TC_SHA384 = "c244f8aabbc40f29becba6380a58e89ad940988e105b9b16faacf98c83cc57bb1d0f83f326932a5ab7f7b7cfb1a89b29"
CONFIG = """version = 1
[boot]
timeout = 3
fallback_timeout = 5
default = "apfs"
[kits]
autoload = false
[ui]
title = "Mi 9 APFS"
console = "auto"
[[entry]]
id = "apfs"
title = "iPadOS 17.7.11 Update RAM disk"
type = "xnu"
path = "Payloads/kernel.macho"
initrd = "Payloads/ramdisk.img"
args = "-v serial=3 debug=0x14e -enable_kprintf_spam sheng-smp=0 rd=md0"
"""


def pinned(source: Path, digest: str) -> bytes:
    data = source.read_bytes()
    if hashlib.sha384(data).hexdigest() != digest:
        raise ValueError(f"{source} differs from the 21H461 Update manifest")
    return data


def bundle(module: bytes) -> tuple[bytes, set[bytes]]:
    """Widen each v1 record for DarwinBoot v2 without adding any trusted code."""
    version, uid, count = struct.unpack_from("<I16sI", module)
    if version != 1 or count != 275 or len(module) != 24 + count * 22:
        raise ValueError("Unexpected restore trust cache layout")
    entries = [module[pos:pos+22] for pos in range(24, len(module), 22)]
    hashes = [entry[:20] for entry in entries]
    if hashes != sorted(set(hashes)) or any(e[20:] != b"\x02\x00" for e in entries):
        raise ValueError("Unexpected hash order, type or flags")
    header = struct.pack("<III16sI", 1, 8, 2, uid, count)
    return header + b"".join(e + bytes(2) for e in entries), set(hashes)


def verify_userspace(disk: Path, work: Path, hashes: set[bytes]) -> None:
    subprocess.run(["7zz", "t", str(disk)], stdout=subprocess.DEVNULL, check=True)
    for name in ("sbin/launchd", "usr/lib/dyld", "usr/lib/libSystem.B.dylib"):
        binary = work / Path(name).name
        binary.write_bytes(subprocess.check_output(["7zz", "x", "-so", str(disk), name]))
        if binary.read_bytes()[:8] != bytes.fromhex("cffaedfe0c000001"):
            raise ValueError(f"Not an arm64 Mach-O: {name}")
        subprocess.run(["codesign", "--verify", "--strict", str(binary)], check=True)
        info = subprocess.run(["codesign", "-dv", "--verbose=4", str(binary)],
                              check=True, capture_output=True, text=True)
        match = re.search(r"^CDHash=([0-9a-f]{40})$", info.stderr, re.MULTILINE)
        if not match or bytes.fromhex(match[1]) not in hashes:
            raise ValueError(f"Missing original CDHash for {name}")
        print(f"Verified {name}")


def prepare(work: Path, inputs: Path, kernel: Path) -> Path:
    folder = work / "EFI/UniXNU/Payloads"
    folder.mkdir(parents=True)
    disk = folder / "ramdisk.img"
    # Exact IM4P headers of these digest-pinned Apple components.
    disk.write_bytes(pinned(inputs / "RestoreRamDisk.im4p", RAM_SHA384)[27:])
    cache, hashes = bundle(pinned(inputs / "RestoreTrustCache.im4p", TC_SHA384)[23:])
    verify_userspace(disk, work, hashes)
    (folder / "kernel.macho.trustcache").write_bytes(cache)
    (folder.parent / "unixnu.toml").write_text(CONFIG)
    data = kernel.read_bytes()
    if (data[:8] != bytes.fromhex("cffaedfe0c000001") or b"exec errno=" not in data
            or b"Darwin Kernel Version 23.6.0" not in data):
        raise ValueError("Expected the APFS diagnostic kernel")
    shutil.copyfile(kernel, folder / "kernel.macho")
    subprocess.run([sys.executable, str(Path(__file__).with_name("make-cepheus-adt.py")),
                    "--dram-size", "0x180000000", "--owned-memory-size", "0x40000000",
                    "--cpu-regs", "0", "--ipad-identity", "--root-device", "md0",
                    "--data-ramdisk", "--trust-cache", "--output", str(folder / "kernel.macho.adt")],
                   check=True)
    return work / "EFI"


def format_image(tree: Path, image: Path) -> None:
    subprocess.run(["mformat", "-i", str(image), "-C", "-F", "-S", "5", "-c", "1",
                    "-T", "98304", "-v", "UNIXNU", "::"], check=True)
    subprocess.run(["mcopy", "-i", str(image), "-s", str(tree), "::/"], check=True)
    subprocess.run(["fsck_msdos", "-n", str(image)], check=True)
    for source in tree.rglob("*"):
        if source.is_file():
            name = "::/" + str(source.relative_to(tree.parent))
            with tempfile.TemporaryFile() as out:
                subprocess.run(["mtype", "-i", str(image), name], stdout=out, check=True)
                out.seek(0)
                with source.open("rb") as original:
                    if hashlib.file_digest(out, "sha256").digest() != hashlib.file_digest(original, "sha256").digest():
                        raise ValueError(f"FAT readback mismatch for {name}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("inputs", "kernel", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        work = Path(tmp)
        tree = prepare(work, args.inputs, args.kernel)
        image = work / "userdata.img"
        format_image(tree, image)
        args.output.hardlink_to(image)
    with args.output.open("rb") as final:
        print(hashlib.file_digest(final, "sha256").hexdigest(), args.output)


if __name__ == "__main__":
    main()
