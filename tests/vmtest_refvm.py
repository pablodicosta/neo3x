# SPDX-License-Identifier: GPL-2.0-or-later
"""The reference VM, live: boots a DOS floppy under QEMU and drives it with
tools/refvm.py and its MCP server. Run by `make test-vm`.

Needs QEMU and NEO3X_DOS_FLOPPY, a DOS boot floppy image that reaches an
A:\\> prompt (set it in test.local.mk). A Microsoft startup menu is answered
with its "without CD-ROM support" entry."""
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import unittest

import originals

ROOT = pathlib.Path(__file__).resolve().parent.parent
RUN = ROOT / "build/tmp/vmtest-refvm"
FLOPPY = os.environ.get("NEO3X_DOS_FLOPPY", "")
ENV = dict(os.environ, NEO3X_REFVM_RUN=str(RUN))


def refvm(*args, check=True, timeout=180):
    done = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "refvm.py"), *args],
                          capture_output=True, text=True, timeout=timeout, env=ENV)
    if check and done.returncode:
        raise AssertionError(f"refvm {' '.join(args)} failed:\n{done.stdout}{done.stderr}")
    return done.stdout


def mcp(*calls):
    """Runs the MCP server, sends initialize and the tool calls, returns their texts."""
    messages = [{"jsonrpc": "2.0", "id": 0, "method": "initialize",
                 "params": {"protocolVersion": "2025-06-18", "capabilities": {},
                            "clientInfo": {"name": "vmtest", "version": "0"}}},
                {"jsonrpc": "2.0", "method": "notifications/initialized"}]
    messages += [{"jsonrpc": "2.0", "id": n, "method": "tools/call", "params": {"name": name, "arguments": args}}
                 for n, (name, args) in enumerate(calls, 1)]
    done = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "refvm_mcp.py")],
                          input="".join(json.dumps(m) + "\n" for m in messages),
                          capture_output=True, text=True, timeout=120, env=ENV)
    replies = {r["id"]: r for r in map(json.loads, done.stdout.splitlines())}
    texts = []
    for n in range(1, len(calls) + 1):
        result = replies[n]["result"]
        if result["isError"]:
            raise AssertionError(f"MCP {calls[n - 1][0]} failed: {result['content'][0]['text']}")
        texts.append(result["content"][0]["text"])
    return texts


def digest(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


@unittest.skipUnless(shutil.which("qemu-system-i386") and shutil.which("qemu-img"), "needs QEMU")
@unittest.skipUnless(FLOPPY and pathlib.Path(FLOPPY).is_file(),
                     "set NEO3X_DOS_FLOPPY to a DOS boot floppy image (in test.local.mk)")
class RefVmOnDosFloppy(unittest.TestCase):
    WHEN_CHANGED = originals.REFERENCE_PC

    def setUp(self):
        refvm("quit", check=False)
        shutil.rmtree(RUN, ignore_errors=True)
        RUN.mkdir(parents=True)
        self.disk = RUN / "base.qcow2"
        subprocess.run(["qemu-img", "create", "-q", "-f", "qcow2", str(self.disk), "20M"], check=True)
        self.disk_digest, self.floppy_digest = digest(self.disk), digest(FLOPPY)
        self.addCleanup(refvm, "quit", check=False)

    def test_dos_session(self):
        self.assertIn("launched", refvm("launch", "--disk", str(self.disk), "--floppy", FLOPPY, "--boot", "a"))
        self.assertIn("running", refvm("status"))

        # The question below the menu: its title may be there before the choices are.
        screen = refvm("wait", r"A:\\>|Enter a choice", "--timeout", "120")
        menu = re.search(r"(\d)\.\s+Start computer without CD-ROM", screen)
        if menu:
            refvm("keys", f"{menu.group(1)} ret")
            screen = refvm("wait", r"A:\\>", "--timeout", "120")
        self.assertTrue(screen.startswith("[text]"), "a text-mode screen is read exactly, without OCR")

        refvm("type", "ver", "--enter")
        screen = refvm("wait", r"A:\\>ver\s*\n(\s*\n)*.*(version|dos)", "--timeout", "30")
        self.assertRegex(screen, r"(?i)version|dos")

        refvm("snapshot", "save", "prompt")
        self.assertIn("prompt", refvm("snapshot", "list"))
        refvm("type", "echo NEO3X_CHANGED", "--enter")
        refvm("wait", r"\nNEO3X_CHANGED", "--timeout", "30")
        refvm("snapshot", "load", "prompt")
        self.assertNotIn("NEO3X_CHANGED", refvm("screen"), "loading a snapshot restores the screen")

        self.assertEqual(refvm("int-trace", "start").strip(), "tracing interrupts")
        refvm("int-trace", "stop")
        refvm("serial")

        status, screen_text = mcp(("status", {}), ("screen_text", {}))
        self.assertIn("running", status)
        self.assertIn("A:\\>", screen_text)

        self.assertIn("stopped", refvm("quit"))
        self.assertIn("not running", refvm("status"))
        self.assertEqual(digest(self.disk), self.disk_digest, "the disk given to launch is never written")
        self.assertEqual(digest(FLOPPY), self.floppy_digest, "the floppy is never written")


if __name__ == "__main__":
    unittest.main()
