"""Fail-closed public firmware policy and release-only Cube signing.

Only enumerated applications, signed updates and public verification files ship.
Loader images, full installation images and private keys are never public.
"""
import argparse
import hashlib
import os
from pathlib import Path
import posixpath
import re
import shutil
import subprocess
import types
import zipfile


MAKE_OUTPUTS = {
    "AirLinked/PWMBOX": ("main.hex",),
    "AirLinked/RGBBOX": ("main.hex",),
    "AirLinked/UVCBOX": ("main.hex",),
    "CCD": ("CCD.hex",),
    "COC": ("COC.hex", "COC_radio_only.hex"),
    "CPM-BS": ("bsfw.hex",),
    "CPM-Gardenabodenfeuchtesensor/Release": ("CPM-Gardenabodenfeuchtesensor.hex",),
    "CSM": ("CSM.hex",),
    "CSM_RADINO": ("RADINO.hex",),
    "CUBe": ("CUBE_BL.bin", "CUBEx4_BL.bin"),
    "CUL": tuple(f"{target}_{frequency}MHZ.hex" for target, frequency in (
        ("CUL_V3", 433), ("CUL_V3", 868), ("CUL_V4", 433), ("CUL_V4", 868),
        ("CUL_V3_ZWAVE", 868), ("CUL_V3_DUDETTE", 868))),
    "CUL-Arduino": ("CUL_ARDUINO_433MHZ.hex", "CUL_ARDUINO_868MHZ.hex"),
    "CUL-ProMicro": ("CUL_ARDUINO_433MHZ.hex", "CUL_ARDUINO_868MHZ.hex"),
    "CUL-HM-CFG": ("HM_CFG_BL.bin",),
    # Legacy ARM makefiles have used both the local and parent output directory.
    "CUL-HM-CFG/bootloader": ("bootloader_HM_CFG.bin", "../bootloader_HM_CFG.bin"),
    "CUN": ("CUN.hex",), "CUNO": ("CUNO.hex",), "CUNO2": ("CUNO2.hex",),
    "CUR": ("CUR.hex",),
    "ESP32CUL": ("nanoCUL868.hex", "nanoCUL433.hex"),
    "I2CCUL": tuple(f"I2CCUL{freq}-{addr}.hex" for freq, addr in (
        (868, "hw"), (433, "hw"), (868, "0x70"), (433, "0x71"),
        (868, "0x72"), (433, "0x73"))),
    "MapleCUN": tuple(f"{target}.{suffix}" for target in (
        "MapleCUNx4_W5100_BL", "MapleCUNx4_W5500_BL") for suffix in ("hex", "bin")),
    "megaCUL": ("megaCUL_433MHZ.hex", "megaCUL_868MHZ.hex"),
    "miniCUL": ("miniCUL_433MHZ.hex", "miniCUL_868MHZ.hex"),
    "nanoCUL": ("nanoCUL868.hex", "nanoCUL433.hex"),
    "PIGATOR": ("CSM.hex",), "RFbee": ("RFbee.hex",),
    "rpiaddon": ("rpiaddon.hex",), "SCC": ("SCC.hex",),
    "SHC": ("shcCUL868.hex", "shcCUL868.bin"),
    "SHC2": ("shc2CUL868.hex", "shc2CUL868.bin"),
    "TuxRadio": ("CSM.hex",), "TuxRadio2": ("CSM.hex",), "zCSM": ("CSM.hex",),
}
PLATFORMIO_OUTPUTS = (
    "CUL_V3.hex", "CUL_V3_DUDETTE.hex", "CUL_V3_SBU.hex", "nanoCUL868.hex",
    "nanoCUL433.hex", "MapleCUNx4_W5100_BL.bin", "MapleCUNx4_W5500_BL.bin",
    "MapleCUNx4_W5100_BL-factory.bin", "MapleCUNx4_W5500_BL-factory.bin",
    "manifest.json",
)
DOCUMENTS = ("README.md", "CHANGELOG", "LICENSE", "culfw/Devices/CUBe/README.md",
             "culfw/Devices/CUBe/MQTT.md", "culfw/Devices/CUBe/RECOVERY.md")
