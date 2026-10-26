"""Native data and FX projects are copied unchanged by convert-data."""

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

    def test_copies_nested_native_data_without_converted_or_desktop_files(self):
        (self.game / 'models/effects.fxp').write_bytes(b'own FX')
        files = {'handling.cfg': b'own handling\r\n\x80',
                 'Decision/allowed/test.ped': b'own decision\r\n',
                 'script/main.scm': b'\0\xffown script',
                 'fonts.dat': b'own font widths\r\n'}
        for name, data in files.items():
            path = self.game / 'data' / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        for name in ['unused.ide', 'unused.ipl', 'carmods.dat', 'Thumbs.db', 'desktop.ini']:
            (self.game / 'data' / name).write_bytes(b'excluded fixture')
        result = self.run_conversion()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for name, data in files.items():
            self.assertEqual((self.out / 'data' / name).read_bytes(), data)
            self.assertEqual((self.game / 'data' / name).read_bytes(), data)
        for name in ['unused.ide', 'unused.ipl', 'carmods.dat', 'default.dat', 'gta.dat',
                     'Thumbs.db', 'desktop.ini']:
            self.assertFalse((self.out / 'data' / name).exists())

    def test_output_cannot_overlap_source_data(self):
        (self.game / 'models/effects.fxp').write_bytes(b'own FX')
        source = self.game / 'data/fonts.dat'
        source.write_bytes(b'own font widths')
        for destination in [self.game, self.game / 'data/nested']:
            self.out = destination
            result = self.run_conversion()
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('outside the input data tree', result.stdout)
            self.assertEqual(source.read_bytes(), b'own font widths')
            self.assertFalse((self.game / 'data/effects.fxp').exists())
            self.assertFalse((self.game / 'data/nested').exists())


if __name__ == '__main__':
    unittest.main()
