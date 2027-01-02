# SPDX-License-Identifier: GPL-2.0-or-later
"""Checks the code for leftovers, common mistakes and the project's rules.

    lint.py [--build DIR] [CHECK ...]     (`make lint` builds first, then runs all)
    lint.py [--build DIR] --fix           (`make fix`) corrects what is safe to
             correct without looking: includes and their order, unused imports,
             redundant code. Likely bugs and unused functions stay for a person.

    cpp      clang-tidy on every C and C++ file: missing and unused includes,
             unused symbols, likely bugs (.clang-tidy has the list); the order
             of the includes
    uncalled C++ functions of neo3x that nothing calls
    python   ruff on every Python file: unused imports and names, likely bugs
             (ruff.toml has the list)
    rules    an SPDX line in every file, and no binary files, such as
             Microsoft's, in the repository

New files count too, before `git add`. Exit status: 0 clean, 1 something
found, 2 a tool is missing or did not work."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

LICENSES = {"GPL-2.0-or-later", "MIT", "BSD-2-Clause", "BSD-3-Clause"}
SPDX = re.compile(r"SPDX-License-Identifier: *([^\s*]+)")
# Files that cannot hold a comment, and the license's own text.
WITHOUT_SPDX = re.compile(r"COPYING|.*\.json|tests/kernel/expected/.*\.txt")

# A header is checked by itself, where nothing uses its constants yet.
HEADER_ARGUMENTS = ["-xc++", "-std=c++20", "-Wall", "-Wextra", "-Wno-pragma-once-outside-header",
                    "-Wno-unused-const-variable", "-Isrc", "-Itests"]
SOURCE_WARNINGS = ["-Wunused-macros", "-Wunused-member-function", "-Wunused-template"]
DIAGNOSTIC = re.compile(r"^([^\s:][^:]*:\d+:\d+: )(?:warning|error): (.*?)(?:,-warnings-as-errors)?(\]?)$")

# What `--fix` corrects. The other checks find mistakes, where a person decides.
FIXED_CHECKS = ("-*,misc-include-cleaner,misc-unused-using-decls,modernize-use-nullptr,modernize-use-override,"
                "readability-container-*,readability-duplicate-include,readability-redundant-*")
DOES_NOT_COMPILE = "[clang-diagnostic-error]"
REPLACEMENT = re.compile(r"- FilePath: +(.*)\n +Offset: +(\d+)\n +Length: +(\d+)\n +ReplacementText: (.*)")
INCLUDE = re.compile(r'#include\s+([<"][^>"]+[>"])')

# Optimization would hide which functions are called; inline ones must be kept
# to be seen at all.
UNCALLED_FLAGS = "-O0 -g0 -ffunction-sections -fkeep-inline-functions"
OWN_FUNCTION = re.compile(r"_ZNK?5neo3x|_ZN12_GLOBAL__N_1|neo3x_")
MADE_BY_COMPILER = re.compile(r"\{lambda|\b(\w+)::~?\1\(|::operator=\(")


class LintError(Exception):
    """A check could not run."""


def run(command, **options):
    if not shutil.which(command[0]):
        raise LintError(f"{command[0]} is not installed; docs/DEVTOOLS.md lists what `make lint` needs")
    return subprocess.run(command, capture_output=True, text=True, cwd=ROOT, **options)


def run_or_fail(command):
    result = run(command)
    if result.returncode:
        raise LintError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
    return result.stdout


def repository_files():
    names = run_or_fail(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"]).split("\0")
    return [name for name in names if name and (ROOT / name).is_file()]


def broken_rules(name, content):
    """What is wrong with one file under the project's rules (CLAUDE.md)."""
    try:
        text = content.decode()
    except UnicodeDecodeError:
        text = "\0"
    if "\0" in text:
        return [f"{name}: a binary file; the repository holds only text, and nothing of Microsoft's"]
    if WITHOUT_SPDX.fullmatch(name):
        return []
    found = SPDX.search("\n".join(text.split("\n")[:2]))
    if not found:
        return [f"{name}: no SPDX line at the start (SPDX-License-Identifier: GPL-2.0-or-later)"]
    if found.group(1) not in LICENSES:
        return [f"{name}: license {found.group(1)}; allowed are {', '.join(sorted(LICENSES))}"]
    return []


def check_rules(files, _build):
    return [problem for name in files for problem in broken_rules(name, (ROOT / name).read_bytes())]


def clang_tidy(command):
    """The findings of one clang-tidy run, a line each."""
    result = run(command)
    found = []
    for line in result.stdout.splitlines():
        if match := DIAGNOSTIC.match(line):
            found.append("".join(match.groups()).replace(f"{ROOT}/", ""))
    if result.returncode and not found:
        raise LintError(f"{' '.join(command)} failed:\n{result.stdout}{result.stderr}")
    return found


