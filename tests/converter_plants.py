"""CLI plant selection must fail explicitly instead of verifying nothing."""

import subprocess
import tempfile
import unittest
from pathlib import Path

CONVERTER = Path(__file__).resolve().parents[1] / 'build/ResourceConverter.exe'


class PlantCommandTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.game = Path(self.temp.name) / 'own game fixture'
        self.game.mkdir()
        self.out = Path(self.temp.name) / 'output'
        self.out.mkdir()

    def run_command(self, command='verify', selection='plants'):
        return subprocess.run([str(CONVERTER), command, str(self.game), str(self.out),
                               '--asset', selection], capture_output=True, text=True)

    def test_missing_grass_directory_is_not_success(self):
        result = self.run_command()
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn('cannot enumerate grass models', result.stdout)

    def test_empty_grass_directory_is_not_success(self):
        (self.game / 'models/grass').mkdir(parents=True)
        result = self.run_command()
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn('no plant models selected', result.stdout)

    def test_unknown_explicit_name_is_not_success(self):
        (self.game / 'models/grass').mkdir(parents=True)
        (self.game / 'models/grass/other.dff').write_bytes(b'own invalid fixture')
        result = self.run_command(selection='plants/missing')
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn('plant model missing has no models/grass DFF', result.stdout)

    def test_conversion_uses_the_same_explicit_selection_check(self):
        (self.game / 'models/grass').mkdir(parents=True)
        result = self.run_command(command='convert', selection='plants/missing')
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn('plant model missing has no models/grass DFF', result.stdout)
        self.assertFalse(list(self.out.iterdir()))

    def test_existing_name_proceeds_to_texture_dependency_check(self):
        (self.game / 'models/grass').mkdir(parents=True)
        (self.game / 'models/grass/own.dff').write_bytes(b'own invalid fixture')
        result = self.run_command(selection='plants/own')
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn('plant1.txd', result.stdout)
        self.assertNotIn('no plant models selected', result.stdout)


if __name__ == '__main__':
    unittest.main()
