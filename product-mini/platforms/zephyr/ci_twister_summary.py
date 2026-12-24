# Copyright (C) 2026 Intel Corporation. All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Report the results of the two ordinary Zephyr smoke runs."""

import json
import sys
from collections import Counter
from pathlib import Path

from build_and_run import BOARDS, PLATFORM_API_USERSPACE_SCENARIO

# Required runs are independent of the platform_allow filters being checked.
# Twister still discovers and selects all scenarios, including new ones.
COMMON = {
    "sample.wamr.simple",
    "wamr.zephyr.platform_api.kernel",
    "wamr.zephyr.runtime.interpreter_pool",
    "wamr.zephyr.thread_pool.kernel_contract",
}
REQUIRED = {
    "native_sim": COMMON | {
        "sample.wamr.simple_file",
        "wamr.zephyr.platform_api.kernel_stack_info",
    },
    "qemu_arc": COMMON | {
        "sample.wamr.user_mode",
        "sample.wamr.user_mode.prebuilt",
        "sample.wamr.user_mode_multi_thread",
        "sample.wamr.user_mode_multi_thread.failed_join",
        PLATFORM_API_USERSPACE_SCENARIO,
        "wamr.zephyr.platform_api.userspace.mutex_only",
        "wamr.zephyr.runtime.user_mode_interpreter_pool",
        "wamr.zephyr.thread_pool.user_contract",
        "wamr.zephyr.thread_pool.user_transition",
        "wamr.zephyr.usermode_faults.supervisor_runtime_state",
        "wamr.zephyr.usermode_faults.pool_partition",
        "wamr.zephyr.usermode_faults.module_partition",
        "wamr.zephyr.usermode_faults.wamr_globals_partition",
        "wamr.zephyr.usermode_faults.wasm_oob",
    },
}


def classify(suite):
    """A passed build is not a run; a runnable suite can still skip every case."""
    status = suite["status"]
    if status == "filtered":
        return status, Counter()
    if status == "passed" and suite["runnable"] is False:
        return "build-only", Counter()

    cases = Counter(case["status"] for case in suite["testcases"])
    if status == "skipped":
        return status, Counter(skipped=cases["skipped"])
    if (status != "passed" or suite["runnable"] is not True
            or not cases or cases.keys() - {"passed", "skipped"}):
        return "failed", cases
    return ("passed" if cases["passed"] else "skipped"), cases


def read_report(directory, platform):
    suites = json.loads((directory / "twister.json").read_text())["testsuites"]
    results = {}
    for suite in suites:
        if suite["platform"] != platform:
            continue
        # A full run prefixes scenario IDs with the application directory.
        if not isinstance(suite["name"], str):
            raise ValueError("invalid scenario name")
        name = suite["name"].rsplit("/", 1)[-1]
        if name in results:
            raise ValueError(f"duplicate scenario: {name}")
        results[name] = classify(suite)
    return results


def main(build=Path(__file__).resolve().parent / "build"):
    errors = []
    details = []
    print("### Twister smoke scenarios\n")
    print("| Platform | Executed | Passed | Failed | Skipped | Filtered | Build-only |")
    print("| --- | ---: | ---: | ---: | ---: | ---: | ---: |")
    for sim, required in REQUIRED.items():
        platform = BOARDS[sim]
        artifact = "all-native_sim-coverage" if sim == "native_sim" else "all-qemu_arc"
        try:
            results = read_report(build / f"twister-{artifact}", platform)
        except (OSError, ValueError, KeyError, TypeError) as error:
            errors.append(f"{platform}: cannot read smoke report: {error}")
            continue

        for name in sorted(required - results.keys()):
            errors.append(f"{platform}: missing {name}")
        totals = Counter()
        case_totals = Counter()
        for name, (status, cases) in sorted(results.items()):
            if status == "failed" or (name in required and status != "passed"):
                errors.append(f"{platform}: {name} was {status}")
            totals[status] += 1
            if status == "filtered":
                continue
            cases["failed"] += cases["error"]
            cases["executed"] = cases["passed"] + cases["failed"]
            totals["executed"] += bool(cases["executed"])
            case_totals.update(cases)
            details.append((name, platform, status, cases))
        details.append(("Total", platform, "", case_totals))
        print(f"| {platform} | {totals['executed']} | {totals['passed']} | "
              f"{totals['failed']} | {totals['skipped']} | {totals['filtered']} | "
              f"{totals['build-only']} |")

    print("\n### Test cases by scenario\n")
    print("| Scenario | Platform | Status | Executed | Passed | Failed | Skipped |")
    print("| --- | --- | --- | ---: | ---: | ---: | ---: |")
    for name, platform, status, cases in details:
        print(f"| {name} | {platform} | {status} | {cases['executed']} | "
              f"{cases['passed']} | {cases['failed']} | {cases['skipped']} |")
    if errors:
        print("\n**Smoke validation failed**\n")
        for error in errors:
            print(f"- {error}")
            print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
