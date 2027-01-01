"""Insert the optional early FTS probe into the pinned UniXNU source generator."""
from pathlib import Path
import sys

driver = Path(__file__).resolve().parents[1] / "drivers/cepheus"
script = Path(sys.argv[1])
source = script.read_text()
anchor = "/* Map the video aperture with the kernel"
call = "  nabu_uart_putc('U');"
if source.count(anchor) != 1 or source.count(call) != 1 or "cepheus_fts_test" in source:
    raise SystemExit("Unexpected early console generator")
code = (driver / "fts.h").read_text() + (driver / "fts_probe.c").read_text()
script.write_text(source.replace(anchor, code + "\n" + anchor)
                  .replace(call, "  cepheus_fts_test();\n" + call))
