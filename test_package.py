"""Verify both Windows release ZIPs and the separate pack tool."""
import hashlib
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

import package


TOOL = package.HERE / "build/Release/GhostRunPack.exe"


class PackageTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def extract(self, with_pack):
        folder = package.build(self.root, with_pack)
        expected = {"GhostRunSA.asi", "INSTALL.txt", "README.md",
                    "GhostRunLAN.example.ini", "GhostRunSA.example.ini", "RELEASE_NOTES.md"}
        if with_pack:
            expected.update({"V1.grpack", "SideMissions.grpack", "RaceStarts.grpack"})
        with zipfile.ZipFile(folder.with_suffix(".zip")) as archive:
            self.assertEqual(set(archive.namelist()),
                             {f"{folder.name}/{n}" for n in expected | {"SHA256SUMS.txt"}})
            archive.extractall(self.root / "Downloaded [ZIP]")
        path = self.root / "Downloaded [ZIP]" / folder.name
        self.assertFalse([f for f in path.iterdir() if f.suffix.lower() == ".exe"])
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
                    subprocess.run([TOOL, "--check", side], check=True)
                    package.verify_pack(side.read_bytes(), side=True)
                    practice = folder / "RaceStarts.grpack"
                    subprocess.run([TOOL, "--check", practice], check=True)
                    starts = practice.read_bytes()
                    self.assertEqual(starts[:12], b"GRPACK1\0\x07\0\0\0")
                    package.verify_practice(starts)
                    self.assertEqual(starts, (package.HERE / "build/RaceStarts.grpack").read_bytes())
                    data = bytearray((folder / "V1.grpack").read_bytes())
                    package.verify_pack(data)
                    data[44 + 80 * 89 + package.SAVE + 8] ^= 1
                    with self.assertRaises(ValueError):
                        package.verify_pack(data)
                notes = (folder / "RELEASE_NOTES.md").read_text(encoding="utf-8")
                heading = f"# GhostRunSA {package.version()} |"
                self.assertTrue(notes.startswith(heading))
                self.assertEqual(notes.count(heading), 1)
                self.assertTrue(notes.splitlines()[2].startswith(f"**Protocol {package.protocol()} |"))
                guide = (folder / "INSTALL.txt").read_text(encoding="utf-8")
                self.assertEqual("RaceStarts.grpack" in guide, with_pack)
                self.assertEqual("SideMissions.grpack" in guide, with_pack)
                self.assertNotRegex(guide.lower(), r"powershell|\.ps1")
                self.assertIn("GhostRunPack.exe is a separate, optional download", guide)
                digest = package.sha256((folder / "GhostRunSA.asi").read_bytes())
                self.assertIn(digest, guide)
                build = f"p{package.protocol()}-{digest[:8]}"
                self.assertIn(build, folder.name)
                self.assertEqual(guide.splitlines()[0], f"GhostRunSA {package.version()}  {build}")

    def test_one_run_makes_two_zips_and_the_tool_once(self):
        folders, tool = package.release_all(self.root)
        self.assertEqual(folders[1].name, folders[0].name + "-no-pack")
        self.assertEqual(len(list(self.root.glob("*.zip"))), 2)
        self.assertEqual(tool.name, "GhostRunPack.exe")
        self.assertEqual(tool.read_bytes(), TOOL.read_bytes())
        # The same tool is not offered again. A damaged copy is reported.
        self.assertIsNone(package.build_tool(self.root))
        tool.write_bytes(b"MZ")
        with self.assertRaises(ValueError):
            package.build_tool(self.root)


if __name__ == "__main__":
    unittest.main()
