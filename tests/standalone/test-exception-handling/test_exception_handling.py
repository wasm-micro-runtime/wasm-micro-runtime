# Copyright (C) 2026
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

import argparse
from pathlib import Path
import subprocess
import tempfile
import unittest


class ExceptionHandlingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp_dir = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp_dir.cleanup)
        cls.module = Path(cls.temp_dir.name) / "exceptions_cli.wasm"
        subprocess.run(
            [
                WAT2WASM,
                "--enable-all",
                str(Path(__file__).with_name("exceptions_cli.wat")),
                "-o",
                str(cls.module),
            ],
            check=True,
        )

    def invoke(self, function, *arguments):
        return subprocess.run(
            [IWASM, "-f", function, str(self.module), *arguments],
            capture_output=True,
            text=True,
            timeout=5,
        )

    def test_no_exception(self):
        result = self.invoke("safe_process", "5")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0xa:i32", result.stdout)

    def test_typed_catch_from_callee(self):
        result = self.invoke("safe_process", "-3")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0xffffffff:i32", result.stdout)

    def test_catch_all_rethrow(self):
        result = self.invoke("safe_process", "999")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("uncaught wasm exception", result.stdout + result.stderr)

    def test_catch_all_return(self):
        result = self.invoke("catch_all")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("0x7:i32", result.stdout)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--iwasm", required=True)
    parser.add_argument("--wat2wasm", default="wat2wasm")
    args = parser.parse_args()
    IWASM = str(Path(args.iwasm).resolve())
    WAT2WASM = args.wat2wasm
    unittest.main(argv=[__file__])
