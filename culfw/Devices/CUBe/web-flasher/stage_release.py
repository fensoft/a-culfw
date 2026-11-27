"""Extract only Cube images from a downloaded GitHub release for static hosting."""
import argparse
import hashlib
import json
from pathlib import Path
from urllib.parse import quote
from zipfile import ZipFile


def stage(archive, output, tag):
    names = ('bootloader_CUBE.bin', 'CUBE_BL.bin', 'CUBEx4_BL.bin')
    images = {}
    with ZipFile(archive) as release:
        for name in names:
            path = f'culfw/Devices/CUBe/{name}'
            entries = [item for item in release.infolist() if item.filename == path]
            if len(entries) != 1:
                raise ValueError(f'Release must contain exactly one {path}')
            limit = 16384 if name == names[0] else 524288 - 16384
            if not 32 <= entries[0].file_size <= limit:
                raise ValueError(f'Invalid size for {name}')
            data = release.read(entries[0])  # zipfile also checks the ZIP CRC.
            if data[3] not in (0xE5, 0xEA):
                raise ValueError(f'Invalid ARM startup instruction in {name}')
            images[name] = data
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    manifest = {'tag': tag, 'url': f'https://github.com/fensoft/a-culfw/releases/tag/{quote(tag, safe="")}', 'files': {}}
    for name, data in images.items():
        (output / name).write_bytes(data)
        manifest['files'][name] = {'size': len(data), 'sha256': hashlib.sha256(data).hexdigest()}
    (output / 'release.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('--output', type=Path, default=Path('firmware'))
    parser.add_argument('--tag', required=True)
    args = parser.parse_args()
    stage(args.archive, args.output, args.tag)
