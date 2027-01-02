# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs all parts of `make check`, also after one that failed, and says at the
end what failed in which.

    run_checks.py [--build DIR]        the lint and the fast tests
    run_checks.py [--build DIR] --vm   and the VM tests (make milestone)
    ... --vm --install                 and among them the installer's (make milestone INSTALL=1)

It does not build: without a program there is nothing to test."""
import argparse
import re
import subprocess
import sys

# The lines that say what is wrong: of tools/lint.py, ctest, and unittest with tests/run_tests.py
WRONG = re.compile(r"lint \S+: \d+ problem|  \S+:\d+(:\d+)?: |lint: |.*\*\*\*(Failed|Not Run|Timeout|Exception)|(FAIL|ERROR|SKIPPED)[: ]")


def parts_of(build, vm, install=False):
    """{name: command}, in their order"""
    tests = [sys.executable, "-I", "tests/run_tests.py", "--strict"]
    parts = {"lint": [sys.executable, "-I", "tools/lint.py", "--build", build],
             # The Python tests run once, outside ctest, which would accept skipped ones.
             "C++ tests": ["ctest", "--test-dir", build, "--output-on-failure", "--exclude-regex", "^python_tests$"],
             "Python tests": tests}
    return parts | ({"VM tests": [*tests, "--vm", *(["--install"] if install else [])]} if vm else {})


def run(parts, say=print):
    """0 if all parts passed. Their output is shown while they run."""
    failed = {}
    for name, command in parts.items():
        say(f"== {name}")
        wrong = []
        with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace") as process:
            for line in process.stdout:
                say(line.rstrip("\n"))
                if WRONG.match(line):
                    wrong.append(line.rstrip("\n"))
        if process.returncode:
            failed[name] = wrong or [f"it ended with the code {process.returncode}"]
    say("")
    for name in parts:
        say(f"{name}: {'FAILED' if name in failed else 'passed'}")
        for line in failed.get(name, ()):
            say(f"    {line.strip()}")
    return 1 if failed else 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build")
    parser.add_argument("--vm", action="store_true")
    parser.add_argument("--install", action="store_true")
    args = parser.parse_args(argv)
    return run(parts_of(args.build, args.vm, args.install), lambda line: print(line, flush=True))


if __name__ == "__main__":
    sys.exit(main())
