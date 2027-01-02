# SPDX-License-Identifier: GPL-2.0-or-later
"""What the original Windows answers and shows in the VM tests, recorded once: it always does the same. A
recording is made again when something that it depends on has changed: the test program, the files and disks it gets,
the Windows it runs on, or the tool that runs it. `make record` throws all away, and the next run makes them anew.

What depends on the time is not recorded (vmtest_timing.py).

They are in build/tmp/originals, which `make clean` keeps, and never in git: the pictures show Microsoft's work."""
import contextlib
import fcntl
import functools
import hashlib
import inspect
import json
import pathlib
import shutil
import sys
import tempfile
import time
import typing

ROOT = pathlib.Path(__file__).resolve().parent.parent
FOLDER = ROOT / "build/tmp/originals"
KEY, TEXT = "key.json", "text.txt"
AT_ONCE = 6  # recordings
REFERENCE_PC = ("tools/refvm.py", "tools/refvm_mcp.py", "setup/qemu.py")  # the tools for working with the original by hand


class Recording(typing.NamedTuple):
    text: str
    folder: pathlib.Path  # with the pictures


@functools.cache
def digest(path):
    """Of a file, or of all that is in a folder; with the mark that says whether it may be written"""
    path = pathlib.Path(path)
    files = [path] if path.is_file() else sorted(p for p in path.rglob("*") if p.is_file() and p.parent.name != "__pycache__")
    parts = [(str(p.relative_to(path)), p.stat().st_mode & 0o200, hashlib.sha256(p.read_bytes()).hexdigest()) for p in files]
    return hashlib.sha256(json.dumps(parts).encode()).hexdigest()[:20]


def described(value):
    """An argument of a run, as it goes into the key: files by what is in them, not by where they are"""
    if isinstance(value, pathlib.Path):
        return f"{value.name} {digest(value)}"
    if isinstance(value, dict):
        return {str(key): described(one) for key, one in value.items()}
    return [described(one) for one in value] if isinstance(value, (list, tuple)) else value


@contextlib.contextmanager
def alone(folder):
    """Other processes that want the same wait, and find it done."""
    folder.parent.mkdir(parents=True, exist_ok=True)
    with open(folder.with_name(f".{folder.name}.lock"), "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        yield


@contextlib.contextmanager
def one_of_few():
    """The original never rests, and some of what it does depends on the time: on a busy PC it would be recorded wrongly."""
    while True:
        for number in range(AT_ONCE):
            with open(FOLDER / f".slot-{number}.lock", "w") as lock:
                try:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                except BlockingIOError:
                    continue
                yield
                return
        time.sleep(0.5)


def kept(name, key, make, is_good=lambda made: True):
    """The folder of this name, as it was made with this key. make(folder) fills a new one; what is not good is only
    kept beside it, to look at, and made again the next time."""
    folder, key = FOLDER / name, json.dumps(key, indent=1, sort_keys=True)
    with alone(folder):
        if (folder / KEY).is_file() and (folder / KEY).read_text() == key:
            return folder
        with one_of_few(), tempfile.TemporaryDirectory(prefix="new-", dir=folder.parent) as new:
            print(f"recording {name}", file=sys.stderr, flush=True)
            work = pathlib.Path(new) / folder.name
            work.mkdir()
            make(work)
            place = folder if is_good(work) else folder.with_name(f"{folder.name}-not-good")
            shutil.rmtree(place, ignore_errors=True)
            (work / KEY).write_text(key)
            work.rename(place)
        return place


def record(name, tool, machine, program, files=(), is_good=lambda text: True, **options):
    """tool.run(machine, [program], files, **options) for one program, with its pictures: a Recording"""
    def make(folder):
        pictures = {"pictures": folder} if "pictures" in inspect.signature(tool.run).parameters else {}
        text = tool.run(machine, [program], files=files, **pictures, **options)[program.name]
        (folder / TEXT).write_text(text, encoding="cp437")
    folder = kept(name, key_of(tool, machine, program, files, options), make, lambda made: is_good(read(made)))
    return Recording(read(folder), folder)


def record_all(name, tool, machine, programs, files=(), system=None, is_good=lambda program, text: True, **options):
    """{program's file name: what it answered}, for programs without pictures. Those that have no recording run together."""
    system = system or {}
    keys = {p: key_of(tool, machine, p, files, {**options, "system": system.get(p.name, ())}) for p in programs}
    missing = [p for p in programs if not is_current(f"{name}/{p.stem.lower()}", keys[p])]
    measured = tool.run(machine, missing, files=files, system=system, **options) if missing else {}
    results = {}
    for program in programs:
        def make(folder, program=program):
            (folder / TEXT).write_text(measured[program.name], encoding="cp437")
        results[program.name] = read(kept(f"{name}/{program.stem.lower()}", keys[program], make,
                                          lambda made, program=program: is_good(program, read(made))))
    return results


def key_of(tool, machine, program, files, options):
    return {"tool": digest(tool.__file__), "windows": digest(pathlib.Path(machine) / "drive_c/WINDOWS"), "program": described(program),
            "files": described(files), "options": described(options)}


def is_current(name, key):
    found = FOLDER / name / KEY
    return found.is_file() and found.read_text() == json.dumps(key, indent=1, sort_keys=True)


def read(folder):
    return (folder / TEXT).read_text(encoding="cp437")
