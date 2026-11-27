import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from stage_release import stage


class StageReleaseTests(unittest.TestCase):
    def archive(self, root, omit=None, invalid=False):
        path = root / 'release.zip'
        with ZipFile(path, 'w') as archive:
            for name in ('bootloader_CUBE.bin', 'CUBE_BL.bin', 'CUBEx4_BL.bin'):
                if name != omit:
                    data = bytes(64) if invalid else bytes([0x78, 0, 0x9f, 0xe5]) + bytes(60)
                    archive.writestr(f'culfw/Devices/CUBe/{name}', data)
            archive.writestr('../outside.txt', 'must not be extracted')
        return path

    def test_extracts_only_cube_images_and_records_checksums(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            stage(self.archive(root), root / 'out', 'v1/test')
            manifest = json.loads((root / 'out/release.json').read_text())
            self.assertEqual(manifest['tag'], 'v1/test')
            self.assertTrue(manifest['url'].endswith('v1%2Ftest'))
            self.assertEqual(len(list((root / 'out').iterdir())), 4)
            self.assertFalse((root / 'outside.txt').exists())
            for name, entry in manifest['files'].items():
                data = (root / 'out' / name).read_bytes()
                self.assertEqual(entry['sha256'], hashlib.sha256(data).hexdigest())
                self.assertEqual(entry['size'], len(data))

    def test_missing_or_invalid_images_fail_before_staging(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            for options in ({'omit': 'CUBE_BL.bin'}, {'invalid': True}):
                with self.assertRaises(ValueError):
                    stage(self.archive(root, **options), root / 'out', 'test')
                self.assertFalse((root / 'out').exists())


if __name__ == '__main__':
    unittest.main()
