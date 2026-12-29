# SPDX-License-Identifier: GPL-2.0-or-later
"""The third-party files the installer downloads: pinned in toolkit.json by
URL and SHA-256, fetched once into the cache ($NEO3X_CACHE, else
~/.cache/neo3x) and checked every time they are used.

A file can also come from another source: a mirror's base URL, or a local
folder, holding a file of the same name. It must still have the pinned
SHA-256."""
import hashlib
import json
import os
import pathlib
import re
import shutil
import tempfile
import urllib.parse
import urllib.request
import zipfile

ENTRIES = json.loads(pathlib.Path(__file__).with_name("toolkit.json").read_text())


class ToolkitError(RuntimeError):
    pass


def cache_dir():
    base = os.environ.get("NEO3X_CACHE") or pathlib.Path(
        os.environ.get("XDG_CACHE_HOME") or pathlib.Path.home() / ".cache") / "neo3x"
    return pathlib.Path(base) / "toolkit"


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def file_name(entry):
    return pathlib.PurePosixPath(urllib.parse.urlparse(entry["url"]).path).name


def default_source(entry):
    """The base URL of an entry's pinned location."""
    return entry["url"][: -len(file_name(entry))]


def location(entry, source=None):
    """Where to get a file: its pinned URL, or the file of the same name under
    source (a base URL, or a local folder, its file name matched without
    regard to case)."""
    name = file_name(entry)
    if not source:
        return entry["url"]
    if re.match(r"[a-z][a-z0-9+.-]*://", source, re.I):
        return source.rstrip("/") + "/" + name
    folder = pathlib.Path(source).expanduser()
    found = next((p for p in folder.iterdir() if p.name.lower() == name.lower()), None) if folder.is_dir() else None
    if found is None:
        raise ToolkitError(f"{folder} has no {name}")
    return found.resolve().as_uri()


def fetch(name, *, entries=None, cache=None, source=None, log=print):
    """The path of the named file in the cache, downloaded first if needed."""
    entry = (entries or ENTRIES)[name]
    cache = pathlib.Path(cache or cache_dir())
    target = cache / f"{entry['sha256'][:16]}-{file_name(entry)}"
    if target.exists() and sha256(target) == entry["sha256"]:
        return target
    url = location(entry, source)
    cache.mkdir(parents=True, exist_ok=True)
    log(f"downloading {name} {entry['version']} from {url}")
    with tempfile.NamedTemporaryFile(dir=cache, delete=False) as part:
        try:
            with urllib.request.urlopen(url, timeout=60) as response:
                shutil.copyfileobj(response, part)
        except OSError as error:
            os.unlink(part.name)
            raise ToolkitError(f"cannot download {name} from {url}: {error}") from error
    if sha256(part.name) != entry["sha256"]:
        os.unlink(part.name)
        raise ToolkitError(f"{name} from {url} is not {entry['version']}: its SHA-256 differs from the pinned one; "
                           "not used")
    os.replace(part.name, target)
    return target


def read_member(archive, member):
    """A file of a zip archive, its name matched without regard to case."""
    with zipfile.ZipFile(archive) as zipped:
        for info in zipped.infolist():
            if info.filename.upper() == member.upper():
                return zipped.read(info)
    raise ToolkitError(f"{archive} has no {member}")
