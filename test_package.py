"""Verify the exact contents of both Windows release ZIPs."""
import hashlib
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

import package


class PackageTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def extract(self, with_pack):
        folder = package.build(self.root, with_pack)
        expected = {"GhostRunSA.asi", "GhostRunPack.exe", "INSTALL.txt", "README.md",
                    "GhostRunLAN.example.ini", "GhostRunSA.example.ini"}
        if with_pack:
            expected.update({"V1.grpack", "SideMissions.grpack", "RaceStarts.grpack"})
        with zipfile.ZipFile(folder.with_suffix(".zip")) as archive:
            self.assertEqual(set(archive.namelist()),
                             {f"{folder.name}/{n}" for n in expected | {"SHA256SUMS.txt"}})
            archive.extractall(self.root / "Downloaded [ZIP]")
        path = self.root / "Downloaded [ZIP]" / folder.name
        self.assertEqual((path / "GhostRunPack.exe").read_bytes(),
                         (package.HERE / "build/Release/GhostRunPack.exe").read_bytes())
        self.assertEqual((path / "README.md").read_bytes(), (package.HERE / "games/gta-sa/README.md").read_bytes())
        sums = (path / "SHA256SUMS.txt").read_text().splitlines()
        self.assertEqual(len(sums), len(expected))
        for line in sums:
            digest, name = line.split(" *")
            expected.remove(name)
            self.assertEqual(digest, hashlib.sha256((path / name).read_bytes()).hexdigest().upper())
        return path

    def test_release_archives(self):
        for with_pack in (True, False):
            with self.subTest(with_pack=with_pack):
                folder = self.extract(with_pack)
                if with_pack:
                    side = folder / "SideMissions.grpack"
                    subprocess.run([folder / "GhostRunPack.exe", "--check", side], check=True)
                    package.verify_pack(side.read_bytes(), side=True)
                    practice = folder / "RaceStarts.grpack"
                    subprocess.run([folder / "GhostRunPack.exe", "--check", practice], check=True)
                    starts = practice.read_bytes()
                    self.assertEqual(starts[:12], b"GRPACK1\0\x04\0\0\0")
                    # Preserve the tested race and mountain saves even if V1 changes again.
                    offset = 44 + 4 * 80
                    for expected in (
                        "6f86cde458ccf5408182c1bb32dad96d14430144764f206e43f560faac01e08f",
                        "07a885c1a206bda9a16f19682286fa38fe41e6d158d5b8790ac018bee56e85cd",
                    ):
                        save = starts[offset:offset + package.SAVE]
                        self.assertEqual(hashlib.sha256(save).hexdigest(), expected)
                        offset += package.SAVE
                    data = bytearray((folder / "V1.grpack").read_bytes())
                    package.verify_pack(data)
                    data[44 + 80 * 85 + package.SAVE + 8] ^= 1
                    with self.assertRaises(ValueError):
                        package.verify_pack(data)
                guide = (folder / "INSTALL.txt").read_text(encoding="utf-8")
                self.assertEqual("RaceStarts.grpack" in guide, with_pack)
                self.assertEqual("SideMissions.grpack" in guide, with_pack)
                self.assertNotRegex(guide.lower(), r"powershell|\.ps1")
                self.assertIn("GhostRunPack.exe", guide)
                digest = package.sha256((folder / "GhostRunSA.asi").read_bytes())
                self.assertIn(digest, guide)
                build = f"p{package.protocol()}-{digest[:8]}"
                self.assertIn(build, folder.name)
                self.assertEqual(guide.splitlines()[0], f"GhostRunSA {package.version()}  {build}")


if __name__ == "__main__":
    unittest.main()
