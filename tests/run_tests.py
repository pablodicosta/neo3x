# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs the Python tests of neo3x, several at once, each part in a process of its own.

    run_tests.py        the fast tests: every test_*.py under tests/
    run_tests.py --vm   the tests with the real Windows: vmtest_*.py

tests/setup and tests/tools hold the unit tests of setup/ and tools/; the
modules under test are importable by name.
    --install           with it also the installer's own tests (make milestone INSTALL=1)
    --strict            a skipped test fails the run (make check, make milestone)
    --only TEST ...     these alone, in this process: names as the run shows them, or their last part
    --times             how long each took

Tests that need software or files that are not present (QEMU, a Windows 3.1
installation, ...) skip themselves with a reason, and the reasons are listed.

A class of tests may say ONLY_WITH = "install"; or WHEN_CHANGED = files: when they all
have passed, they run again only after one of these or the tests themselves changed."""
import argparse
import concurrent.futures
import hashlib
import inspect
import json
import os
import pathlib
import re
import subprocess
import sys
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
LARGEST_PART = 5  # tests of one class in one process, unless they belong together
PASSED = ROOT / "build/tmp/passed.json"  # {class with WHEN_CHANGED: what it was like when all its tests passed}


def all_tests(vm):
    loader, tests = unittest.TestLoader(), ROOT / "tests"
    found = []
    for directory in [tests] + sorted(p for p in tests.iterdir() if p.is_dir() and p.name != "__pycache__"):
        waiting = [loader.discover(str(directory), pattern="vmtest_*.py" if vm else "test_*.py", top_level_dir=str(directory))]
        while waiting:
            one = waiting.pop(0)
            if isinstance(one, unittest.TestSuite):
                waiting[:0] = list(one)
            else:
                found.append(one)
    return found


def parts_of(tests, vm):
    """[names of tests that run in one process]. With the real Windows each test is a part, as long as it is."""
    classes, parts = {}, []
    for test in tests:
        classes.setdefault(type(test), []).append(test.id())
    for kind, names in classes.items():
        size = len(names) if getattr(kind, "TOGETHER", False) else 1 if vm else LARGEST_PART
        count = -(-len(names) // size)
        parts += [names[i::count] for i in range(count)]  # neighbours, which are often alike, go to different ones
    return sorted(parts, key=len, reverse=True)


def state_of(kind):
    files = [ROOT / name for name in kind.WHEN_CHANGED] + [pathlib.Path(inspect.getfile(kind))]
    return hashlib.sha256(b"".join(file.read_bytes() for file in files)).hexdigest()


def needed(tests, install, passed):
    """(those that are to run, what is said about the others)"""
    chosen, left_out = [], {}
    for test in tests:
        kind = type(test)
        if getattr(kind, "ONLY_WITH", "") == "install" and not install:
            left_out[kind.__name__] = "left out, as usual: make milestone INSTALL=1 runs it too"
        elif hasattr(kind, "WHEN_CHANGED") and passed.get(kind.__name__) == state_of(kind):
            left_out[kind.__name__] = "passed before, and nothing of it has changed"
        else:
            chosen.append(test)
    return chosen, [f"{name}: {why}" for name, why in left_out.items()]


def run_here(names, vm, strict, times):
    tests = all_tests(vm)
    chosen = [test for test in tests if test.id() in names or test.id().rpartition(".")[2] in names]
    result = unittest.TextTestRunner(verbosity=2 if vm else 1, durations=1000 if times else None).run(unittest.TestSuite(chosen))
    for test, reason in result.skipped:
        print(f"SKIPPED {test.id()}: {reason}", file=sys.stderr)
    return 1 if not result.wasSuccessful() or (strict and result.skipped) else 0 if result.testsRun else 5


def outcome(names, code, output):
    """(whether all of these tests ran and passed in their process, how many ran)"""
    ran = int((re.findall(r"(?m)^Ran (\d+) tests? in", output) or [0])[-1])
    return code == 0 and ran == len(names), ran


def run_side_by_side(vm, strict, install=False, say=print):
    start = time.monotonic()
    passed = json.loads(PASSED.read_text()) if PASSED.is_file() else {}
    tests, left_out = needed(all_tests(vm), install, passed)
    for line in left_out:
        say(line)
    watched = {type(test) for test in tests if hasattr(type(test), "WHEN_CHANGED")}
    failures = set()

    def run(names):
        begin = time.monotonic()
        done = subprocess.run([sys.executable, "-I", __file__, *(["--vm"] if vm else []), *(["--strict"] if strict else []), "--only", *names],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        return names, done.returncode, done.stdout, time.monotonic() - begin

    count, failed = 0, 0
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        for job in concurrent.futures.as_completed([pool.submit(run, names) for names in parts_of(tests, vm)]):
            names, code, output, seconds = job.result()
            good, ran = outcome(names, code, output)
            count += ran
            failed += not good
            if not good:
                failures |= {name.split(".")[-2] for name in names}
            if not good or "SKIPPED" in output:
                say(output.rstrip())
            if not good and ran != len(names):
                say(f"FAILED: {ran} of {len(names)} tests ran: {' '.join(names)}")
            if vm:
                say(f"{'ok' if good else 'FAILED':7}{seconds:6.0f} s  {names[0].rpartition('.')[2]}{f' and {len(names) - 1} more' if names[1:] else ''}")
    if watched:
        PASSED.parent.mkdir(parents=True, exist_ok=True)
        PASSED.write_text(json.dumps(passed | {kind.__name__: state_of(kind) for kind in watched if kind.__name__ not in failures}))
    say(f"Ran {count} tests in {time.monotonic() - start:.1f} s" + (f"; {failed} parts FAILED" if failed else ""))
    return 1 if failed else 0 if count else 5


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--vm", action="store_true")
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--times", action="store_true")
    parser.add_argument("--install", action="store_true")
    parser.add_argument("--only", nargs="+", metavar="TEST")
    args = parser.parse_args()
    sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools"), str(ROOT / "tests")]
    if args.only:
        return run_here(args.only, args.vm, args.strict, args.times)
    return run_side_by_side(args.vm, args.strict, args.install, lambda line: print(line, flush=True))


if __name__ == "__main__":
    sys.exit(main())
