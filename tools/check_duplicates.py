# SPDX-License-Identifier: GPL-2.0-or-later
"""Fails when neo3x holds copied code: a block of at least N tokens (default
70) that appears twice, even with other names and constants.

    check_duplicates.py [--min-tokens N] [PATH ...]   (default: src setup tools tests)

Uses the duplicate detector of lizard (https://github.com/terryyin/lizard,
MIT), from the checkout named by $NEO3X_LIZARD or an installed copy.
Exit status: 0 no copies, 1 copies found, 2 lizard missing."""
import argparse
import os
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_PATHS = ("src", "setup", "tools", "tests")
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".py"}
DEFAULT_MIN_TOKENS = 70


class LizardMissing(Exception):
    pass


def load_lizard():
    checkout = os.environ.get("NEO3X_LIZARD")
    if checkout and checkout not in sys.path:
        sys.path.insert(0, checkout)
    try:
        import lizard
        from lizard_core.extensions import get_extensions
    except ImportError as error:
        raise LizardMissing("lizard not found: set NEO3X_LIZARD to a lizard checkout (in test.local.mk)") from error
    return lizard, get_extensions


def source_files(paths):
    for path in map(pathlib.Path, paths):
        for file in [path] if path.is_file() else sorted(path.rglob("*")):
            if file.is_file() and file.suffix in SOURCE_SUFFIXES and "__pycache__" not in file.parts:
                yield file


def find_duplicates(paths, min_tokens=DEFAULT_MIN_TOKENS):
    """Lists the copied blocks: each a list of (file, first line, last line)."""
    lizard, get_extensions = load_lizard()
    extensions = get_extensions(["duplicate"])
    for _ in lizard.analyze_files([str(f) for f in source_files(paths)], exts=extensions):
        pass
    finder = next(e for e in extensions if hasattr(e, "get_duplicates"))
    return [[(s.file_name, s.start_line, s.end_line) for s in block] for block in finder.get_duplicates(min_tokens)]


def _shown(file):
    path = pathlib.Path(file).resolve()
    return str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else file


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--min-tokens", type=int, default=DEFAULT_MIN_TOKENS)
    parser.add_argument("paths", nargs="*")
    args = parser.parse_args(argv)
    paths = args.paths or [str(ROOT / p) for p in DEFAULT_PATHS]
    try:
        blocks = find_duplicates(paths, args.min_tokens)
    except LizardMissing as error:
        print(f"check_duplicates: {error}", file=sys.stderr)
        return 2
    if not blocks:
        print(f"no copied code of {args.min_tokens} tokens or more")
        return 0
    print(f"{len(blocks)} copied block(s) of {args.min_tokens} tokens or more; keep one copy and reuse it:")
    for block in blocks:
        print("  " + "  =  ".join(f"{_shown(f)}:{first}-{last}" for f, first, last in block))
    return 1


if __name__ == "__main__":
    sys.exit(main())
