# Copyright (C) 2026 Intel Corporation. All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ci_twister_summary as summary


def suite(name, platform, cases=("passed",), **fields):
    return {"name": name, "platform": platform, "runnable": True,
            "status": "passed", "testcases": [{"status": s} for s in cases],
            **fields}


class SmokeReportTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.build = Path(tmp.name)
        self.native = self.build / "twister-all-native_sim-coverage/twister.json"
        self.arc = self.build / "twister-all-qemu_arc/twister.json"
        self.target = "wamr.zephyr.platform_api.userspace"
        self.board = "qemu_arc/qemu_arc_hs"
        self.others = [suite(name, self.board)
                       for name in summary.REQUIRED["qemu_arc"] - {self.target}]
        native = [suite(name, "native_sim") for name in summary.REQUIRED["native_sim"]]
        native.append(suite("sample.wamr.simple_http", "native_sim",
                            ("skipped",), runnable=False))
        self.write(self.native, native)

    def write(self, path, suites):
        path.parent.mkdir(exist_ok=True)
        path.write_text(json.dumps({"testsuites": suites}))

    def run_summary(self, success):
        output = io.StringIO()
        with redirect_stdout(output), redirect_stderr(output):
            code = summary.main(self.build)
        self.assertEqual(code == 0, success, output.getvalue())
        return output.getvalue()

    def test_partial_skips_and_intentional_build_only_are_not_failures(self):
        target = suite("tests/platform-api/" + self.target, self.board,
                       ("passed", "skipped", "passed"))
        filtered = suite("other", self.board, (), status="filtered", runnable=False)
        self.write(self.arc, self.others + [target, filtered])
        output = self.run_summary(True)
        self.assertIn("sample.wamr.simple_http | native_sim | build-only", output)
        self.assertIn("userspace | qemu_arc/qemu_arc_hs | passed | 2 | 2 | 0 | 1", output)
        ran = len(self.others) + 1
        self.assertIn(f"| {self.board} | {ran} | {ran} | 0 | 0 | 1 | 0 |", output)
        self.assertIn(f"| Total | {self.board} |  | {ran + 1} | {ran + 1} | 0 | 1 |", output)

    def test_new_scenarios_contribute_failures_and_skips(self):
        target = suite(self.target, self.board)
        failed = suite("new", self.board, ("passed", "failed"), status="failed")
        skipped = suite("other", self.board, ("skipped",), status="skipped")
        self.write(self.arc, self.others + [target, failed, skipped])
        output = self.run_summary(False)
        passed = len(self.others) + 1
        self.assertIn(f"| {self.board} | {passed + 1} | {passed} | 1 | 1 | 0 | 0 |", output)
        self.assertIn(f"| new | {self.board} | failed | 2 | 1 | 1 | 0 |", output)

    def test_only_the_required_run_on_the_right_board_counts(self):
        target = suite(self.target, self.board)
        self.write(self.build / "twister-extra-coverage/twister.json", [target])
        for invalid in ([], [target, target], [dict(target, platform="native_sim")],
                        [dict(target, runnable=False)], [dict(target, status="filtered")],
                        [dict(target, status="skipped")], [dict(target, status="error")],
                        [dict(target, testcases=[])],
                        [suite(self.target, self.board, ("skipped",))],
                        [suite(self.target, self.board, ("passed", "failed"))]):
            with self.subTest(invalid=invalid):
                self.write(self.arc, self.others + invalid)
                self.assertIn(self.target, self.run_summary(False))

    def test_missing_or_corrupt_report_still_summarizes_the_other_board(self):
        self.assertIn("simple_http", self.run_summary(False))
        self.arc.parent.mkdir()
        self.arc.write_text("{")
        self.assertIn("simple_http", self.run_summary(False))

    def test_native_kernel_cannot_be_replaced_by_an_arc_pass(self):
        self.write(self.arc, self.others + [suite(self.target, self.board)])
        data = json.loads(self.native.read_text())
        for item in data["testsuites"]:
            if item["name"] == "wamr.zephyr.platform_api.kernel":
                item["runnable"] = False
        self.write(self.native, data["testsuites"])
        self.run_summary(False)
