from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "addon" / "hs" / "hs-addons.sh"
LIBS = ("hs-flavor", "hs-eq", "hs-fx", "hs-seq", "hs-browser", "hs-chrome", "hs-mixer", "hs-chains",
        "ctrl-hook", "hs-screen")
SO = "/tmp/mpcqol.so"  # what SampQOL's qol-run.sh puts between HS_PRELOAD and HS_POSTLOAD


def ld_preload(*markers: str, stems: bool = False) -> str:
    """The LD_PRELOAD the patched qol-run.sh exports: "$HS_PRELOAD$SO$HS_POSTLOAD"."""
    with tempfile.TemporaryDirectory() as name:
        autorun = Path(name) / "autorun"
        hs = autorun / "hs"
        hs.mkdir(parents=True)
        for lib in LIBS:
            (hs / f"{lib}.so").write_bytes(b"x")
        (hs / "hs-pro-fx-ladspa.so").write_bytes(b"x")
        (hs / "VOX.xfx").write_bytes(b"x")
        for marker in markers:
            (hs / marker).write_bytes(b"")
        if stems:
            (autorun / "stems").mkdir()
            (autorun / "stems" / "hs-stems-ui.so").write_bytes(b"x")
        out = subprocess.run(
            ["sh", "-c", f'DIR="{autorun}"; SO={SO}; . "{SCRIPT}"; echo "$HS_PRELOAD$SO$HS_POSTLOAD"'],
            capture_output=True, text=True, check=True,
        )
        return out.stdout.strip()


def preload(marker: bool) -> str:
    return ld_preload(*(["list-styling.on"] if marker else [])).split(SO)[0]


class ListStylingOptInTests(unittest.TestCase):
    def test_off_by_default(self) -> None:
        loaded = preload(False)
        self.assertNotIn("hs-chrome", loaded)
        self.assertIn("hs-mixer", loaded)
        self.assertTrue(loaded.endswith("/tmp/hs-seq.so:"))

    def test_opt_in_marker_loads_it(self) -> None:
        loaded = preload(True)
        self.assertIn("/tmp/hs-chrome.so:", loaded)
        self.assertIn("hs-mixer", loaded)
        self.assertTrue(loaded.endswith("/tmp/hs-seq.so:"))


class RemoteOptInTests(unittest.TestCase):
    def test_off_by_default(self) -> None:
        loaded = ld_preload()
        self.assertNotIn("ctrl-hook", loaded)
        self.assertNotIn("hs-screen", loaded)

    def test_on_ctrl_hook_after_flavor_before_sampqol(self) -> None:
        loaded = ld_preload("remote.on")
        self.assertTrue(loaded.startswith("/tmp/hs-flavor.so:/tmp/ctrl-hook.so:/tmp/hs-browser.so:"), loaded)
        self.assertLess(loaded.index("/tmp/ctrl-hook.so"), loaded.index(SO))
        self.assertEqual(loaded.count("ctrl-hook.so"), 1)

    def test_on_screen_loads_last(self) -> None:
        for stems in (False, True):
            for extra in ([], ["list-styling.on"]):
                loaded = ld_preload("remote.on", *extra, stems=stems)
                self.assertTrue(loaded.endswith(":/tmp/hs-screen.so"), loaded)
                self.assertEqual(loaded.count("hs-screen.so"), 1)
                self.assertNotIn("::", loaded)
                if stems:
                    self.assertLess(loaded.index("hs-stems-ui.so"), loaded.index("hs-screen.so"))

    def test_nothing_without_the_core(self) -> None:
        with tempfile.TemporaryDirectory() as name:
            hs = Path(name) / "autorun" / "hs"
            hs.mkdir(parents=True)
            for lib in ("ctrl-hook", "hs-screen"):
                (hs / f"{lib}.so").write_bytes(b"x")
            (hs / "remote.on").write_bytes(b"")
            out = subprocess.run(
                ["sh", "-c", f'DIR="{hs.parent}"; . "{SCRIPT}"; echo "[$HS_PRELOAD][$HS_POSTLOAD]"'],
                capture_output=True, text=True, check=True,
            )
            self.assertEqual(out.stdout.strip(), "[][]")


if __name__ == "__main__":
    unittest.main()
