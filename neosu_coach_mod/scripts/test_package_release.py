"""Unit tests for the GitHub Release package assets."""

from __future__ import annotations

import hashlib
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import package_release


class PackageReleaseTests(unittest.TestCase):
    def test_metadata_matches_updater_and_zip_contains_portable_layout(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            dist = root / "dist"
            (dist / "bin").mkdir(parents=True)
            (dist / "bin" / "neomod.exe").write_bytes(b"test executable")
            (dist / "bin" / "neomod.pdb").write_bytes(b"large debug symbols")
            (dist / "neomod_gamma.exe").write_bytes(b"test helper executable")
            (dist / "cfg").mkdir()
            (dist / "cfg" / "underride.cfg").write_text(
                "osu_folder D:/local/path\nname Local User\n", encoding="utf-8"
            )
            output = root / "release"

            zip_path, version_path, digest = package_release.package_release(
                dist=dist,
                output_dir=output,
                version="1.24",
                build_timestamp="1797465600",
                package_name="neomod",
                os_name="win-x64",
            )

            expected_hash = hashlib.sha256(zip_path.read_bytes()).hexdigest()
            self.assertEqual(zip_path.name, "DesgracadaoOsu-win64.zip")
            self.assertEqual(version_path.name, "latest-version-win-x64.txt")
            self.assertEqual(digest, expected_hash)
            self.assertEqual(
                version_path.read_text(encoding="ascii"),
                f"1.24\n1797465600\n{expected_hash}\n\n",
            )

            fields = version_path.read_text(encoding="ascii").splitlines()
            self.assertEqual(len(fields), 4)
            self.assertAlmostEqual(float(fields[0]), 1.24)
            self.assertEqual(int(fields[1], 10), 1797465600)
            self.assertEqual(fields[2], expected_hash)
            self.assertEqual(fields[3], "")

            with zipfile.ZipFile(zip_path) as archive:
                names = set(archive.namelist())
                self.assertIn("neomod/bin/neomod.exe", names)
                self.assertNotIn("neomod/bin/neomod.pdb", names)
                self.assertIn("neomod/neomod_gamma.exe", names)
                self.assertIn("neomod/cfg/underride.cfg", names)
                self.assertEqual(
                    archive.read("neomod/cfg/underride.cfg").decode("utf-8"),
                    package_release.PORTABLE_UNDERRIDE,
                )
                self.assertNotIn("D:/local/path", archive.read("neomod/cfg/underride.cfg").decode("utf-8"))

            # Packaging must not rewrite the build tree's original config.
            self.assertIn("D:/local/path", (dist / "cfg" / "underride.cfg").read_text(encoding="utf-8"))

    def test_rejects_timestamp_outside_uint64(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            dist = root / "dist"
            dist.mkdir()
            with self.assertRaisesRegex(ValueError, "uint64"):
                package_release.package_release(
                    dist,
                    root / "release",
                    "1.0",
                    str(1 << 64),
                )


if __name__ == "__main__":
    unittest.main()
