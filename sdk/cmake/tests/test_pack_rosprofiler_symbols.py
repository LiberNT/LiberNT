#!/usr/bin/env python3
#
# PROJECT:     LiberNT build tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run the profiler symbol packing script as the image build does
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
#
"""Run with Python's unittest runner; requires CMake."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'pack_rosprofiler_symbols.cmake'
CMAKE = shutil.which('cmake')


@unittest.skipUnless(CMAKE, 'CMake is required')
class PackRosprofilerSymbolsTests(unittest.TestCase):
    def run_script(self, output_dir, preinstall_list):
        return subprocess.run(
            [CMAKE, f'-DOUTPUT_DIR={output_dir}', f'-DPREINSTALL_LIST={preinstall_list}',
             '-DIMAGE_SIZE_MB=64', '-DRESERVE_MB=8', '-DMAX_SYMBOL_MB=16',
             '-DPACKAGE_PDBS=OFF', '-P', str(SCRIPT)],
            capture_output=True, text=True)

    def test_rebuild_keeps_manifest_and_removes_stale_files(self):
        with tempfile.TemporaryDirectory() as temp:
            output_dir = Path(temp) / 'symbols'
            preinstall_list = Path(temp) / 'preinstall.txt'
            preinstall_list.write_text('')
            first = self.run_script(output_dir, preinstall_list)
            self.assertEqual(first.returncode, 0, first.stderr)
            manifest = output_dir / 'rosprofiler-symbols.txt'
            self.assertTrue(manifest.is_file())
            expected = manifest.read_text()
            (output_dir / 'stale.pdb').write_text('stale')

            second = self.run_script(output_dir, preinstall_list)
            self.assertEqual(second.returncode, 0, second.stderr)
            self.assertEqual(manifest.read_text(), expected)
            self.assertFalse((output_dir / 'stale.pdb').exists())

    def test_utf8_and_semicolon_preinstall_paths(self):
        with tempfile.TemporaryDirectory() as temp:
            utf8_dir = Path(temp) / '文档' / '测试'
            utf8_dir.mkdir(parents=True)
            payload_a = utf8_dir / 'payload.bin'
            payload_b = utf8_dir / 'part;one.bin'
            payload_a.write_bytes(b'A' * 8192)
            payload_b.write_bytes(b'B' * 4096)

            output_dir = Path(temp) / 'symbols'
            preinstall_list = Path(temp) / 'preinstall.txt'
            preinstall_list.write_text(
                f'reactos/system32/a.bin={payload_a}\r\n'
                f'\r\n'
                f'reactos/system32/b;1.bin={payload_b}\n',
                encoding='utf-8',
            )
            result = self.run_script(output_dir, preinstall_list)
            self.assertEqual(result.returncode, 0, result.stderr)
            manifest_text = (output_dir / 'rosprofiler-symbols.txt').read_text(encoding='utf-8')
            self.assertIn('estimated_base_payload_bytes=12288\n', manifest_text)


if __name__ == '__main__':
    unittest.main()
