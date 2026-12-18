"""Exercise the release ZIPs against temporary Windows game directories."""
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
        self.game = self.root / "Test game [US]"
        self.game.mkdir()
        self.asi = self.game / "GhostRunSA.asi"
        self.pack = self.game / "GhostRunSA.v1"
        (self.game / "gta_sa.exe").write_bytes(b"placeholder for installer test")
        for name in ("GhostRunSA.ini", "GhostRunLAN.ini", "GhostRunRoomCode.txt"):
            (self.game / name).write_bytes(b"private")

    def extract(self, with_pack):
        folder = package.build(self.root, with_pack)
        expected = {"GhostRunSA.asi", "INSTALL.txt", "install.ps1", "rollback.ps1",
                    "GhostRunLAN.example.ini", "GhostRunSA.example.ini"}
        if with_pack:
            expected.add("GhostRunSA.v1")
        with zipfile.ZipFile(folder.with_suffix(".zip")) as archive:
            self.assertEqual(set(archive.namelist()),
                             {f"{folder.name}/{n}" for n in expected | {"SHA256SUMS.txt"}})
            archive.extractall(self.root / "Downloaded [ZIP]")
        path = self.root / "Downloaded [ZIP]" / folder.name
        sums = (path / "SHA256SUMS.txt").read_text().splitlines()
        self.assertEqual(len(sums), len(expected))
        for line in sums:
            digest, name = line.split(" *")
            expected.remove(name)
            self.assertEqual(digest, hashlib.sha256((path / name).read_bytes()).hexdigest().upper())
        return path

    def script(self, folder, script="install", error=None):
        result = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive",
                                 "-ExecutionPolicy", "Bypass", "-File",
                                 str(folder / (script + ".ps1")), "-GameDir", str(self.game)],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
        self.assertEqual(result.returncode == 0, error is None, result.stdout)
        if error:
            self.assertIn(error, result.stdout)
        for name in ("GhostRunSA.ini", "GhostRunLAN.ini", "GhostRunRoomCode.txt"):
            self.assertEqual((self.game / name).read_bytes(), b"private")

    def test_clean_install_upgrade_and_rollback(self):
        full = self.extract(True)
        self.script(full)
        self.assertEqual(self.asi.read_bytes(), (full / self.asi.name).read_bytes())
        pack = self.pack.read_bytes()
        package.verify_pack(pack)
        self.script(full)
        self.assertFalse(list(self.game.glob("*.bak")))
        self.asi.write_bytes(b"old plugin")
        self.pack.write_bytes(b"old pack")
        self.script(full)
        self.script(full, "rollback")
        self.assertEqual(self.asi.read_bytes(), b"old plugin")
        self.assertEqual(self.pack.read_bytes(), b"old pack")
        self.pack.write_bytes(pack)
        small = self.extract(False)
        (small / self.pack.name).write_bytes(b"unlisted pack")
        self.script(small)
        self.assertEqual(self.pack.read_bytes(), pack)
        self.script(small, "rollback")
        self.assertEqual(self.asi.read_bytes(), b"old plugin")
        self.assertEqual(self.pack.read_bytes(), pack)

    def test_corruption_stops_before_copy(self):
        small = self.extract(False)
        asi = small / self.asi.name
        original = asi.read_bytes()
        asi.write_bytes(b"broken")
        self.script(small, error=b"is corrupt")
        self.assertFalse(self.asi.exists())
        asi.write_bytes(original)
        (small / "SHA256SUMS.txt").write_bytes(b"")
        self.script(small, error=b"Missing checksum")
        self.assertFalse(self.asi.exists())


if __name__ == "__main__":
    unittest.main()
