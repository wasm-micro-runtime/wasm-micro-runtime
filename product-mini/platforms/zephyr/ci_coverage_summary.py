# Copyright (C) 2026 Intel Corporation. All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Render the native smoke and optional, separately validated ARC measurements."""

import argparse
import json
import sys
from pathlib import Path

from build_and_run import artifact_name

CORE = ("zephyr_platform.c", "zephyr_thread.c", "zephyr_time.c", "zephyr_clock.c")


def measure(directory, scenario=None):
    if scenario:
        suites = json.loads((directory / "twister.json").read_text())["testsuites"]
        matches = [s for s in suites if s["name"].rsplit("/", 1)[-1] == scenario
                   and s["platform"] == "qemu_arc/qemu_arc_hs"]
        if (len(matches) != 1 or matches[0]["status"] != "passed"
                or matches[0].get("runnable") is not True):
            raise ValueError(f"expected one passing ARC run of {scenario}")
    files = json.loads((directory / "coverage.json").read_text())["files"]
    by_path = {f["file"].replace("\\", "/"): f for f in files}
    lines = []
    for name in CORE:
        path = "core/shared/platform/zephyr/" + name
        if scenario and name == "zephyr_clock.c" and path not in by_path:
            # shared_platform.cmake omits the WASI clock from non-WASI builds.
            continue
        if path not in by_path:
            raise ValueError(f"missing {path} in coverage trace")
        if not by_path[path]["lines"]:
            raise ValueError(f"no executable lines for {path}")
        lines.extend(by_path[path]["lines"])
    branches = [b for line in lines for b in line.get("branches", [])]

    def metric(items):
        if not items:
            raise ValueError("empty core coverage measurement")
        hits = sum(item["count"] > 0 for item in items)
        return f"{hits}/{len(items)} ({100 * hits / len(items):.1f}%)"

    return metric(lines), metric(branches)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arc", action="store_true", help="require both ARC contexts")
    args = parser.parse_args()
    build = Path(__file__).resolve().parent / "build"
    rows = [("Native simulator", "all-native_sim", None)]
    if args.arc:
        for context in ("kernel", "userspace"):
            scenario = "wamr.zephyr.platform_api." + context
            artifact = artifact_name(Path("tests/platform-api"), ["qemu_arc"], scenario)
            rows.append(("QEMU ARC " + context, artifact, scenario))
    print("\n### Core Zephyr platform API coverage\n")
    print("Only " + ", ".join(f"`{f}`" for f in CORE)
          + " under `core/shared/platform/zephyr/` count. Native includes all smoke "
            "tests and samples; each ARC row measures a non-WASI platform-api "
            "scenario, which does not compile the WASI clock.\n")
    print("| Scope | Lines | Branches |\n| --- | ---: | ---: |")
    ok = True
    for label, artifact, scenario in rows:
        try:
            lines, branches = measure(build / f"twister-{artifact}-coverage", scenario)
        except (OSError, ValueError, KeyError, TypeError) as error:
            print(f"{label}: {error}", file=sys.stderr)
            lines = branches = "unavailable"
            if scenario:
                ok = False
        print(f"| {label} | {lines} | {branches} |")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
