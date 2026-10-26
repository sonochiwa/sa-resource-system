"""Native FX projects are copied unchanged by convert-data."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest

CONVERTER = Path(os.environ.get('RS_TEST_CONVERTER',
    str(Path(__file__).resolve().parents[1] / 'build/ResourceConverter.exe')))


class EffectsConversionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.game = Path(self.temp.name) / 'own game'
        self.out = Path(self.temp.name) / 'output'
        (self.game / 'models').mkdir(parents=True)
        (self.game / 'data').mkdir()
        for name in ['default.dat', 'gta.dat']:
            (self.game / 'data' / name).write_bytes(b'# own empty level\r\n')
        for name in ['gta3.img', 'gta_int.img']:
            (self.game / 'models' / name).write_bytes(b'VER2\0\0\0\0')

    def run_conversion(self):
        return subprocess.run([str(CONVERTER), 'convert-data', str(self.game), str(self.out)],
                              capture_output=True, text=True, encoding='utf-8', errors='replace')

    def test_preserves_bytes_and_does_not_remove_original(self):
        source = self.game / 'models/effects.fxp'
        contents = b'FX_PROJECT_DATA:\r\n# own test fixture\r\n\x80\xff\r\n'
        source.write_bytes(contents)
        result = self.run_conversion()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.out / 'data/effects.fxp').read_bytes(), contents)
        self.assertEqual(source.read_bytes(), contents)

    def test_missing_input_fails_and_preserves_previous_output(self):
        previous = self.out / 'data/effects.fxp'
        previous.parent.mkdir(parents=True)
        previous.write_bytes(b'previous complete project')
        result = self.run_conversion()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('effects.fxp', result.stdout)
        self.assertEqual(previous.read_bytes(), b'previous complete project')


if __name__ == '__main__':
    unittest.main()
