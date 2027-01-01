"""Generate a read-only SM8150 diagnostic from pinned NativeUfs sources."""
from pathlib import Path
import sys

tree = Path(sys.argv[1])
probe = tree / "scripts/nabu-ufs-register-probe.cpp"
source = probe.read_text()
layout = (tree / "drivers/NativeUfs/RootLayout.h").read_text()
# Keep the original bounds, overlap and CRC checks. Stop before any partition I/O.
parser = layout[layout.index("struct RootWindow"):layout.index('  gRootDiagnostic.stage = "root manifest"')]
parser = parser[:parser.index("// Find the partition")] + parser[parser.index("static bool findRootLayout"):]
parser = parser.replace("if (entriesLba < 2 || entriesLba > 64 || !count || count > 128)",
                        "if (entriesLba != 2 || count != 32 || backup != gLastBlock)")
if "backup != gLastBlock" not in parser or parser.count("hostRead4k (") != 2:
    raise ValueError("unexpected NativeUfs layout parser")
parser += '  return true;\n}\n'
driver = (Path(__file__).resolve().parents[1] / "drivers/cepheus/ufs_gpt.inc").read_text()
marker = "bool NativeUfs::start(IOService *provider)"
stop = '  finish("RESULT: HC REGISTERS READ - NO DISK IO");'
if source.count(marker) != 1 or source.count(stop) != 1:
    raise ValueError("unexpected probe revision")
source = source.replace(marker, driver.replace("/* ROOT_LAYOUT */", parser) + "\n" + marker)
source = source.replace(stop, '  cepheusReadGpt(hc, cap, status, enable);')
source = source.replace("nabu-ufs-register-probe", "cepheus-ufs-gpt")
source = source.replace("NABU UFS REGISTER PROBE V1", "CEPHEUS GPT READ ONLY").replace("MODE: REGISTER READS ONLY", "LUN0 LBA 1 AND 2 ONLY")
probe.write_text(source)
