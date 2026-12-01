"""Provision, package, verify and upload MAX Cube recovery v4 firmware (ECDSA P-256/SHA-256)."""
import argparse
import hashlib
from pathlib import Path
import socket
import struct
import time
import urllib.request
import urllib.error
import zlib
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils

APP_START = 0x110000
MAX_IMAGE = 0x2FF00
FAMILY = 0x43554245

def _private_key(pem):
    try:
        key = serialization.load_pem_private_key(pem, password=None)
    except (ValueError, TypeError) as error:
        raise ValueError("Signing requires an unencrypted P-256 private PEM key") from error
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("Signing requires a P-256 private key")
    return key


def _public_key(pem):
    try:
        key = serialization.load_pem_public_key(pem)
    except (ValueError, TypeError) as error:
        raise ValueError("Verification requires a P-256 public PEM key") from error
    if not isinstance(key, ec.EllipticCurvePublicKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("Verification requires a P-256 public key")
    return key


def public_pem(private_pem):
    return _private_key(private_pem).public_key().public_bytes(
        serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)


def public_key_bytes(pem):
    if b"PRIVATE KEY-----" in pem:
        key = _private_key(pem).public_key()
    else:
        key = _public_key(pem)
    numbers = key.public_numbers()
    return numbers.x.to_bytes(32, "big") + numbers.y.to_bytes(32, "big")


def _write_once(path, data, private=False):
    try:
        with path.open("xb") as output:
            if private:
                try:
                    path.chmod(0o600)
                except OSError:
                    pass
            output.write(data)
    except FileExistsError:
        if path.read_bytes() != data:
            raise ValueError(f"Refusing to overwrite existing file: {path}") from None


def keygen(directory, public_directory=None):
    directory = Path(directory)
    public_directory = directory if public_directory is None else Path(public_directory)
    directory.mkdir(parents=True, exist_ok=True)
    public_directory.mkdir(parents=True, exist_ok=True)
    path = directory / "recovery-signing-key.pem"
    if not path.exists():
        key = ec.generate_private_key(ec.SECP256R1())
        pem = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                serialization.NoEncryption())
        _write_once(path, pem, private=True)
    pem = path.read_bytes()
    public = public_pem(pem)
    numbers = ",".join(f"0x{value:02x}" for value in public_key_bytes(public))
    header = ("/* Public firmware verification key: safe to publish. */\n"
              "#include <stdint.h>\n"
              "static const struct { char marker[8]; uint8_t key[64]; } rec_public_key_record = "
              '{"CUBEPUB4",{' + numbers + "}};\n"
              "#define recovery_public_key rec_public_key_record.key\n").encode("ascii")
    _write_once(public_directory / "recovery-public-key.pem", public)
    _write_once(public_directory / "recovery_public_key.h", header)


def _sign(data, private_pem):
    signature = _private_key(private_pem).sign(data, ec.ECDSA(hashes.SHA256()))
    r, s = utils.decode_dss_signature(signature)
    return r.to_bytes(32, "big") + s.to_bytes(32, "big")


def _validate_image(image):
    if not 128 <= len(image) <= MAX_IMAGE:
        raise ValueError("Image must fit the v4 application region (128..196352 bytes)")
    if struct.unpack_from("<I", image, 4)[0] != 0xE59FF06C:
        raise ValueError("Unsupported ARM startup format")
    entry = struct.unpack_from("<I", image, 0x78)[0]
    if entry % 4 or not APP_START <= entry < APP_START + len(image):
        raise ValueError("Image is not linked for v4 application address 0x110000")


def manifest(image, key):
    image = bytes(image)
    _validate_image(image)
    fields = struct.pack("<8s6I", b"CUBENET4", 4, APP_START, len(image), zlib.crc32(image), 0, 0)
    return fields + _sign(fields + image, key)

