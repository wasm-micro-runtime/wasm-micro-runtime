# Copyright (C) 2027 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Set IWASM to a classic interpreter with multi-memory and shared memory."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path


def run_load(alignment_and_index, condition=1):
    header = bytes.fromhex(
        "0061736d 01000000"
        " 01 06 01 60 01 7f 01 7f"  # (func (param i32) (result i32))
        " 03 02 01 00"
        " 05 07 02 03 01 01 03 01 01"  # two shared one-page memories
        " 07 07 01 03 72756e 00 00"  # export run
    )
    # If the argument is true, load at 1 + offset 11 (naturally aligned).
    # The offset byte is also the opcode for 'end', so the false branch
    # checks that the block scanner skips the whole memory argument.
    body = bytes.fromhex(
        "00 20 00 04 7f"  # local.get 0; if (result i32)
        f" 41 01 fe 10 {alignment_and_index} 0b"  # i32.atomic.load
        " 05 41 2a 0b 0b"  # else: i32.const 42; end; end
    )
    code = bytes([10, len(body) + 2, 1, len(body)]) + body
    data = bytes.fromhex(
        "0b 0e 02"
        " 00 41 0c 0b 01 11"  # memory 0 at address 12
        " 02 01 41 0c 0b 01 22"  # memory 1 at address 12
    )
    with tempfile.TemporaryDirectory() as directory:
        module = Path(directory) / "load.wasm"
        module.write_bytes(header + code + data)
        iwasm = os.environ.get("IWASM", "iwasm")
        return subprocess.run(
            [iwasm, "--heap-size=0", "-f", "run", str(module), str(condition)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=10,
        )


class AtomicLoad(unittest.TestCase):
    def test_selected_memory(self):
        cases = [
            ("02", "0x11:i32"),     # implicit memory 0
            ("42 00", "0x11:i32"),  # explicit memory 0
            ("42 01", "0x22:i32"),  # memory 1
        ]
        for memarg, expected in cases:
            with self.subTest(memarg=memarg):
                result = run_load(memarg)
                self.assertEqual(result.returncode, 0, result.stdout)
                self.assertEqual(result.stdout.strip(), expected)

    def test_skip_padded_alignment(self):
        for memarg in ["82 00", "c2 00 01"]:
            with self.subTest(memarg=memarg):
                result = run_load(memarg, condition=0)
                self.assertEqual(result.returncode, 0, result.stdout)
                self.assertEqual(result.stdout.strip(), "0x2a:i32")

    def test_unnatural_alignment(self):
        for memarg in ["41 01", "43 01"]:
            with self.subTest(memarg=memarg):
                result = run_load(memarg)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(
                    "WASM module load failed: alignment isn't equal to natural",
                    result.stdout,
                )


if __name__ == "__main__":
    unittest.main()
