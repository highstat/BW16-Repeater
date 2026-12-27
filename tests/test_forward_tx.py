"""Compile the real queue against a deterministic lwIP/driver shim."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class ForwardTxTest(unittest.TestCase):
    def run_mode(self, retry):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            include = Path(tmp) / "lwip"
            include.mkdir()
            for header in ("netif", "pbuf", "sys", "timeouts"):
                (include / f"{header}.h").touch()
            exe = Path(tmp) / "forward"
            subprocess.run([
                os.getenv("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-DBW16_TX_RETRY={retry}", "-I", tmp, "tests/forward_tx.c",
                "-o", str(exe)
            ], cwd=root, check=True)
            subprocess.run([str(exe)], check=True)

    def test_baseline(self):
        self.run_mode(0)

    def test_retry(self):
        self.run_mode(1)