CUBE = Path("culfw/Devices/CUBe")
TOOL_SOURCE = CUBE / "bootloader/tools/recovery_tool.py"
TOOL_PUBLIC = CUBE / "recovery_tool.py"
PUBLIC_KEY = CUBE / "bootloader/recovery-public-key.pem"
PUBLIC_HEADER = CUBE / "bootloader/recovery_public_key.h"
REQUIREMENTS_SOURCE = CUBE / "bootloader/tools/requirements.txt"
REQUIREMENTS_PUBLIC = CUBE / "requirements.txt"
SIGNED_CUBE = {"CUBE_BL.bin": "CUBE_RECOVERY.uf2",
               "cube_nocredit.bin": "cube_nocredit.uf2"}


def recovery_tool(root):
    path = Path(root) / TOOL_SOURCE
    # Load without producing bytecode or other files in the release checkout.
    tool = types.ModuleType("cube_release_recovery")
    tool.__file__ = str(path)
    exec(compile(path.read_bytes(), str(path), "exec"), tool.__dict__)
    return tool


def trusted_public_key(root, tool):
    root = Path(root)
    for relative in (PUBLIC_KEY, PUBLIC_HEADER):
        path = root / relative
        if path.is_symlink() or path.resolve() != path.absolute():
            raise ValueError("Noncanonical Cube public-key file")
    pem = (root / PUBLIC_KEY).read_bytes()
    if b"PRIVATE KEY" in pem:
        raise ValueError("Release verification key must be public")
    raw = tool.public_key_bytes(pem)
    header = (root / PUBLIC_HEADER).read_text(encoding="ascii")
    match = re.search(r'\{\s*"CUBEPUB4"\s*,\s*\{([^}]*)\}\s*\}', header)
    if not match:
        raise ValueError("Missing Cube public-key record")
    values = bytes(int(value, 16) for value in re.findall(r"0x([0-9a-fA-F]{2})\b", match.group(1)))
    if values != raw:
        raise ValueError("Cube public-key PEM and firmware header differ")
    return pem


def sign_cube_updates(root, firmware, key_pem):
    """Use an in-memory release secret; validate everything before any output."""
    if not key_pem:
        raise ValueError("CUBE_SIGNING_KEY_PEM is required for release signing")
    tool = recovery_tool(root)
    public = trusted_public_key(root, tool)
    try:
        key_pem = key_pem.encode("ascii") if isinstance(key_pem, str) else key_pem
        if b"PRIVATE KEY" not in key_pem:
            raise ValueError("Private key required")
        derived = tool.public_key_bytes(key_pem)
    except (ValueError, TypeError, UnicodeError):
        raise ValueError("Invalid Cube release signing key") from None
    if derived != tool.public_key_bytes(public):
        raise ValueError("Cube release signing key does not match trusted public key")
    outputs = []
    firmware = Path(firmware).resolve()
    for source, target in SIGNED_CUBE.items():
        path = firmware / CUBE / source
        if path.is_symlink() or path.resolve() != path.absolute():
            raise ValueError("Noncanonical Cube application path")
        data = path.read_bytes()
        signed = tool.package(data, key_pem)
        if tool.verify(signed, public) != data:
            raise ValueError("Cube signed application verification failed")
        destination = firmware / CUBE / target
        if destination.is_symlink():
            raise ValueError("Symlink Cube signed output")
        outputs.append((destination, signed))
    for destination, signed in outputs:
        destination.write_bytes(signed)


def public_paths():
    paths = {str((Path("culfw/Devices") / device / name).as_posix())
             for device, names in MAKE_OUTPUTS.items() for name in names}
    # Normalize the explicitly enumerated legacy parent path.
    paths = {posixpath.normpath(path) for path in paths}
    return paths | {f"platformio/{name}" for name in PLATFORMIO_OUTPUTS} | {
        str(CUBE / name).replace("\\", "/") for name in (
            "cube_nocredit.bin", "cubex4_nocredit.bin", *SIGNED_CUBE.values())}


def copy_public(source, destination, source_root):
    # Reject symlinks, including symlinked parents, before opening any bytes.
    if source.is_symlink() or source.resolve() != source.absolute():
        raise ValueError(f"Symlink or noncanonical artifact: {source}")
    source.resolve().relative_to(source_root.resolve())
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, destination)