def package(image, key):
    image = bytes(image)
    record = manifest(image, key)
    count = (len(image) + 255) // 256
    result = bytearray()
    for index in range(count):
        payload = image[index * 256:(index + 1) * 256].ljust(256, b"\xff")
        header = struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000,
                             APP_START + index * 256, 256, index, count, FAMILY)
        result += header + payload + record + bytes(124) + struct.pack("<I", 0x0AB16F30)
    return bytes(result)

def verify(data, key):
    if not data or len(data) % 512:
        raise ValueError("UF2 length must be a nonzero multiple of 512")
    blocks, record = {}, None
    count = len(data) // 512
    for offset in range(0, len(data), 512):
        sector = data[offset:offset + 512]
        a, b, flags, address, size, index, total, family = struct.unpack_from("<8I", sector)
        current = sector[288:384]
        if (a, b, flags, size, total, family, struct.unpack_from("<I", sector, 508)[0]) != (
                0x0A324655, 0x9E5D5157, 0x2000, 256, count, FAMILY, 0x0AB16F30):
            raise ValueError("Invalid UF2 header")
        if index >= count or address != APP_START + 256 * index or index in blocks:
            raise ValueError("Invalid UF2 block address or duplicate index")
        if record is not None and current != record:
            raise ValueError("Mixed UF2 image manifests")
        record = current
        blocks[index] = sector[32:288]
    magic, version, target, size, crc, reserved0, reserved1 = struct.unpack_from("<8s6I", record)
    if (magic, version, target, reserved0, reserved1) != (b"CUBENET4", 4, APP_START, 0, 0):
        raise ValueError("Unsupported image manifest")
    if not 128 <= size <= MAX_IMAGE or (size + 255) // 256 != count:
        raise ValueError("Invalid image size")
    image = b"".join(blocks[i] for i in range(count))[:size]
    _validate_image(image)
    public = _public_key(key)
    if zlib.crc32(image) != crc:
        raise ValueError("Image checksum failed")
    signature = utils.encode_dss_signature(int.from_bytes(record[32:64], "big"),
                                           int.from_bytes(record[64:96], "big"))
    try:
        public.verify(signature, record[:32] + image, ec.ECDSA(hashes.SHA256()))
    except InvalidSignature:
        raise ValueError("Image authentication failed") from None
    return image

def combined(boot, image, key):
    if not boot or len(boot) > 0x10000:
        raise ValueError("Bootloader must fit its 64 KiB allocation")
    if b"CUBEPUB4" + public_key_bytes(key) not in boot:
        raise ValueError("Bootloader does not contain this public verification key")
    record = manifest(image, key)
    result = bytearray(b"\xff" * 0x40000)
    result[:len(boot)] = boot
    result[0x10000:0x10000 + len(image)] = image
    result[0x3FF00:0x3FF60] = record
    return bytes(result)

def repair_package(key):
    fields = struct.pack("<8s6I", b"CUBENET4", 4, APP_START, 0, 0, 1, 0)
    record = fields + _sign(fields, key)
    header = struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, 0xFFFFFFFF, 256, 0, 1, FAMILY)
    return header + b"\xff" * 256 + record + bytes(124) + struct.pack("<I", 0x0AB16F30)

def select_staging(backup, page_size, pages):
    if page_size < 256 or page_size > 2112 or pages > 32768 or len(backup) != page_size * pages:
        raise ValueError("Backup length does not match flash geometry")
    required = MAX_IMAGE // 256 + 2
    run, selected = 0, None
    for page in range(16, pages):
        useful = backup[page * page_size:page * page_size + 256]
        run = run + 1 if useful == b"\xff" * 256 else 0
        if run >= required:
            selected = page - required + 1
    if selected is None:
        raise ValueError("No erased staging region fits; existing data must be preserved")
    return selected

