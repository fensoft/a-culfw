"""Portable recovery tests: python run.py /path/to/cc [compiler arguments]."""
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BOOT = HERE.parent
LIB = BOOT.parents[2] / "at91lib"
compiler = sys.argv[1:] or ["cc"]
cases = {
    "watchdog": [],
    "watchdog_progress": ["recovery.c", "recovery_crypto.c", "recovery_ecdsa.c"],
    "board": [],
    "handoff": [],
    "storage": [],
    "lease": [],
    "crypto": ["recovery_crypto.c", "recovery_ecdsa.c"],
    "recovery": ["recovery.c", "recovery_crypto.c", "recovery_ecdsa.c"],
    "http": ["recovery_http.c"],
    "dhcp": ["recovery_dhcp.c"],
    "frame": ["recovery_frame.c"],
    "usb": [],
}
with tempfile.TemporaryDirectory(prefix="cube-recovery-") as folder:
    for name, sources in cases.items():
        output = Path(folder) / (name + (".exe" if sys.platform == "win32" else ""))
        flags = ["-std=c99", "-Wall", "-Wextra", "-Werror"]
        if name == "watchdog_progress":
            flags += ["-include", str(HERE / "watchdog_probe.h")]
        if name == "usb":
            flags += ["-DTRACE_LEVEL=0", "-Dbootloader_CUBE", "-Wno-unused-variable",
                      "-Wno-unused-parameter", "-I" + str(BOOT), "-I" + str(BOOT.parent),
                      "-I" + str(LIB), "-I" + str(LIB / "usb")]
        if name == "lease":
            flags += ["-Dbootloader_CUBE", "-Wno-header-guard", "-Wno-gnu-null-pointer-arithmetic",
                      "-I" + str(BOOT), "-I" + str(BOOT.parent), "-I" + str(LIB),
                      "-I" + str(LIB.parent / "clib"), "-I" + str(LIB.parent / "avr-uip"),
                      "-I" + str(LIB.parent / "avr-uip/uip")]
        subprocess.run(compiler + flags + [str(HERE / f"test_{name}.c")]
                       + [str(BOOT / source) for source in sources] + ["-o", str(output)], check=True)
        subprocess.run([str(output)], check=True, timeout=30)
        if name == "recovery":
            # Cross-language integration always uses disposable test material.
            # Never discover a locally installed key or private flash backup.
            import importlib.util
            import struct
            spec = importlib.util.spec_from_file_location("recovery_tool", BOOT / "tools/recovery_tool.py")
            tool = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(tool)
            fixture = Path(folder) / "signing"
            tool.keygen(fixture)
            private = (fixture / "recovery-signing-key.pem").read_bytes()
            public = (fixture / "recovery-public-key.pem").read_bytes()
            image = bytearray(range(256)) * 3
            struct.pack_into("<I", image, 4, 0xE59FF06C)
            struct.pack_into("<I", image, 0x78, 0x110008)
            package = Path(folder) / "synthetic.uf2"
            package.write_bytes(tool.package(image, private))
            key = Path(folder) / "public.raw"
            key.write_bytes(tool.public_key_bytes(public))
            subprocess.run([str(output), str(package), str(key)], check=True, timeout=30)
subprocess.run([sys.executable, str(HERE / "test_tool.py")], check=True)
