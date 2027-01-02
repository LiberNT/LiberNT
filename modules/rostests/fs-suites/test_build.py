"""Validate the package without starting a guest or downloading dependencies."""
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import build


class BuildTests(unittest.TestCase):
    def test_pins(self):
        for _, revision in build.MANIFEST["sources"].values():
            self.assertRegex(revision, r"^[a-f0-9]{40}$")
        for _, digest in build.MANIFEST["downloads"].values():
            self.assertRegex(digest, r"^[a-f0-9]{64}$")

    def test_changed_cached_archive(self):
        with tempfile.TemporaryDirectory(dir=build.ROOT) as directory:
            cache = Path(directory)
            (cache / "tests.zip").write_bytes(b"damaged")
            with patch("build.urllib.request.urlretrieve") as fetch:
                with self.assertRaisesRegex(ValueError, "Checksum mismatch"):
                    build.acquire(cache)
                fetch.assert_not_called()

    def test_bad_download_never_published(self):
        def download(url, path):
            path.write_bytes(b"wrong archive")
        with tempfile.TemporaryDirectory(dir=build.ROOT) as directory:
            cache = Path(directory)
            with patch("build.urllib.request.urlretrieve", side_effect=download):
                with self.assertRaisesRegex(ValueError, "Checksum mismatch"):
                    build.acquire(cache)
            self.assertFalse((cache / "tests.zip").exists())

    @unittest.skipUnless((build.ROOT / "dist/fs-suites.zip").is_file(), "build with --zip")
    def test_local_zip(self):
        with zipfile.ZipFile(build.ROOT / "dist/fs-suites.zip") as archive:
            paths = archive.namelist()
            self.assertEqual(len(paths), len({name.casefold() for name in paths}))
            hashes = json.loads(archive.read("fs-suites/hashes.json"))
            for filename in ["python.exe", "winfsp-x64.dll", "winfsp-tests-x64.exe",
                             "fsx.exe", "winfstest.exe", "run.cmd", "runner.py", "replace.py",
                             "compare.py", "Python-LICENSE.txt", "WinFsp-LICENSE.txt"]:
                self.assertIn(filename, hashes)
            for name, digest in hashes.items():
                self.assertEqual(hashlib.sha256(archive.read("fs-suites/" + name)).hexdigest(),
                                 digest, name)
