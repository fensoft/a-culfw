import importlib.util
import contextlib
import io
import sys
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import zlib
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils

SPEC = importlib.util.spec_from_file_location("recovery_tool", Path(__file__).parents[1] / "tools/recovery_tool.py")
tool = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(tool)

def private_pem(key):
    return key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())

def public_pem(key):
    return key.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)

class RecoveryToolTests(unittest.TestCase):
    def setUp(self):
        self.signer = ec.generate_private_key(ec.SECP256R1())
        self.key = private_pem(self.signer)
        self.public = public_pem(self.signer)
        self.image = bytearray(range(256)) * 3
        struct.pack_into("<I", self.image, 4, 0xE59FF06C)
        struct.pack_into("<I", self.image, 0x78, 0x110008)

    def test_roundtrip_and_reordered_blocks(self):
        package = tool.package(bytes(self.image), self.key)
        self.assertEqual(len(package), 1536)
        self.assertEqual(tool.verify(package[1024:] + package[:1024], self.public), bytes(self.image))

    def test_manifest_independently_verifies_raw_p256_signature(self):
        record = tool.manifest(bytes(self.image), self.key)
        self.assertEqual(len(record), 96)
        self.assertEqual(struct.unpack("<8s6I", record[:32]),
                         (b"CUBENET4", 4, 0x110000, 768, zlib.crc32(self.image), 0, 0))
        signature = utils.encode_dss_signature(int.from_bytes(record[32:64], "big"), int.from_bytes(record[64:96], "big"))
        self.signer.public_key().verify(signature, record[:32] + self.image, ec.ECDSA(hashes.SHA256()))
        package = tool.package(self.image, self.key)
        self.assertEqual(package[384:508], bytes(124))

    def test_wrong_key_corruption_and_truncation(self):
        package = tool.package(bytes(self.image), self.key)
        wrong = public_pem(ec.generate_private_key(ec.SECP256R1()))
        for bad, key in [(package, wrong), (package[:-1], self.public),
                         (package[:40] + bytes([package[40] ^ 1]) + package[41:], self.public)]:
            with self.subTest(length=len(bad)):
                with self.assertRaises(ValueError):
                    tool.verify(bad, key)

    def test_rejects_private_verification_key_wrong_curves_and_legacy_secret(self):
        package = tool.package(self.image, self.key)
        wrong_curve = ec.generate_private_key(ec.SECP384R1())
        for key in (self.key, public_pem(wrong_curve), b"7" * 32, b"not a PEM"):
            with self.assertRaises(ValueError):
                tool.verify(package, key)
        for key in (private_pem(wrong_curve), self.public, b"7" * 32):
            with self.assertRaises(ValueError):
                tool.package(self.image, key)

    def test_malformed_signatures_and_legacy_manifest_rejected(self):
        package = tool.package(self.image, self.key)
        for offset, value in [(288, b"CUBENET3"), (296, struct.pack("<I", 3)),
                              (320, bytes(64)), (320, b"\xff" * 64),
                              (304, struct.pack("<I", 0x2ff01)),
                              (308, struct.pack("<I", 0)),
                              (312, struct.pack("<I", 1)), (316, struct.pack("<I", 1))]:
            bad = bytearray(package)
            for block in range(3):
                bad[block * 512 + offset:block * 512 + offset + len(value)] = value
            with self.subTest(offset=offset, value=value[:8]):
                with self.assertRaises(ValueError):
                    tool.verify(bad, self.public)

    def test_invalid_uf2_blocks_rejected(self):
        package = tool.package(self.image, self.key)
        for offset, value in [(12, 0x100000), (16, 512), (20, 3), (24, 4), (28, 0), (508, 0)]:
            bad = bytearray(package)
            struct.pack_into("<I", bad, offset, value)
            with self.assertRaises(ValueError):
                tool.verify(bad, self.public)
        with self.assertRaises(ValueError):
            tool.verify(package[:512] + package[:512] + package[1024:], self.public)
        mixed = bytearray(package)
        mixed[512 + 320] ^= 1
        with self.assertRaises(ValueError):
            tool.verify(mixed, self.public)

    def test_legacy_and_oversized_images_rejected(self):
        for entry in (0x104008, 0x110009, 0x110300):
            struct.pack_into("<I", self.image, 0x78, entry)
            with self.assertRaises(ValueError):
                tool.package(self.image, self.key)
        for image in (bytes(127), bytes(0x2ff01)):
            with self.assertRaises(ValueError):
                tool.package(image, self.key)
        struct.pack_into("<I", self.image, 4, 0)
        with self.assertRaises(ValueError):
            tool.package(self.image, self.key)

    def test_combined_layout_and_public_key_binding(self):
        numbers = self.signer.public_key().public_numbers()
        raw = numbers.x.to_bytes(32, "big") + numbers.y.to_bytes(32, "big")
        self.assertEqual(tool.public_key_bytes(self.key), raw)
        self.assertEqual(tool.public_key_bytes(self.public), raw)
        self.assertEqual(tool.public_pem(self.key), self.public)
        boot = b"CUBEPUB4" + raw + bytes(400)
        combined = tool.combined(boot, bytes(self.image), self.key)
        self.assertEqual(len(combined), 0x40000)
        self.assertEqual(combined[:len(boot)], boot)
        self.assertEqual(combined[0x10000:0x10300], self.image)
        self.assertEqual(combined[0x3FF00:0x3FF08], b"CUBENET4")
        self.assertEqual(combined[0x3ff60:], b"\xff" * 160)
        for boot in (b"CUBEKEY3" + bytes(400), b"CUBEPUB4" + bytes(64), bytes(0x10001), b""):
            with self.assertRaises(ValueError):
                tool.combined(boot, self.image, self.key)

    def test_keygen_separates_public_outputs_and_never_overwrites(self):
        with tempfile.TemporaryDirectory() as folder:
            private, public = Path(folder) / "private", Path(folder) / "public"
            tool.keygen(private, public)
            first = (private / "recovery-signing-key.pem").read_bytes()
            self.assertEqual(set(p.name for p in private.iterdir()), {"recovery-signing-key.pem"})
            exported = (public / "recovery-public-key.pem").read_bytes()
            header = (public / "recovery_public_key.h").read_bytes()
            self.assertNotIn(b"PRIVATE", exported + header)
            self.assertIn(b'CUBEPUB4', header)
            self.assertIn(b'rec_public_key_record.key', header)
            tool.keygen(private, public)
            self.assertEqual(first, (private / "recovery-signing-key.pem").read_bytes())
            self.assertEqual(exported, (public / "recovery-public-key.pem").read_bytes())
            (public / "recovery_public_key.h").write_bytes(b"existing")
            with self.assertRaises(ValueError):
                tool.keygen(private, public)
            self.assertEqual((public / "recovery_public_key.h").read_bytes(), b"existing")

    def test_signed_maintenance_is_not_an_application_update(self):
        control = tool.repair_package(self.key)
        self.assertEqual(len(control), 512)
        self.assertEqual(struct.unpack_from("<I", control, 12)[0], 0xFFFFFFFF)
        record = control[288:384]
        self.assertEqual(struct.unpack("<8s6I", record[:32]), (b"CUBENET4", 4, 0x110000, 0, 0, 1, 0))
        signature = utils.encode_dss_signature(int.from_bytes(record[32:64], "big"), int.from_bytes(record[64:96], "big"))
        self.signer.public_key().verify(signature, record[:32], ec.ECDSA(hashes.SHA256()))
        with self.assertRaises(ValueError):
            tool.verify(control, self.public)

    def test_minimum_and_maximum_image_sizes_with_final_block_padding(self):
        for size in (128, 257, 0x2ff00):
            image = bytearray(b"\xff" * size)
            struct.pack_into("<I", image, 4, 0xE59FF06C)
            struct.pack_into("<I", image, 0x78, 0x110008)
            package = tool.package(image, self.key)
            self.assertEqual(tool.verify(package, self.public), image)

    def test_cli_public_verification_and_upload_reject_corruption_before_transport(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            public = folder / "public.pem"
            public.write_bytes(self.public)
            package = folder / "image.uf2"
            package.write_bytes(tool.package(self.image, self.key))
            with patch.object(sys, "argv", ["tool", "verify", "--public-key", str(public), str(package)]):
                with contextlib.redirect_stdout(io.StringIO()) as output:
                    tool.main()
                self.assertIn("Verified v4 application: 768 bytes", output.getvalue())
            package.write_bytes(package.read_bytes()[:-1])
            with patch.object(sys, "argv", ["tool", "upload", "--host", "unused", "--public-key", str(public), str(package)]):
                with patch.object(tool, "upload", side_effect=AssertionError("must authenticate before transport")):
                    with self.assertRaises(ValueError):
                        tool.main()
            for command in ("verify", "upload"):
                args = ["tool", command, "--key", str(public), str(package)]
                if command == "upload":
                    args += ["--host", "unused"]
                with patch.object(sys, "argv", args), contextlib.redirect_stderr(io.StringIO()):
                    with self.assertRaises(SystemExit) as exit:
                        tool.main()
                    self.assertEqual(exit.exception.code, 2)

    def test_http_upload_requires_v4_recovery_endpoint(self):
        for endpoint, accepted in ((b"Cube recovery v4", True), (b"Cube recovery v3", False)):
            requests = []
            def response(request, timeout):
                requests.append(request)
                return io.BytesIO(endpoint if isinstance(request, str) else b"accepted")
            with patch.object(tool.urllib.request, "urlopen", side_effect=response):
                with patch.object(tool.time, "monotonic", side_effect=[0, 46]):
                    with contextlib.redirect_stdout(io.StringIO()) as output:
                        if accepted:
                            tool.upload("unused", b"verified package")
                            self.assertIn("Package accepted", output.getvalue())
                            self.assertEqual(requests[1].get_method(), "PUT")
                            self.assertEqual(requests[1].data, b"verified package")
                        else:
                            with self.assertRaises(TimeoutError):
                                tool.upload("unused", b"verified package")
                            self.assertEqual(len(requests), 1)

    def test_selects_erased_staging_without_overwriting_existing_data(self):
        backup = bytearray(b"\xff" * (800 * 264))
        for page in list(range(16)) + list(range(785, 800)):
            backup[page * 264] = 0
        backup[16 * 264 + 256] = 0
        self.assertEqual(tool.select_staging(backup, 264, 800), 16)
        backup[400 * 264] = 0
        with self.assertRaises(ValueError):
            tool.select_staging(backup, 264, 800)

if __name__ == "__main__":
    unittest.main()
