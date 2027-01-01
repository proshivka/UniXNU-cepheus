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

if '--block' in sys.argv:
    import shutil
    base = Path(__file__).resolve().parents[1]
    parts = base / 'drivers/cepheus'
    system = '--system' in sys.argv
    def edit(a, b):
        global source
        if source.count(a) != 1:
            raise ValueError(a)
        source = source.replace(a, b)

    # Protect one doorbell transaction only. Never hold the mask over IOKit,
    # framebuffer rendering, timeout handling, or a multi-block request.
    edit('    putReg(0x58, 1);', r'''    uint64_t savedDaif;
    __asm__ volatile("mrs %0, daif\n\tmsr daifset, #3\n\tisb"
                     : "=r"(savedDaif) :: "memory");
    putReg(0x58, 1);''')
    edit('    if (readRegister(host, 0x58)) {', r'''    const uint32_t pending = readRegister(host, 0x58);
    __asm__ volatile("dsb sy\n\tmsr daif, %0\n\tisb"
                     :: "r"(savedDaif) : "memory");
    if (pending) {''')
    edit('showHex("DOORBELL", readRegister(host, 0x58)', 'showHex("DOORBELL", pending')
    edit('block > 2 ||', 'block > gLastBlock ||')
    edit('cmd[21] =', '''cmd[18] = uint8_t(block >> 24);
    cmd[19] = uint8_t(block >> 16);
    cmd[20] = uint8_t(block >> 8);
    cmd[21] =''')
    for label in ('READ STEP', 'OCS', 'UPIU', 'SCSI'):
        edit(f'showHex("{label}"', f'if (block <= 2) showHex("{label}"')
    edit('[[noreturn]] static void cepheusReadGpt',
         (parts/('ufs_system.inc' if system else 'ufs_window.inc')).read_text() + (parts/'ufs_service.inc').read_text() +
         '\nstatic void cepheusReadGpt')
    start = source.index('    // Terminal single-CPU')
    source = source[:start] + '''    ioGate = IOLockAlloc();
    if (!ioGate) finish("NO IO LOCK");
    // The raw allocation and its mapping stay live for the boot session.
    nabu_mark_text("CEPHEUS UFS RO V3", 190);
''' + source[source.index('    putReg(0x24', start):]
    edit('finish("GPT OK BOTH CRC PASS");', '''if (!checkImage(layout.userdataFirst, layout.userdataLast))
        finish("FAT OR NXSB FAILED");
    nabu_mark_text("UFS FAT NXSB OK", 1450);
    cepheus_publish(diskRead, reportMedia);''')
    edit('OSSharedPtr<IOMemoryMap> gccMap, hcMap;', 'OSSharedPtr<IOMemoryMap> gccMap;')
    edit('  cepheusReadGpt(hc, cap, status, enable);', '''  cepheusReadGpt(hc, cap, status, enable);
  return true;''')
    edit('LUN0 LBA 1 AND 2 ONLY', 'LUN0 FAT APFS READ ONLY')
    source = source.replace('cepheus-ufs-gpt', 'cepheus-ufs-ro')
    probe.write_text(source)
    if system:
        source = '#define CEPHEUS_SYSTEM 1\n' + source
        for a,b in [('UFS RO V3','UFS RO V6'), ('UFS FAT NXSB OK','3 UFS NXSB OK'),
                    ('FAT OR NXSB FAILED','SYSTEM NXSB FAILED'), ('LUN0 FAT APFS','LUN0 SYSTEM APFS')]:
            edit(a,b)
        probe.write_text(source)
        for part in ('ufs_init.inc', 'ufs_mount.inc'):
            shutil.copy(parts/part, tree/'scripts')
    shutil.copy(parts/'ufs_bsd.inc', tree/'scripts')
    shutil.copy(base/'scripts/ufs-bsd.py', tree/'scripts')
    script = tree/'scripts/build-xnu-4k-baseline.sh'
    source = script.read_text()
    anchor = '# Strip any NABU probe lines'
    edit(anchor, 'python3 "$ROOT/scripts/ufs-bsd.py" .cache/xnu-work\n' + anchor)
    script.write_text(source)
