# The MiSTer's release: mkpatch and setup-vr2 (engine/mister/release/), on a
# small made-up disc
import os
import random
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "engine/mister/release"
PRSKIT = ROOT / "tools/prskit"
GDI = ROOT / "tools/gdi"
CC = shutil.which("gcc") or shutil.which("cc")


@unittest.skipUnless(CC and os.name == "posix" and (PRSKIT / "prskit.c").exists() and (GDI / "gdi.c").exists(),
                     "needs a C compiler, gdi and prskit")
class Release(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tools = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tools.cleanup)
        flags = ["-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror", "-D_GNU_SOURCE",
                 f"-I{SOURCE}", f"-I{PRSKIT}", f"-I{GDI}"]
        prskit = str(PRSKIT / "prskit.c")
        for name, sources in {
            "mkpatch": ["-fopenmp", SOURCE / "mkpatch.c", prskit],
            "setup": ["-Wl,--wrap=fdopen", SOURCE / "setup.c", GDI / "gdi.c", prskit],
            "prskit": [PRSKIT / "main.c", prskit],
        }.items():
            subprocess.run([CC, *flags, "-o", f"{cls.tools.name}/{name}", *map(str, sources)], check=True)

        # the disc, its game and the patch, which each test copies
        cls.made = Path(cls.tools.name) / "made"
        disc = cls.made / "disc"
        (disc / "SONICADV").mkdir(parents=True)
        (cls.made / "patch").mkdir()
        rng = random.Random(1)
        boot, stage, text, own = (rng.randbytes(n) for n in (50000, 60000, 300, 5000))
        (disc / "1ST_READ.BIN").write_bytes(boot)
        (disc / "SONICADV/TEXT.BIN").write_bytes(text)
        (disc / "SONICADV/MUSIC.ADX").write_bytes(b"music")
        (cls.made / "stage").write_bytes(stage)
        subprocess.run([f"{cls.tools.name}/prskit", "compress", cls.made / "stage", disc / "SONICADV/STG01.PRS"],
                       check=True)
        # a piece's edge (1 MB) falls within a run of the boot file
        game = own + stage[100:55000] + bytes(1000000) + boot + text + stage[:9] + own[:77]
        cls.make(cls.made, game)

    @classmethod
    def make(cls, top, game):
        (top / "game").write_bytes(game)
        subprocess.run([f"{cls.tools.name}/mkpatch", top / "disc", top / "game", "US 1.005", top / "patch/us.patch"],
                       check=True, stdout=subprocess.PIPE)

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name) / "card"
        shutil.copytree(self.made, self.top)
        self.disc = self.top / "disc"
        self.stage = self.disc / "SONICADV/STG01.PRS"
        self.patch = self.top / "patch/us.patch"
        self.game = (self.top / "game").read_bytes()

    def setup(self):
        return subprocess.run([f"{self.tools.name}/setup", self.top], stdout=subprocess.PIPE, text=True)

    def refuses(self, words):
        done = self.setup()
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertIn(words, done.stdout)
        self.assertFalse((self.top / "play-vr2.new").exists())

    def test_makes_the_game_once(self):
        self.assertEqual(self.setup().returncode, 0)
        game = self.top / "play-vr2"
        self.assertEqual(game.read_bytes(), self.game)
        self.assertTrue(os.access(game, os.X_OK))
        done = self.setup()
        self.assertEqual((done.returncode, done.stdout), (0, ""))

    def test_patch_holds_nothing_of_the_disc(self):
        patch = self.patch.read_bytes()
        for name in "1ST_READ.BIN", "SONICADV/STG01.PRS":
            data = (self.disc / name).read_bytes()
            self.assertFalse(any(data[i:i + 32] in patch for i in range(0, len(data) - 32, 500)), name)
        self.assertNotIn((self.top / "stage").read_bytes()[1000:1032], patch)

    def test_a_new_release_makes_the_game_again(self):
        self.setup()
        self.make(self.top, self.game + b"more")
        self.assertEqual(self.setup().returncode, 0)
        self.assertEqual((self.top / "play-vr2").read_bytes(), self.game + b"more")

    def test_no_disc(self):
        shutil.rmtree(self.disc)
        self.disc.mkdir()
        self.refuses("No disc files")

    def test_another_disc(self):
        (self.disc / "1ST_READ.BIN").write_bytes(bytes(50000))
        self.refuses("It takes Sonic Adventure, US 1.005")

    def test_a_file_missing_that_only_playing_needs(self):
        (self.disc / "SONICADV/MUSIC.ADX").unlink()
        self.refuses("MUSIC.ADX")

    def test_a_damaged_file(self):
        data = bytearray(self.stage.read_bytes())
        data[2000] ^= 1
        self.stage.write_bytes(data)
        self.refuses("Not as on the disc")

    def test_a_damaged_patch_leaves_the_old_game(self):
        (self.top / "play-vr2").write_bytes(b"old")
        data = bytearray(self.patch.read_bytes())
        data[-1] ^= 1
        self.patch.write_bytes(data)
        self.refuses("did not come out right")
        self.assertEqual((self.top / "play-vr2").read_bytes(), b"old")


if __name__ == "__main__":
    unittest.main()
