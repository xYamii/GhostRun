"""Exercise the Windows tool and the shared .grpack reader in isolated folders."""
import hashlib
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

from package import HERE, SAVE

TOOL = HERE / "build/Release/GhostRunPack.exe"
REP = b"GtaSA29\0" + bytes(100000)
GRR = b"GRR1" + struct.pack("<I", 2) + b"".join(
    struct.pack("<I12fHBB", t, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0)
    for t in (0, 50)
)


def save(marker):
    data = b"BLOCK" + bytes([marker]) + bytes(SAVE - 10)
    return data + struct.pack("<I", sum(data))


class PackTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name) / "My saves"
        self.folder.mkdir()
        self.pack = Path(temp.name) / "My route.grpack"

    def tool(self, *args, ok=True):
        result = subprocess.run([TOOL, *args], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=30)
        self.assertEqual(result.returncode, 0 if ok else 1, result.stdout)

    def test_pairing_and_layout(self):
        (self.folder / "01 pair.b").write_bytes(save(1))
        (self.folder / "01 PAIR.rep").write_bytes(REP)
        (self.folder / "01 pair.grr").write_bytes(GRR)
        (self.folder / "02 solo.b").write_bytes(save(2))
        mission = self.folder / "03 Ryder"
        mission.mkdir()
        (mission / "GTASAsf1.b").write_bytes(save(3))
        (mission / "replay.rep").write_bytes(REP)
        (self.folder / "private.ini").write_bytes(b"private")
        self.tool("--build", self.folder, self.pack)
        self.tool("--check", self.pack)
        data = self.pack.read_bytes()
        self.assertEqual(data[:12], b"GRPACK1\0" + struct.pack("<I", 3))
        self.assertEqual(hashlib.sha256(data[44:284]).digest(), data[12:44])
        self.assertEqual(data[204:213], b"03 Ryder\0")
        self.assertEqual(data[284:], save(1) + REP + GRR + save(2) + save(3) + REP)
        self.tool("--build", self.folder, self.pack, ok=False)
        self.assertEqual(self.pack.read_bytes(), data)

    def test_bad_inputs_leave_no_pack(self):
        self.tool("--build", self.folder, self.pack, ok=False)
        (self.folder / "1.b").write_bytes(save(1))
        (self.folder / "2.b").write_bytes(save(2))
        for name, data in [("3.b", save(3)[:-1] + b"x"), ("3.rep", REP),
                           ("2.rep", bytes(len(REP))), ("1.grr", GRR[:-1])]:
            with self.subTest(name=name):
                path = self.folder / name
                path.write_bytes(data)
                self.tool("--build", self.folder, self.pack, ok=False)
                self.assertFalse(self.pack.exists())
                path.unlink()

    def test_corruption(self):
        (self.folder / "1.b").write_bytes(save(1))
        (self.folder / "1.rep").write_bytes(REP)
        self.tool("--build", self.folder, self.pack)
        data = self.pack.read_bytes()
        for offset in (0, 8, 12, 44, 124, len(data) - 1):
            bad = bytearray(data)
            bad[offset] ^= 1
            self.pack.write_bytes(bad)
            self.tool("--check", self.pack, ok=False)
        for bad in (data[:-1], data + b"x"):
            self.pack.write_bytes(bad)
            self.tool("--check", self.pack, ok=False)
        # A matching index digest must not excuse a bogus replay size.
        bad = bytearray(data)
        struct.pack_into("<I", bad, 84, 0xFFFFFFFF)
        bad[12:44] = hashlib.sha256(bad[44:124]).digest()
        self.pack.write_bytes(bad)
        self.tool("--check", self.pack, ok=False)

    def test_reserved_names(self):
        (self.folder / "1.b").write_bytes(save(1))
        for name in ("V1.grpack", "SideMissions.grpack"):
            target = self.pack.with_name(name)
            self.tool("--build", self.folder, target, ok=False)
            self.assertFalse(target.exists())

    @unittest.skipUnless((HERE / "build/SideMissions.grpack").is_file(), "Build the side pack first")
    def test_side_replays(self):
        from catalogue import replay_catalogue, verify_pack
        pack = HERE / "build/SideMissions.grpack"
        self.tool("--check", pack)
        data = pack.read_bytes()
        verify_pack(data, side=True)
        with self.assertRaises(ValueError):
            verify_pack(data)
        farewell = replay_catalogue()[36][1]
        offset = 44 + 13 * 80
        for number in range(87, 100):
            label, native, reference = struct.unpack_from("<40sII", data, 44 + 80 * (number - 87))
            self.assertTrue(label.startswith(f"{number} ".encode()))
            self.assertEqual((native, reference), (len(REP), 0))
            replay = data[offset + SAVE:offset + SAVE + native]
            self.assertEqual(hashlib.sha256(replay).hexdigest(), farewell)
            offset += SAVE + native
        self.assertEqual(offset, len(data))
        target = self.pack.with_name("SideMissions.grpack")
        target.write_bytes(data[:-1] + bytes([data[-1] ^ 1]))
        self.tool("--check", target, ok=False)

    def test_practice_starts(self):
        from tools.satrace.practice_pack import build_pack, verify_practice

        data = (HERE / "build/RaceStarts.grpack").read_bytes()
        verify_practice(data)
        starts = [
            ("Street and Air Races", (327.50, 2527.34, 16.78), (125, 0)),
            ("Chiliad Challenge", (-2312.14, -1652.63, 483.70), (125, 1000)),
            ("BMX Challenge", (1945.98, -1376.15, 26.60), (175, 1000)),
            ("NRG-500 Challenge", (-1692.94, 74.15, 11.50), (1000, 0)),
            ("LS Courier", (1359.53, -1750.69, 13.38), None),
            ("SF Courier", (-2593.52, 69.74, 4.34), None),
            ("LV Courier", (1891.02, 2087.51, 11.06), None),
        ]
        offset = 44 + len(starts) * 80
        for i, (name, position, skills) in enumerate(starts):
            with self.subTest(name=name):
                label, native, reference = struct.unpack_from("<40sII", data, 44 + 80 * i)
                self.assertEqual((label.rstrip(b"\0"), native, reference), (name.encode(), 0, 0))
                entry = data[offset + i * SAVE:offset + (i + 1) * SAVE]
                self.assertEqual(sum(entry[:-4]), int.from_bytes(entry[-4:], "little"))
                (self.folder / f"{name}.b").write_bytes(entry)
                players = entry.index(b"BLOCK", 322) + 5
                for actual, expected in zip(struct.unpack_from("<3f", entry, players + 20), position):
                    self.assertAlmostEqual(actual, expected, delta=0.01)
                if skills is not None:
                    self.assertEqual(struct.unpack_from("<2i", entry, 124653 + 764), skills)
                else:
                    self.assertEqual(struct.unpack_from("<3i", entry, 326 + 4 * 1992), (0, 0, 0))
                self.assertEqual(struct.unpack_from("<i", entry, 326 + 4 * 1398)[0], int(i == 0))
                self.assertEqual(struct.unpack_from("<2i", entry, 326 + 4 * 2795), (0, 0))
        build_pack(self.folder, self.pack)
        self.tool("--check", self.pack)
        self.assertEqual(self.pack.read_bytes(), data)
        for i in range(len(starts)):
            damaged = bytearray(data)
            damaged[offset + i * SAVE + 10] ^= 1
            with self.assertRaises(ValueError):
                verify_practice(damaged)
        (self.folder / "BMX Challenge.b").write_bytes(save(1))
        with self.assertRaises(ValueError):
            build_pack(self.folder, self.folder / "wrong.grpack")

    @unittest.skipUnless((HERE / "build/V1.grpack").is_file(), "Build the V1 catalogue first")
    def test_v1_replay_mapping(self):
        data = bytearray((HERE / "build/V1.grpack").read_bytes())
        target = self.pack.with_name("V1.grpack")
        target.write_bytes(data)
        self.tool("--check", target)
        self.assertEqual(struct.unpack_from("<I", data, 8)[0], 89)
        start = 44 + 80 * 89
        offset = start
        ranges = [(7, "1 Big Smoke"), (8, "2 OG Loc"), (28, "3 Life's a Beach"),
                  (35, "4 Badlands"), (86, "5 Farewell my Love")]
        from catalogue import replay_catalogue
        digests = {Path(path).parent.name: digest for path, digest in replay_catalogue().values()}
        for number in range(2, 87):
            label, native, reference = struct.unpack_from("<40sII", data, 44 + 80 * (number - 2))
            self.assertEqual((native, reference), (len(REP), 0))
            if number in (11, 12):
                self.assertEqual(struct.unpack_from("<i", data, offset + 326 + 4 * 452)[0], number - 6)
            if number == 47:
                self.assertEqual(label.rstrip(b"\0"), b"47 Outrider")
            name = next(name for end, name in ranges if number <= end)
            replay = data[offset + SAVE:offset + SAVE + native]
            self.assertEqual(hashlib.sha256(replay).hexdigest(), digests[name], number)
            offset += SAVE + native
        for i, title in enumerate(("Driving School", "Bike School", "Boat School", "Flight School"), 85):
            label, native, reference = struct.unpack_from("<40sII", data, 44 + 80 * i)
            self.assertEqual((label.rstrip(b"\0"), native, reference), (title.encode(), len(REP), 0))
            replay = data[offset + SAVE:offset + SAVE + native]
            self.assertEqual(hashlib.sha256(replay).hexdigest(), digests["5 Farewell my Love"])
            offset += SAVE + native
        self.assertEqual(offset, len(data))
        # A structurally valid pack with a different F3 replay is not V1.
        data[start + SAVE + 8] ^= 1
        data[92:124] = hashlib.sha256(data[start:start + SAVE + len(REP)]).digest()
        data[12:44] = hashlib.sha256(data[44:start]).digest()
        target.write_bytes(data)
        self.tool("--check", target, ok=False)
        self.pack.write_bytes(data)
        self.tool("--check", self.pack)


if __name__ == "__main__":
    unittest.main()
