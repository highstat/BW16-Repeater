"""Prevent private build machine paths from returning in release images."""
from pathlib import Path
import re
import unittest


class FirmwarePrivacyTest(unittest.TestCase):
    def test_no_home_paths(self):
        root = Path(__file__).resolve().parents[1]
        release = root / "bin" / "bw16_repeater_firmware.bin"
        private_path = re.compile(rb"/(?:Users|home|var/folders)/[^/\x00]+/|[a-z]:\\Users\\", re.I)
        for image in [release, *sorted((root / "build").glob("BW16-tx-*.bin"))]:
            with self.subTest(image=image.name):
                # Do not print a matching path or the firmware in CI logs.
                self.assertFalse(bool(private_path.search(image.read_bytes())),
                                 "Private build path found in firmware")