def tidy_commands(files, build):
    """The clang-tidy command for each C and C++ file, and the files that have
    none because nothing builds them."""
    database = build / "compile_commands.json"
    if not database.is_file():
        raise LintError(f"there is no {database}; build first (`make lint` does)")
    entries = json.loads(database.read_text())
    compiled = {os.path.realpath(os.path.join(entry["directory"], entry["file"])) for entry in entries}
    commands, left_out = {}, []
    for name in files:
        if name.endswith(".h"):
            commands[name] = ["clang-tidy", "--quiet", name, "--", *HEADER_ARGUMENTS, f"-I{build}/generated"]
        elif name.endswith((".c", ".cpp")):
            if os.path.realpath(ROOT / name) in compiled:
                warnings = [f"--extra-arg={warning}" for warning in SOURCE_WARNINGS]
                commands[name] = ["clang-tidy", "--quiet", name, "-p", str(build), *warnings]
            else:
                left_out.append(name)
    return commands, left_out


def in_parallel(function, items):
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
        return list(pool.map(function, items))


def sorted_includes(name, text):
    """The text with its block of includes in order: the file's own header,
    system headers, neo3x's headers, each group by name."""
    lines = text.split("\n")
    first = next((number for number, line in enumerate(lines) if INCLUDE.match(line)), None)
    if first is None:
        return text
    end = first
    while end < len(lines) and (INCLUDE.match(lines[end]) or not lines[end].strip()):
        end += 1
    while not lines[end - 1].strip():
        end -= 1
    own = None if name.endswith(".h") else f'"{pathlib.Path(*pathlib.Path(name).parts[1:]).with_suffix(".h")}"'

    def place(line):
        header = INCLUDE.match(line).group(1)
        return (0 if header == own else 1 if header.startswith("<") else 2), header

    lines[first:end] = sorted({line for line in lines[first:end] if line.strip()}, key=place)
    return "\n".join(lines)


def check_cpp(files, build):
    commands, left_out = tidy_commands(files, build)
    problems = [f"{name}: not compiled, so not checked: CMakeLists.txt does not name it, "
                "or left it out because something it needs is not installed" for name in left_out]
    for name in commands:
        text = (ROOT / name).read_text()
        if sorted_includes(name, text) != text:
            problems.append(f"{name}: includes out of order; `make fix` sorts them")
    # Most files are as they were when they were last found clean.
    known = build / "lint-clean.json"
    was_clean = json.loads(known.read_text()) if known.is_file() else {}
    settings = [(ROOT / ".clang-tidy").read_text(), *(run([tool, "--version"]).stdout for tool in ("clang-tidy", "c++"))]
    states = {name: state_of(name, [*settings, *commands[name]], build) for name in commands}
    to_check = [name for name in commands if was_clean.get(name) != states[name]]
    for name, found in zip(to_check, in_parallel(clang_tidy, [commands[name] for name in to_check]), strict=True):
        problems += found
        if found:
            del states[name]
    known.write_text(json.dumps(states, indent=0))
    return sorted(set(problems))


def state_of(name, settings, build):
    """Stands for a C++ file, all headers of the project that it uses, and how it is checked."""
    digest, waiting, seen = hashlib.sha256("\0".join(settings).encode()), [ROOT / name], set()
    while waiting:
        file = waiting.pop()
        if file in seen or not file.is_file():
            continue
        seen.add(file)
        content = file.read_bytes()
        digest.update(content)
        waiting += [folder / header for header in re.findall(r'(?m)^\s*#\s*include\s+"([^"]+)"', content.decode())
                    for folder in (file.parent, ROOT / "src", ROOT / "tests", build / "generated")]
    return digest.hexdigest()


def replacements_in(exported):
    """The changes in clang-tidy's list of fixes: (file, offset, length, new text)."""
    def value(text):
        return json.loads(text) if text.startswith('"') else text.strip("'").replace("''", "'")
    return {(value(file), int(offset), int(length), value(text))
            for file, offset, length, text in REPLACEMENT.findall(exported)}


def with_replacements(content, replacements):
    """The content after all (offset, length, new text), from the last to the
    first; one that overlaps another is left for the next run."""
    start = len(content) + 1
    for offset, length, text in sorted(replacements, reverse=True):
        if offset + length <= start:
            content = content[:offset] + text.encode() + content[offset + length:]
            start = offset
    return content