def upload(host, data, enter_recovery=False, port=2323):
    if enter_recovery:
        with socket.create_connection((host, port), timeout=5) as connection:
            connection.sendall(b"B01\n")
    url = f"http://{host}/"
    deadline = time.monotonic() + 45
    while True:
        try:
            with urllib.request.urlopen(url, timeout=3) as response:
                if b"Cube recovery v4" not in response.read(1024):
                    raise ValueError("Host is not the Cube v4 recovery endpoint")
            break
        except (OSError, ValueError):
            if time.monotonic() >= deadline:
                raise TimeoutError("Recovery endpoint unavailable; check address, B01 and DHCP")
            time.sleep(0.5)
    request = urllib.request.Request(url + "firmware", data=data, method="PUT",
                                     headers={"Content-Type": "application/octet-stream"})
    with urllib.request.urlopen(request, timeout=120) as response:
        print(response.read(1024).decode("ascii", errors="replace").strip())
    print("Package accepted. Wait for reboot, then verify the application version.")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    gen = sub.add_parser("keygen")
    gen.add_argument("--directory", type=Path, required=True)
    gen.add_argument("--public-directory", type=Path)
    build = sub.add_parser("package")
    build.add_argument("--key", required=True, type=Path)
    build.add_argument("--app", required=True, type=Path)
    build.add_argument("--bootloader", type=Path)
    build.add_argument("--output", required=True, type=Path)
    check = sub.add_parser("verify")
    check.add_argument("--public-key", required=True, type=Path)
    check.add_argument("file", type=Path)
    repair = sub.add_parser("repair-staging", help="USB-only maintenance for a torn first staging reservation")
    repair.add_argument("--key", required=True, type=Path)
    repair.add_argument("--confirm-owner-reset", required=True, action="store_true")
    repair.add_argument("--output", required=True, type=Path)
    plan = sub.add_parser("plan-staging", help="Select erased staging from a read-only external-flash backup")
    plan.add_argument("--backup", required=True, type=Path)
    plan.add_argument("--page-size", required=True, type=int)
    plan.add_argument("--pages", required=True, type=int)
    plan.add_argument("--config", required=True, type=Path)
    send = sub.add_parser("upload")
    send.add_argument("--host", required=True)
    send.add_argument("--public-key", required=True, type=Path)
    send.add_argument("--enter-recovery", action="store_true")
    send.add_argument("--port", default=2323, type=int)
    send.add_argument("file", type=Path)
    args = parser.parse_args()
    if args.command == "keygen":
        keygen(args.directory, args.public_directory)
        print("Private signing key and public verification files ready. Back up the private key securely.")
    elif args.command == "package":
        key, image = args.key.read_bytes(), args.app.read_bytes()
        uf2 = package(image, key)
        verify(uf2, public_pem(key))
        args.output.mkdir(parents=True, exist_ok=True)
        (args.output / "CUBE_RECOVERY.uf2").write_bytes(uf2)
        if args.bootloader:
            full = combined(args.bootloader.read_bytes(), image, key)
            (args.output / "CUBE_RECOVERY_FULL.bin").write_bytes(full)
        print("Signed update package ready; full image is for ROM SAM-BA only.")
    elif args.command == "verify":
        image = verify(args.file.read_bytes(), args.public_key.read_bytes())
        print(f"Verified v4 application: {len(image)} bytes; SHA256 {hashlib.sha256(image).hexdigest()}")
    elif args.command == "repair-staging":
        args.output.write_bytes(repair_package(args.key.read_bytes()))
        print("USB maintenance UF2 ready; it resets staging metadata only if the image region is erased.")
    elif args.command == "plan-staging":
        backup = args.backup.read_bytes()
        first = select_staging(backup, args.page_size, args.pages)
        digest = hashlib.sha256(backup).hexdigest()
        args.config.write_text(f"# Read-only flash backup SHA256: {digest}\nSTAGE_PAGE := {first}\n", encoding="ascii")
        print(f"Selected erased staging pages {first}..{first + MAX_IMAGE // 256 + 1}; no flash writes performed.")
    else:
        data = args.file.read_bytes()
        verify(data, args.public_key.read_bytes())
        try:
            upload(args.host, data, args.enter_recovery, args.port)
        except urllib.error.HTTPError as error:
            reason = error.read(1024).decode("ascii", errors="replace").strip()
            raise SystemExit(f"Cube rejected update ({error.code}): {reason}") from None

if __name__ == "__main__":
    main()
