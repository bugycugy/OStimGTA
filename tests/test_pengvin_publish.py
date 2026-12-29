"""Run after package_pengvin.sh against its real archive."""
import json
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
DIST = ROOT / 'dist/pengvin'


class PublishTest(unittest.TestCase):
    def test_release_gate(self):
        catalog = json.loads((DIST / 'catalog.json').read_text())
        release = catalog['mods'][0]['prebuilt']
        with tempfile.TemporaryDirectory() as folder:
            path = pathlib.Path(folder) / 'catalog.json'
            def check():
                path.write_text(json.dumps(catalog))
                return subprocess.run(['python3', str(ROOT / 'tools/verify_pengvin_release.py'),
                    str(path), str(DIST), release['repo'], catalog['branch']], capture_output=True)
            result = check()
            self.assertEqual(result.returncode, 0, result.stderr)
            for key, value in [('sha256', '0' * 64), ('asset', '../wrong'), ('size', 0), ('tag', 'vwrong')]:
                original = release[key]
                release[key] = value
                self.assertNotEqual(check().returncode, 0, key)
                release[key] = original


if __name__ == '__main__':
    unittest.main()
