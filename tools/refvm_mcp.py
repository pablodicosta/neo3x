# SPDX-License-Identifier: GPL-2.0-or-later
"""The reference VM (tools/refvm.py) as a small MCP server on stdio.

JSON-RPC 2.0, one message per line; tools only. Every tool answers in text.
"""
import json
import pathlib
import sys
import traceback

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "setup"))

import refvm  # noqa: E402

NAME, VERSION = "refvm", "0.1"


def _schema(properties=None, required=()):
    return {"type": "object", "properties": properties or {}, "required": list(required)}


_STR = {"type": "string"}
_NUM = {"type": "number"}
_INT = {"type": "integer"}
_BOOL = {"type": "boolean"}

# name -> (description, input schema, argv builder)
TOOLS = {
    "launch": ("Boot the reference VM: a neo3x machine folder (its reference disk and floppy), or a disk image "
               "(never written; a qcow2 layer takes the writes) and/or a boot floppy. Optional gdbstub port.",
               _schema({"machine": _STR, "disk": _STR, "floppy": _STR, "boot": {"type": "string", "enum": ["a", "c"]},
                        "memory_mb": _INT, "gdb_port": _INT, "fresh": _BOOL}),
               lambda a: ["launch"] + (["--machine", a["machine"]] if a.get("machine") else [])
               + (["--disk", a["disk"]] if a.get("disk") else [])
               + (["--floppy", a["floppy"]] if a.get("floppy") else []) + (["--boot", a["boot"]] if a.get("boot") else [])
               + (["--memory", str(a["memory_mb"])] if a.get("memory_mb") else [])
               + (["--gdb", str(a["gdb_port"])] if a.get("gdb_port") else []) + (["--fresh"] if a.get("fresh") else [])),
    "screen_text": ("The screen as text: exact in a text mode, OCR in a graphics mode. png: also save a picture.",
                    _schema({"png": _STR}),
                    lambda a: ["screen"] + (["--png", a["png"]] if a.get("png") else [])),
    "wait_for_text": ("Wait until a regular expression shows on the screen; returns the screen.",
                      _schema({"pattern": _STR, "timeout_s": _NUM}, ["pattern"]),
                      lambda a: ["wait", a["pattern"], "--timeout", str(a.get("timeout_s", 60))]),
    "type_text": ("Type characters (US layout); enter: press Enter after them.",
                  _schema({"text": _STR, "enter": _BOOL}, ["text"]),
                  lambda a: ["type", a["text"]] + (["--enter"] if a.get("enter") else [])),
    "press_keys": ("Press key combinations separated by spaces, e.g. 'alt-f r ret' or 'ctrl-esc'.",
                   _schema({"keys": _STR}, ["keys"]),
                   lambda a: ["keys", a["keys"]]),
    "serial": ("Serial-port (COM1) text since the last call; all: everything.",
               _schema({"all": _BOOL}),
               lambda a: ["serial"] + (["--all"] if a.get("all") else [])),
    "snapshot": ("Save, load or list VM snapshots.",
                 _schema({"action": {"type": "string", "enum": ["save", "load", "list"]}, "name": _STR}, ["action"]),
                 lambda a: ["snapshot", a["action"]] + ([a["name"]] if a.get("name") else [])),
    "int_trace": ("Protected-mode software interrupts of the guest (QEMU -d int): start, stop, or read the "
                  "calls with their registers.",
                  _schema({"action": {"type": "string", "enum": ["start", "stop", "read"]}, "vectors": _STR,
                           "limit": _INT}, ["action"]),
                  lambda a: ["int-trace", a["action"], "--vectors", a.get("vectors", "21,2f,31"),
                             "--limit", str(a.get("limit", 200))]),
    "status": ("Whether the VM runs.", _schema(), lambda a: ["status"]),
    "quit": ("Stop the VM.", _schema(), lambda a: ["quit"]),
}


def call_tool(name, arguments):
    import contextlib
    import io
    description, schema, build = TOOLS[name]
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = refvm.main(build(arguments or {}))
    text = (out.getvalue() + err.getvalue()).strip() or "(no output)"
    return {"content": [{"type": "text", "text": text}], "isError": code != 0}


def handle(message):
    method, ident = message.get("method"), message.get("id")
    if ident is None:
        return None  # a notification
    if method == "initialize":
        version = message.get("params", {}).get("protocolVersion", "2025-06-18")
        result = {"protocolVersion": version, "capabilities": {"tools": {}},
                  "serverInfo": {"name": NAME, "version": VERSION}}
    elif method == "ping":
        result = {}
    elif method == "tools/list":
        result = {"tools": [{"name": name, "description": d, "inputSchema": s} for name, (d, s, _) in TOOLS.items()]}
    elif method == "tools/call":
        params = message.get("params", {})
        if params.get("name") not in TOOLS:
            return {"jsonrpc": "2.0", "id": ident, "error": {"code": -32602, "message": "unknown tool"}}
        try:
            result = call_tool(params["name"], params.get("arguments"))
        except Exception:  # report, keep serving
            result = {"content": [{"type": "text", "text": traceback.format_exc()}], "isError": True}
    else:
        return {"jsonrpc": "2.0", "id": ident, "error": {"code": -32601, "message": f"no method {method}"}}
    return {"jsonrpc": "2.0", "id": ident, "result": result}


def main():
    for line in sys.stdin:
        if not line.strip():
            continue
        try:
            reply = handle(json.loads(line))
        except ValueError:
            reply = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "parse error"}}
        if reply is not None:
            sys.stdout.write(json.dumps(reply) + "\n")
            sys.stdout.flush()


if __name__ == "__main__":
    main()