def fix_cpp(files, build):
    """Looks at every file first and changes them afterwards: a file that is
    changed while another run reads it would give nonsense."""
    commands, _ = tidy_commands(files, build)
    broken, changes = [], {}
    with tempfile.TemporaryDirectory() as folder:
        def look(numbered):
            number, (name, command) = numbered
            exported = pathlib.Path(folder, f"{number}.yaml")
            result = run([*command[:2], f"--checks={FIXED_CHECKS}", f"--export-fixes={exported}", *command[2:]])
            if DOES_NOT_COMPILE in result.stdout.replace(",-warnings-as-errors", ""):
                broken.append(name)
                return set()
            return replacements_in(exported.read_text()) if exported.is_file() else set()
        for found in in_parallel(look, enumerate(commands.items())):
            for file, *change in found:
                changes.setdefault(os.path.relpath(ROOT / file, ROOT), set()).add(tuple(change))
    changed = []
    for name in commands:
        before = (ROOT / name).read_bytes()
        after = sorted_includes(name, with_replacements(before, changes.get(name, ())).decode()).encode()
        if after != before:
            (ROOT / name).write_bytes(after)
            changed.append(name)
    return changed, [f"{name}: does not compile, so only its includes were sorted" for name in broken]


def functions_in(paths):
    """The mangled names of the functions defined in object files or a program."""
    lines = run_or_fail(["nm", "--defined-only", *map(str, paths)]).splitlines()
    return {fields[2] for fields in map(str.split, lines) if len(fields) == 3 and fields[1] in "TtWw"}


def uncalled(compiled, linked):
    """The functions in `compiled` that the linker left out of the program."""
    names = sorted(name for name in compiled - linked if OWN_FUNCTION.match(name))
    readable = run(["c++filt"], input="\n".join(names)).stdout.splitlines()
    return sorted({name for name in readable if not MADE_BY_COMPILER.search(name)})


def check_uncalled(_files, build):
    own = build / "lint"
    run_or_fail(["cmake", "-S", str(ROOT), "-B", str(own), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug",
                 f"-DCMAKE_CXX_FLAGS={UNCALLED_FLAGS}", "-DCMAKE_EXE_LINKER_FLAGS=-Wl,--gc-sections"])
    run_or_fail(["cmake", "--build", str(own), "--target", "neo3x"])
    run_or_fail(["ninja", "-C", str(own), "-t", "cleandead"])  # objects of files that are gone or have moved
    objects = [path for folder in own.glob("CMakeFiles/neo3x*.dir") for path in folder.rglob("*.o")]
    names = uncalled(functions_in(objects), functions_in([own / "neo3x"]))
    return [f"{name}: nothing in neo3x calls it" for name in names]


def ruff(files, *options):
    names = [name for name in files if name.endswith(".py")]
    result = run(["ruff", "check", "--quiet", "--no-cache", "--output-format=concise", *options, *names])
    if result.returncode not in (0, 1):
        raise LintError(f"ruff failed:\n{result.stdout}{result.stderr}")
    return result.stdout.splitlines()


def check_python(files, _build):
    return ruff(files)


def fix_python(files, _build):
    before = {name: (ROOT / name).read_bytes() for name in files if name.endswith(".py")}
    ruff(files, "--fix")
    return [name for name, content in before.items() if (ROOT / name).read_bytes() != content], []


CHECKS = {"rules": check_rules, "python": check_python, "cpp": check_cpp, "uncalled": check_uncalled}
FIXES = {"python": fix_python, "cpp": fix_cpp}


def fix(files, build):
    for name, function in FIXES.items():
        changed, problems = function(files, build)
        print(f"fix {name}: {f'changed {len(changed)} file(s)' if changed else 'nothing to change'}")
        for line in changed + problems:
            print(f"  {line}")
    print("`git diff` shows the changes, `make lint` what is left.")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", type=pathlib.Path, default=ROOT / "build", help="the build folder (default: build)")
    parser.add_argument("--fix", action="store_true", help="correct what is safe to correct, instead of checking")
    parser.add_argument("checks", nargs="*", metavar="CHECK", help=f"default: {' '.join(CHECKS)}")
    args = parser.parse_args(argv)
    if unknown := set(args.checks) - set(CHECKS):
        parser.error(f"no such check: {', '.join(sorted(unknown))}; there are {', '.join(CHECKS)}")
    if args.fix and args.checks:
        parser.error("--fix takes no checks")
    status = 0
    files = repository_files()
    if args.fix:
        try:
            fix(files, args.build.resolve())
        except LintError as error:
            print(f"fix: could not finish: {error}", file=sys.stderr)
            return 2
        return 0
    for name in args.checks or CHECKS:
        try:
            problems = CHECKS[name](files, args.build.resolve())
        except LintError as error:
            print(f"lint {name}: could not run: {error}", file=sys.stderr)
            status = 2
            continue
        print(f"lint {name}: {f'{len(problems)} problem(s)' if problems else 'ok'}")
        for problem in problems:
            print(f"  {problem}")
        status = status or int(bool(problems))
    return status


if __name__ == "__main__":
    sys.exit(main())
