"""Check real ARM remap-probe accesses: python test_remap_codegen.py arm-none-eabi-gcc."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

cube = Path(__file__).resolve().parents[2]
library = cube.parents[1] / "at91lib"
with tempfile.TemporaryDirectory(prefix="cube-remap-") as temporary:
    output = Path(temporary) / "remap.s"
    subprocess.run([sys.argv[1], "-S", "-O2", "-mcpu=arm7tdmi-s",
                    "-fno-isolate-erroneous-paths-dereference", "-fno-inline",
                    "-DCUBE_BL", "-I" + str(cube), "-I" + str(library),
                    str(library / "board_memories.c"), "-o", str(output)], check=True)
    assembly = output.read_text()
    probe = assembly.split("BOARD_GetRemap:", 1)[1].split(".size", 1)[0]
    stores = re.findall(r"^\s*str\w*\s", probe, re.MULTILINE)
    assert len(stores) >= 2, "ARM compiler removed SRAM mapping probe or restore stores"
print("ARM mapping probe retains SRAM write and restore under optimization OK")
