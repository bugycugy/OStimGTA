"""Validate the release handoff before uploading or updating the public catalog."""
import hashlib
import json
from pathlib import Path
import re
import sys

catalog, folder, repo, branch = sys.argv[1:]
data = json.loads(Path(catalog).read_text())
item, = data['mods']
release = item['prebuilt']
version = item['version']
if not re.fullmatch(r'[0-9]+(?:\.[0-9]+)+-pengvin\.[0-9]+', version):
    sys.exit('Invalid package version')
asset = f'OStimGTA-{version}-linux-x86_64.tar.gz'
if (data['schema_version'] != 1 or data['branch'] != branch or item['id'] != 'ostimgta'
        or item['library'] != 'libostimgta.so' or release['repo'] != repo
        or release['tag'] != 'v' + version or release['asset'] != asset or 'url' in release):
    sys.exit('Unexpected package coordinates')
archive = Path(folder) / asset
with archive.open('rb') as stream:
    digest = hashlib.file_digest(stream, 'sha256').hexdigest()
if digest != release['sha256'] or not 0 < archive.stat().st_size == release['size'] < 256 << 20:
    sys.exit('Archive size or SHA-256 mismatch')
print(f'{asset}: {digest}')
