"""Accelerated host fault cycles: python run_stability.py [compiler args].

Uses real firmware implementations with test adapters, never a network or Cube.
Simulated time advances deterministically; it is not wall-clock endurance time.
The two executables test transport and bridge separately, not end-to-end RF/uIP.
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
compiler = sys.argv[1:] or ["cc"]
if compiler == ["--zig"]:
    import ziglang
    compiler = [str(Path(ziglang.__file__).with_name("zig.exe" if sys.platform == "win32" else "zig")), "cc"]

started = time.perf_counter()
with tempfile.TemporaryDirectory(prefix="cube-stability-") as folder:
    for name, flags in (
        ("transport", []),
        ("transport_without_ha", ["-DTEST_WITHOUT_HA"]),
        ("bridge", ["-DSTABILITY_BRIDGE"]),
        ("bridge_without_ha", ["-DSTABILITY_BRIDGE", "-DTEST_WITHOUT_HA"]),
        ("bridge_without_credits", ["-DSTABILITY_BRIDGE", "-DNO_CREDITS"]),
    ):
        binary = Path(folder) / (name + (".exe" if sys.platform == "win32" else ""))
        subprocess.run(compiler + flags + ["-std=c99", "-Wall", "-Wextra", "-Werror", "-g",
                       "-I" + str(HERE / "stubs"), "-I" + str(HERE.parent),
                       str(HERE / "test_stability.c"), "-o", str(binary)], check=True)
        before = time.perf_counter()
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120)
        if result.returncode:
            print("\n".join(result.stdout.splitlines()[-3:]))
            print(result.stderr, file=sys.stderr)
            raise SystemExit(result.returncode)
        summaries = [line for line in result.stdout.splitlines() if line.startswith("stability ")]
        assert len(summaries) == 1, name
        print(f"{name}: {summaries[0]} wall_seconds={time.perf_counter()-before:.3f}", flush=True)
print(f"Total including compilation: {time.perf_counter()-started:.3f} wall seconds")