def collect(root, output, device, variant=""):
    root, output = Path(root).resolve(), Path(output).resolve()
    if variant and not (device == "CUBe" and variant == "cube_nocredit"):
        raise ValueError(f"Unknown public variant: {variant}")
    if device == "platformio":
        pairs = [(root / "binaries" / name, Path("platformio") / name)
                 for name in PLATFORMIO_OUTPUTS]
    elif device in MAKE_OUTPUTS:
        base = root / "culfw/Devices" / device
        pairs = []
        for name in MAKE_OUTPUTS[device]:
            source = Path(os.path.abspath(base / name))
            relative = source.relative_to(root)
            if variant:
                relative = CUBE / {"CUBE_BL.bin": "cube_nocredit.bin",
                                   "CUBEx4_BL.bin": "cubex4_nocredit.bin"}[name]
            pairs.append((source, relative))
    else:
        raise ValueError(f"Device has no public outputs: {device}")
    found = [(source, relative) for source, relative in pairs if source.is_file()]
    if not found:
        raise FileNotFoundError(f"No public firmware built for {device}")
    for source, relative in found:
        copy_public(source, output / relative, root)


def package(root, firmware, archive):
    root, firmware = Path(root).resolve(), Path(firmware).resolve()
    allowed = public_paths() | set(DOCUMENTS) | {TOOL_PUBLIC.as_posix(),
        PUBLIC_KEY.as_posix(), REQUIREMENTS_PUBLIC.as_posix(), "SHA256SUMS"}
    # Validate the downloaded artifact tree before adding docs or checksumming it.
    for path in firmware.rglob("*"):
        if path.is_symlink():
            raise ValueError(f"Symlink in public artifact tree: {path}")
        if path.is_file() and path.relative_to(firmware).as_posix() not in allowed:
            raise ValueError(f"Nonpublic release artifact: {path.relative_to(firmware)}")
    tool = recovery_tool(root)
    public = trusted_public_key(root, tool)
    signed_paths = [firmware / CUBE / name for name in SIGNED_CUBE.values()]
    if any(path.is_file() for path in signed_paths) or any(
            (firmware / CUBE / name).is_file() for name in SIGNED_CUBE):
        for source, target in SIGNED_CUBE.items():
            image = tool.verify((firmware / CUBE / target).read_bytes(), public)
            if image != (firmware / CUBE / source).read_bytes():
                raise ValueError("Signed Cube update differs from release application")
    for name in DOCUMENTS:
        copy_public(root / name, firmware / name, root)
    copy_public(root / TOOL_SOURCE, firmware / TOOL_PUBLIC, root)
    copy_public(root / PUBLIC_KEY, firmware / PUBLIC_KEY, root)
    copy_public(root / REQUIREMENTS_SOURCE, firmware / REQUIREMENTS_PUBLIC, root)
    files = sorted(path for path in firmware.rglob("*")
                   if path.is_file() and path.name != "SHA256SUMS")
    checksums = "".join(f"{hashlib.sha256(path.read_bytes()).hexdigest()}  "
                        f"./{path.relative_to(firmware).as_posix()}\n" for path in files)
    (firmware / "SHA256SUMS").write_bytes(checksums.encode("ascii"))
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as result:
        for path in files + [firmware / "SHA256SUMS"]:
            result.write(path, path.relative_to(firmware).as_posix())


def check_cube_bootloader(root, run_make=subprocess.run):
    """Compile the tracked public-key loader without ever creating a secret."""
    root = Path(root).resolve()
    boot = root / CUBE / "bootloader"
    for name in ("recovery_key.h", "recovery-key.bin", "recovery-signing-key.pem",
                 "recovery_local.mk", "Makefile.local"):
        if (boot / name).exists() or (boot / name).is_symlink():
            raise ValueError(f"CI compile requires a fresh public-key checkout: {name} exists")
    trusted_public_key(root, recovery_tool(root))
    run_make(["make", "-C", str(boot), "ARMBASE=/usr/lib", "all"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("collect", "package", "sign-cube", "check-cube-bootloader"))
    parser.add_argument("--root", type=Path, default=Path.cwd())
    parser.add_argument("--output", type=Path, default=Path("firmware"))
    parser.add_argument("--archive", type=Path, default=Path("a-culfw-firmware.zip"))
    parser.add_argument("--device", default="")
    parser.add_argument("--variant", default="")
    args = parser.parse_args()
    if args.command == "collect":
        collect(args.root, args.output, args.device, args.variant)
    elif args.command == "package":
        package(args.root, args.output, args.archive)
    elif args.command == "sign-cube":
        sign_cube_updates(args.root, args.output, os.environ.get("CUBE_SIGNING_KEY_PEM"))
    else:
        check_cube_bootloader(args.root)


if __name__ == "__main__":
    main()
