"""Public release policy tests use synthetic files only; never installed keys/images."""
import hashlib
import struct
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from pathlib import Path
import tempfile
import unittest
import zipfile

import release_artifacts as release


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.out = self.root / "firmware"
        key = ec.generate_private_key(ec.SECP256R1())
        self.scalar = key.private_numbers().private_value.to_bytes(32, "big")
        self.private = key.private_bytes(serialization.Encoding.PEM,
            serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
        self.public = key.public_key().public_bytes(serialization.Encoding.PEM,
            serialization.PublicFormat.SubjectPublicKeyInfo)
        point = key.public_key().public_bytes(serialization.Encoding.X962,
            serialization.PublicFormat.UncompressedPoint)[1:]
        self.put(release.CUBE / "bootloader/recovery-public-key.pem", self.public)
        self.put(release.CUBE / "bootloader/recovery_public_key.h",
            ('{\"CUBEPUB4\",{' +
             ','.join(f'0x{v:02x}' for v in point) + '}};\n').encode())
        source = Path(__file__).parents[1] / "Devices/CUBe/bootloader/tools/recovery_tool.py"
        self.put(release.TOOL_SOURCE, source.read_bytes())
        self.put(release.CUBE / "bootloader/tools/requirements.txt", b"cryptography==46.0.3\n")

    def put(self, path, data=b"public fixture"):
        target = self.root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        return target

    def test_cube_collects_only_generic_apps_and_preserves_nocredit_names(self):
        for name in ("CUBE_BL.bin", "CUBEx4_BL.bin", "bootloader_CUBE.bin",
                     "cube-full.bin", "recovery-key.bin", "recovery_key.h"):
            self.put("culfw/Devices/CUBe/" + name)
        self.put("culfw/Devices/CUBe/bootloader/build/prod/bootloader_CUBE.bin")
        release.collect(self.root, self.out, "CUBe", "cube_nocredit")
        self.assertEqual({p.name for p in self.out.rglob("*") if p.is_file()},
                         {"cube_nocredit.bin", "cubex4_nocredit.bin"})

    def test_compile_only_cube_bootloader_cannot_be_collected(self):
        self.put("culfw/Devices/CUBe/bootloader_CUBE.bin")
        with self.assertRaises(ValueError):
            release.collect(self.root, self.out, "CUBe/bootloader")

    def test_legacy_hm_bootloader_parent_and_local_outputs_are_supported(self):
        for location in ("CUL-HM-CFG", "CUL-HM-CFG/bootloader"):
            with self.subTest(location=location):
                path = self.put(f"culfw/Devices/{location}/bootloader_HM_CFG.bin")
                release.collect(self.root, self.out, "CUL-HM-CFG/bootloader")
                self.assertTrue((self.out / path.relative_to(self.root)).is_file())
                path.unlink()

    def test_missing_expected_app_and_unknown_device_fail(self):
        for device in ("CUBe", "../CUBe", "new-board"):
            with self.subTest(device=device), self.assertRaises((ValueError, FileNotFoundError)):
                release.collect(self.root, self.out, device)

    def test_other_board_and_platformio_artifacts_are_preserved(self):
        fixtures = {
            "CUL": ("CUL_V3_433MHZ.hex", "CUL_V3_DUDETTE_868MHZ.hex"),
            "I2CCUL": ("I2CCUL868-hw.hex", "I2CCUL433-0x73.hex"),
            "MapleCUN": ("MapleCUNx4_W5100_BL.bin", "MapleCUNx4_W5500_BL.hex"),
            "SHC": ("shcCUL868.hex", "shcCUL868.bin"),
        }
        for device, names in fixtures.items():
            for name in names:
                path = self.put(f"culfw/Devices/{device}/{name}")
                release.collect(self.root, self.out, device)
                self.assertEqual((self.out / path.relative_to(self.root)).read_bytes(),
                                 b"public fixture")
        self.put("binaries/CUL_V3.hex")
        self.put("binaries/manifest.json", b"{}")
        self.put("binaries/recovery-key.bin")
        self.put("binaries/unreviewed-board.bin")
        release.collect(self.root, self.out, "platformio")
        self.assertEqual({p.name for p in (self.out / "platformio").iterdir()},
                         {"CUL_V3.hex", "manifest.json"})

    def test_package_validates_allowlist_and_includes_local_signing_tools(self):
        self.apps()
        release.sign_cube_updates(self.root, self.out, self.private)
        for path in release.DOCUMENTS:
            self.put(path)
        archive = self.root / "release.zip"
        release.package(self.root, self.out, archive)
        with zipfile.ZipFile(archive) as result:
            self.assertIn("culfw/Devices/CUBe/RECOVERY.md", result.namelist())
            self.assertIn("culfw/Devices/CUBe/recovery_tool.py", result.namelist())
            self.assertIn("culfw/Devices/CUBe/bootloader/recovery-public-key.pem", result.namelist())
            self.assertIn("culfw/Devices/CUBe/requirements.txt", result.namelist())
            self.assertIn("culfw/Devices/CUBe/CUBE_RECOVERY.uf2", result.namelist())
            self.assertIn("SHA256SUMS", result.namelist())
            checksums = result.read("SHA256SUMS").decode("ascii")
            for name in result.namelist():
                if name != "SHA256SUMS":
                    self.assertIn(hashlib.sha256(result.read(name)).hexdigest()
                                  + "  ./" + name + "\n", checksums)
        for forbidden in ("bootloader_CUBE.bin", "recovery-key.bin", "cube-full.bin",
                          "recovery_key.h", "recovery-signing-key.pem", "CUBEx4_RECOVERY.uf2",
                          "../custom_components/demo/__init__.py"):
            path = self.put("firmware/culfw/Devices/CUBe/" + forbidden)
            with self.subTest(forbidden=forbidden), self.assertRaises(ValueError):
                release.package(self.root, self.out, archive)
            path.unlink()

    def image(self):
        data = bytearray(256)
        struct.pack_into("<I", data, 4, 0xE59FF06C)
        struct.pack_into("<I", data, 0x78, 0x110080)
        return bytes(data)

    def apps(self):
        for name in ("CUBE_BL.bin", "cube_nocredit.bin", "CUBEx4_BL.bin"):
            self.put(Path("firmware") / release.CUBE / name, self.image())

    def test_signing_requires_matching_key_before_writing(self):
        self.apps()
        wrong = ec.generate_private_key(ec.SECP256R1()).private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
            serialization.NoEncryption())
        for key in (None, b"", b"malformed secret", wrong):
            with self.subTest(key_present=bool(key)), self.assertRaises(ValueError) as error:
                release.sign_cube_updates(self.root, self.out, key)
            self.assertNotIn("malformed secret", str(error.exception))
            self.assertFalse(list(self.out.rglob("*.uf2")))

    def test_signs_both_validated_cube_apps_and_exports_no_private_material(self):
        self.apps()
        release.sign_cube_updates(self.root, self.out, self.private)
        self.assertEqual({p.name for p in self.out.rglob("*.uf2")},
                         {"CUBE_RECOVERY.uf2", "cube_nocredit.uf2"})
        tool = release.recovery_tool(self.root)
        for name in ("CUBE_RECOVERY.uf2", "cube_nocredit.uf2"):
            self.assertEqual(tool.verify((self.out / release.CUBE / name).read_bytes(),
                                         self.public), self.image())
        for path in self.out.rglob("*"):
            if path.is_file():
                self.assertNotIn(self.private, path.read_bytes())
                self.assertNotIn(self.scalar, path.read_bytes())
                self.assertNotIn(b"PRIVATE KEY", path.read_bytes())

    def test_missing_or_invalid_second_app_writes_no_signed_output(self):
        self.apps()
        second = self.out / release.CUBE / "cube_nocredit.bin"
        for invalid in (None, b"invalid app"):
            if invalid is None:
                second.unlink()
            else:
                second.write_bytes(invalid)
            with self.assertRaises((ValueError, FileNotFoundError)):
                release.sign_cube_updates(self.root, self.out, self.private)
            self.assertFalse(list(self.out.rglob("*.uf2")))

    def test_package_rejects_tampered_signed_update(self):
        self.apps()
        release.sign_cube_updates(self.root, self.out, self.private)
        target = self.out / release.CUBE / "CUBE_RECOVERY.uf2"
        target.write_bytes(b"corrupt")
        with self.assertRaises(ValueError):
            release.package(self.root, self.out, self.root / "release.zip")
        self.assertFalse((self.root / "release.zip").exists())

    def test_package_never_exports_a_private_key_from_public_key_path(self):
        self.out.mkdir()
        self.put(release.PUBLIC_KEY, self.private)
        with self.assertRaisesRegex(ValueError, "must be public"):
            release.package(self.root, self.out, self.root / "release.zip")
        self.assertEqual(list(self.out.iterdir()), [])

    def test_signing_rejects_mismatched_firmware_public_header(self):
        self.apps()
        self.put(release.PUBLIC_HEADER, b'{"CUBEPUB4",{0x00}};')
        with self.assertRaises(ValueError):
            release.sign_cube_updates(self.root, self.out, self.private)
        self.assertFalse(list(self.out.rglob("*.uf2")))

    def test_package_requires_both_signatures_for_cube_release(self):
        self.apps()
        with self.assertRaises(FileNotFoundError):
            release.package(self.root, self.out, self.root / "release.zip")
        self.assertFalse((self.root / "release.zip").exists())

    def test_package_rejects_signed_update_for_a_different_application(self):
        self.apps()
        release.sign_cube_updates(self.root, self.out, self.private)
        (self.out / release.CUBE / "CUBE_BL.bin").write_bytes(self.image() + b"changed")
        with self.assertRaises(ValueError):
            release.package(self.root, self.out, self.root / "release.zip")
        self.assertFalse((self.root / "release.zip").exists())

    def test_ci_secret_is_scoped_to_tag_release_sign_step(self):
        workflow = (Path(__file__).parents[2] / ".github/workflows/build_firmware.yml").read_text()
        builds, release_job = workflow.split("\n  release:\n")
        self.assertNotIn("CUBE_SIGNING_KEY_PEM", builds)
        self.assertIn("environment: firmware-release", release_job)
        self.assertIn("if: startsWith(github.ref, 'refs/tags/')", release_job)
        self.assertEqual(release_job.count("secrets.CUBE_SIGNING_KEY_PEM"), 1)
        sign = release_job.split("- name: Sign Cube recovery updates", 1)[1].split("- name:", 1)[0]
        self.assertIn("CUBE_SIGNING_KEY_PEM: ${{ secrets.CUBE_SIGNING_KEY_PEM }}", sign)
        self.assertIn("release_artifacts.py sign-cube", sign)
        self.assertLess(release_job.index("pip install"), release_job.index("secrets.CUBE_SIGNING_KEY_PEM"))

    def test_compile_uses_public_files_without_generating_any_secret(self):
        before = {p.relative_to(self.root): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}
        calls = []
        release.check_cube_bootloader(self.root, run_make=lambda command, **kw: calls.append(command))
        self.assertEqual(len(calls), 1)
        self.assertIn("all", calls[0])
        self.assertEqual(before, {p.relative_to(self.root): p.read_bytes() for p in self.root.rglob("*") if p.is_file()})

    def test_compile_refuses_missing_public_key(self):
        (self.root / release.CUBE / "bootloader/recovery_public_key.h").unlink()
        with self.assertRaises((ValueError, FileNotFoundError)):
            release.check_cube_bootloader(self.root, run_make=lambda *a, **k: self.fail("compiled"))

    def test_compile_refuses_existing_key_material_without_reading_or_overwriting(self):
        for name in ("recovery_key.h", "recovery-key.bin", "recovery-signing-key.pem", "recovery_local.mk", "Makefile.local"):
            path = self.put("culfw/Devices/CUBe/bootloader/" + name)
            with self.subTest(name=name), self.assertRaises(ValueError):
                release.check_cube_bootloader(self.root)
            self.assertEqual(path.read_bytes(), b"public fixture")
            path.unlink()


if __name__ == "__main__":
    unittest.main()
