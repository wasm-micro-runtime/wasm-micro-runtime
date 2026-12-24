# Copyright (C) 2026 Intel Corporation. All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ci_coverage_summary as summary


class ArcMeasurementTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = Path(self.tmp.name)
        self.scenario = "wamr.zephyr.platform_api.userspace"
        self.files = [
            {"file": "core/shared/platform/zephyr/" + name,
             "lines": [{"count": 1, "branches": [{"count": 0}, {"count": 1}]}]}
            for name in ("zephyr_platform.c", "zephyr_thread.c", "zephyr_time.c", "zephyr_clock.c")
        ]
        self.write_report("passed")
        self.write_trace()

    def write_report(self, status, cases=("passed",)):
        (self.path / "twister.json").write_text(json.dumps({"testsuites": [{
            "name": "tests/platform-api/" + self.scenario,
            "platform": "qemu_arc/qemu_arc_hs", "status": status, "runnable": True,
            "testcases": [{"status": case} for case in cases],
        }]}))

    def write_trace(self):
        (self.path / "coverage.json").write_text(json.dumps({"files": self.files}))

    def test_counts_only_core_files_from_this_context(self):
        self.files.append({"file": "other/zephyr_thread.c", "lines": [{"count": 0}]})
        self.write_trace()
        self.assertEqual(summary.measure(self.path, self.scenario),
                         ("4/4 (100.0%)", "4/8 (50.0%)"))

    def test_requires_target_scenario_not_merely_some_pass_or_a_trace(self):
        for status in ("filtered", "skipped", "failed"):
            self.write_report(status)
            with self.assertRaises(ValueError):
                summary.measure(self.path, self.scenario)
        self.write_report("passed")
        with self.assertRaises(ValueError):
            summary.measure(self.path, "wamr.zephyr.platform_api.kernel")

    def test_build_only_is_not_execution(self):
        path = self.path / "twister.json"
        data = json.loads(path.read_text())
        data["testsuites"][0]["runnable"] = False
        path.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            summary.measure(self.path, self.scenario)

    def test_trace_cannot_substitute_for_executed_passing_cases(self):
        for cases in ((), ("skipped",), ("passed", "failed"), ("passed", None)):
            with self.subTest(cases=cases), self.assertRaises(ValueError):
                self.write_report("passed", cases)
                summary.measure(self.path, self.scenario)

    def test_missing_or_incomplete_trace_is_not_a_measurement(self):
        (self.path / "coverage.json").unlink()
        with self.assertRaises(OSError):
            summary.measure(self.path, self.scenario)
        self.files.pop(1)  # Missing thread implementation is never expected.
        self.write_trace()
        with self.assertRaises(ValueError):
            summary.measure(self.path, self.scenario)

    def test_wasi_clock_is_not_built_in_the_arc_platform_api_scenario(self):
        self.files.pop()
        self.write_trace()
        self.assertEqual(summary.measure(self.path, self.scenario),
                         ("3/3 (100.0%)", "3/6 (50.0%)"))
        with self.assertRaises(ValueError):
            summary.measure(self.path)  # Full native smoke does build clock.
