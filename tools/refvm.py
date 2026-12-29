# SPDX-License-Identifier: GPL-2.0-or-later
"""The reference VM: real Windows 3.1 (or any DOS disk) under QEMU, driven
with text in and text out, to measure what neo3x has to do.

    refvm.py launch --machine DIR      the reference VM of a neo3x machine
    refvm.py launch [--disk IMG] [--floppy IMG] [--boot a|c] [--gdb PORT]
    refvm.py screen [--png FILE]       exact text (text mode) or OCR
    refvm.py wait TEXT [--timeout S]   until TEXT (a regular expression) shows
    refvm.py type TEXT [--enter]       type characters
    refvm.py keys 'alt-f r ret'        press key combinations
    refvm.py serial [--all]            new serial-port text
    refvm.py snapshot save|load|list [NAME]
    refvm.py int-trace start|stop|read [--vectors 21,2f,31] [--limit N]
    refvm.py status | quit

The disk is never written: launch puts a qcow2 layer over it in the run
folder (default build/tmp/refvm), which also holds the snapshots; launching
another disk starts a new layer.
"""
import argparse
import json
import os
import pathlib
import re
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "setup"))

import qemu  # noqa: E402

DEFAULT_RUN = pathlib.Path(os.environ.get("NEO3X_REFVM_RUN", ROOT / "build/tmp/refvm"))


def machine(args):
    return qemu.Machine(args.run)


def layer_base(layer):
    """The disk a qcow2 layer was made over, or None."""
    done = subprocess.run(["qemu-img", "info", "--output=json", "-U", str(layer)], capture_output=True, text=True)
    if done.returncode:
        return None
    info = json.loads(done.stdout)
    return info.get("full-backing-filename") or info.get("backing-filename")


def launch(args):
    qemu.require_tools()
    run = pathlib.Path(args.run)
    run.mkdir(parents=True, exist_ok=True)
    if args.machine:
        reference = pathlib.Path(args.machine) / "reference"
        args.disk = args.disk or str(reference / "disk.img")
        args.floppy = args.floppy or str(reference / "boot.img")
        args.boot = args.boot or "a"
    disk = None
    if args.disk:
        base = pathlib.Path(args.disk).resolve()
        layer = run / "layer.qcow2"
        if args.fresh or not layer.exists() or layer_base(layer) != str(base):
            layer.unlink(missing_ok=True)
            fmt = "qcow2" if base.suffix == ".qcow2" else "raw"
            subprocess.run(["qemu-img", "create", "-q", "-f", "qcow2", "-b", str(base), "-F", fmt, str(layer)],
                           check=True)
        disk = layer
    if disk is None and not args.floppy:
        raise qemu.QemuError("give --disk or --floppy")
    boot = args.boot or ("a" if args.floppy and not disk else "c")
    command = qemu.qemu_args(run_dir=run, disk=disk, disk_format="qcow2",
                             floppy=pathlib.Path(args.floppy).resolve() if args.floppy else None,
                             boot=boot, memory_mb=args.memory, gdb_port=args.gdb)
    machine(args).launch(command)
    return f"launched (boot {boot}{', gdbstub 127.0.0.1:' + str(args.gdb) if args.gdb else ''})"


def screen(args):
    m = machine(args)
    with m.qmp() as qmp:
        kind, text = qemu.screen_text(qmp, m.run_dir, keep_image=args.png)
    return f"[{kind}]\n{text.rstrip()}"


def wait(args):
    m = machine(args)
    pattern = re.compile(args.text, re.IGNORECASE)
    deadline = time.monotonic() + args.timeout
    text = ""
    while time.monotonic() < deadline:
        with m.qmp() as qmp:
            kind, text = qemu.screen_text(qmp, m.run_dir)
        if pattern.search(text):
            return f"[{kind}] found {args.text!r}\n{text.rstrip()}"
        time.sleep(args.interval)
    raise qemu.QemuError(f"{args.text!r} did not show within {args.timeout:g} s; last screen:\n{text.rstrip()}")


def type_command(args):
    with machine(args).qmp() as qmp:
        qemu.type_text(qmp, args.text + ("\n" if args.enter else ""))
    return "typed"


def keys(args):
    with machine(args).qmp() as qmp:
        qemu.send_keys(qmp, args.sequence)
    return "pressed"


def serial(args):
    return machine(args).serial(everything=args.all)


def snapshot(args):
    with machine(args).qmp() as qmp:
        if args.action == "list":
            return qmp.hmp("info snapshots")
        if not args.name:
            raise qemu.QemuError("snapshot save/load needs a NAME")
        reply = qmp.hmp(f"{'savevm' if args.action == 'save' else 'loadvm'} {args.name}")
        return reply.strip() or f"{args.action}d {args.name}"


def int_trace(args):
    vectors = tuple(int(v, 16) for v in args.vectors.split(","))
    return machine(args).int_trace(args.action, vectors=vectors, limit=args.limit)


def status(args):
    m = machine(args)
    if not m.running():
        return "not running"
    with m.qmp() as qmp:
        state = qmp.command("query-status")
    return f"pid {m.pid()}, {state.get('status')}"


def quit_command(args):
    return "stopped" if machine(args).quit() else "not running"


def build_parser():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--run", default=str(DEFAULT_RUN), help="run folder (default $NEO3X_REFVM_RUN or build/tmp/refvm)")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("launch")
    p.add_argument("--machine", help="a neo3x machine folder: boots its reference disk and floppy")
    p.add_argument("--disk")
    p.add_argument("--floppy")
    p.add_argument("--boot", choices=("a", "c"))
    p.add_argument("--memory", type=int, default=16)
    p.add_argument("--gdb", type=int)
    p.add_argument("--fresh", action="store_true", help="discard the qcow2 layer and its snapshots")
    p.set_defaults(func=launch)

    p = sub.add_parser("screen")
    p.add_argument("--png", help="also keep a screenshot here")
    p.set_defaults(func=screen)

    p = sub.add_parser("wait")
    p.add_argument("text")
    p.add_argument("--timeout", type=float, default=60)
    p.add_argument("--interval", type=float, default=1.0)
    p.set_defaults(func=wait)

    p = sub.add_parser("type")
    p.add_argument("text")
    p.add_argument("--enter", action="store_true")
    p.set_defaults(func=type_command)

    p = sub.add_parser("keys")
    p.add_argument("sequence")
    p.set_defaults(func=keys)

    p = sub.add_parser("serial")
    p.add_argument("--all", action="store_true")
    p.set_defaults(func=serial)

    p = sub.add_parser("snapshot")
    p.add_argument("action", choices=("save", "load", "list"))
    p.add_argument("name", nargs="?")
    p.set_defaults(func=snapshot)

    p = sub.add_parser("int-trace")
    p.add_argument("action", choices=("start", "stop", "read"))
    p.add_argument("--vectors", default="21,2f,31")
    p.add_argument("--limit", type=int, default=200)
    p.set_defaults(func=int_trace)

    sub.add_parser("status").set_defaults(func=status)
    sub.add_parser("quit").set_defaults(func=quit_command)
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        print(args.func(args))
        return 0
    except (qemu.QemuError, OSError, subprocess.SubprocessError) as error:
        print(f"refvm: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
