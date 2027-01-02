# SPDX-License-Identifier: GPL-2.0-or-later
"""QEMU for the neo3x installer and the reference VM.

A headless i386 PC under TCG with a QMP socket, the first serial port in a
file and optionally a gdbstub. The flow (QEMU without a display, milestones
on the serial port, screen text through a screendump and tesseract) follows
Neo98's installer, tools/setup_win98.py (qemu_args, capture_screen,
screen_text); this module speaks QMP instead of the human monitor.

Text comes first, pictures last: in a VGA text mode the screen is read out of
video memory exactly; only a graphics mode goes through OCR.
"""
import json
import os
import pathlib
import re
import shutil
import signal
import socket
import subprocess
import tempfile
import time


class QemuError(RuntimeError):
    pass


def qemu_args(*, run_dir, disk=None, disk_format="raw", floppy=None, cdrom=None, boot="c", memory_mb=16,
              cpu="pentium", gdb_port=None, no_reboot=False, disk_snapshot=False, accel="tcg",
              floppy_snapshot=True):
    """The command line of the reference PC: no display, no network.
    disk_snapshot: writes to the disk go to a temporary layer; floppy_snapshot: the same for the floppy
    accel: "tcg" emulates the processor, without checking the limits and rights
    of segments; "kvm" runs on the real one, which does."""
    run_dir = pathlib.Path(run_dir)
    args = ["qemu-system-i386", "-M", "pc", "-accel", accel, "-cpu", cpu, "-m", str(memory_mb), "-smp", "1",
            "-vga", "std", "-nic", "none", "-display", "none",
            "-serial", f"file:{run_dir / 'serial.log'}",
            "-qmp", f"unix:{run_dir / 'qmp.sock'},server=on,wait=off",
            "-pidfile", str(run_dir / "qemu.pid"),
            "-D", str(run_dir / "qemu.log")]
    if disk is not None:
        args += ["-drive", f"file={disk},format={disk_format},if=ide,index=0" + (",snapshot=on" if disk_snapshot else "")]
    if cdrom is not None:
        args += ["-drive", f"file={cdrom},format=raw,media=cdrom,if=ide,index=2,readonly=on"]
    if floppy is not None:
        args += ["-drive", f"file={floppy},format=raw,if=floppy,index=0" + (",snapshot=on" if floppy_snapshot else "")]
    args += ["-boot", f"order={boot}"]
    if gdb_port:
        args += ["-gdb", f"tcp:127.0.0.1:{int(gdb_port)}"]
    if no_reboot:
        args.append("-no-reboot")
    return args


class Qmp:
    """One QMP connection: the greeting, qmp_capabilities, then commands."""

    def __init__(self, path, timeout=10.0):
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.settimeout(timeout)
        self.socket.connect(str(path))
        self.buffer = b""
        self._message()  # greeting
        self.command("qmp_capabilities")

    def close(self):
        self.socket.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def _message(self):
        while b"\n" not in self.buffer:
            chunk = self.socket.recv(65536)
            if not chunk:
                raise QemuError("QMP closed the connection")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return json.loads(line)

    def command(self, name, **arguments):
        request = {"execute": name}
        if arguments:
            request["arguments"] = arguments
        self.socket.sendall(json.dumps(request).encode() + b"\n")
        while True:
            reply = self._message()
            if "event" in reply:
                continue
            if "error" in reply:
                raise QemuError(f"{name}: {reply['error'].get('desc', reply['error'])}")
            return reply.get("return")

    def hmp(self, line):
        return self.command("human-monitor-command", **{"command-line": line})


# QMP send-key names for the characters `type_text` types; a second entry
# means the character needs Shift.
_PLAIN = {" ": "spc", "\n": "ret", "\t": "tab", "-": "minus", "=": "equal", "[": "bracket_left",
          "]": "bracket_right", "\\": "backslash", ";": "semicolon", "'": "apostrophe", "`": "grave_accent",
          ",": "comma", ".": "dot", "/": "slash"}
_SHIFTED = {"!": "1", "@": "2", "#": "3", "$": "4", "%": "5", "^": "6", "&": "7", "*": "8", "(": "9", ")": "0",
            "_": "minus", "+": "equal", "{": "bracket_left", "}": "bracket_right", "|": "backslash",
            ":": "semicolon", '"': "apostrophe", "~": "grave_accent", "<": "comma", ">": "dot", "?": "slash"}
_ALIASES = {"enter": "ret", "return": "ret", "space": "spc", "escape": "esc", "del": "delete", "bs": "backspace",
            "pgup": "pgup", "pgdn": "pgdn", "win": "meta_l", "lshift": "shift", "rshift": "shift_r"}


def char_keys(char):
    if char.isascii() and char.isalpha():
        return ["shift", char.lower()] if char.isupper() else [char]
    if char.isascii() and char.isdigit():
        return [char]
    if char in _PLAIN:
        return [_PLAIN[char]]
    if char in _SHIFTED:
        return ["shift", _SHIFTED[char]]
    raise QemuError(f"no key types {char!r}")


def combo_keys(combo):
    """'alt-f', 'ctrl-alt-delete', 'f1', 'ret' -> QMP key names."""
    return [_ALIASES.get(part.lower(), part.lower()) for part in combo.split("-") if part]


def _keys_argument(names):
    return [{"type": "qcode", "data": name} for name in names]


def send_combo(qmp, names, hold_ms=60):
    qmp.command("send-key", keys=_keys_argument(names), **{"hold-time": hold_ms})


def type_text(qmp, text, delay=0.04):
    for char in text:
        send_combo(qmp, char_keys(char))
        time.sleep(delay)


def send_keys(qmp, sequence, delay=0.15):
    """A space-separated sequence of combos: 'alt-f r ret'."""
    for combo in sequence.split():
        send_combo(qmp, combo_keys(combo))
        time.sleep(delay)


# The BIOS data area tells the text mode apart: the mode at 449h, the
# columns at 44Ah and the last row at 484h.
_CP437_HIGH = ("ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜ¢£¥₧ƒáíóúñÑªº¿⌐¬½¼¡«»░▒▓│┤╡╢╖╕╣║╗╝╜╛┐└┴┬├─┼╞╟╚╔╩╦╠═╬╧╨╤╥╙╘╒╓╫╪┘┌"
               "█▄▌▐▀αßΓπΣσµτΦΘΩδ∞φε∩≡±≥≤⌠⌡÷≈°∙·√ⁿ²■\u00a0")


def _decode_cp437(data):
    out = []
    for byte in data:
        if byte >= 0x80:
            out.append(_CP437_HIGH[byte - 0x80])
        elif byte < 0x20:
            out.append(" ")
        else:
            out.append(chr(byte))
    return "".join(out)


def read_memory(qmp, address, size):
    with tempfile.TemporaryDirectory() as folder:
        path = pathlib.Path(folder) / "memory.bin"
        qmp.command("pmemsave", val=address, size=size, filename=str(path))
        return path.read_bytes()


def text_mode_screen(qmp):
    """The screen as exact text if the guest is in a VGA text mode, else None."""
    bios = read_memory(qmp, 0x449, 0x3C)
    mode, columns, last_row = bios[0], bios[1] | bios[2] << 8, bios[0x484 - 0x449]
    if mode not in (0, 1, 2, 3, 7) or not 40 <= columns <= 132:
        return None
    rows = last_row + 1 if 24 <= last_row <= 59 else 25
    base = 0xB0000 if mode == 7 else 0xB8000
    cells = read_memory(qmp, base, columns * rows * 2)
    lines = [_decode_cp437(cells[row * columns * 2:(row + 1) * columns * 2:2]).rstrip() for row in range(rows)]
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines)


def screendump(qmp, path):
    path = pathlib.Path(path)
    path.unlink(missing_ok=True)
    qmp.command("screendump", filename=str(path), format="png")
    return path


def ocr(image, psm=None, timeout=20):
    command = ["tesseract", str(image), "stdout"]
    if psm:
        command += ["--psm", str(psm)]
    done = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    return done.stdout


def screen_text(qmp, work_dir, keep_image=None):
    """Exact text in a text mode; otherwise OCR of a screendump. Returns (kind, text)."""
    text = text_mode_screen(qmp)
    if text is not None and keep_image is None:
        return "text", text
    image = screendump(qmp, keep_image or pathlib.Path(work_dir) / "screen.png")
    try:
        if text is not None:
            return "text", text
        return "ocr", ocr(image)
    finally:
        if keep_image is None:
            image.unlink(missing_ok=True)


# QEMU's `-d int` log (target/i386 do_interrupt_all) writes, in protected
# mode, one line per interrupt and then the CPU state.
_INT_LINE = re.compile(r"^\s*\d+: v=([0-9a-f]{2}) e=([0-9a-f]{4}) i=(\d) cpl=(\d) IP=([0-9a-f]{4}):([0-9a-f]+)")
_REGS = re.compile(r"\b(EAX|EBX|ECX|EDX|ESI|EDI|EBP|ESP)=([0-9a-f]{8})")
_SEG = re.compile(r"^(ES|CS|SS|DS|FS|GS) =([0-9a-f]{4})")


def parse_int_log(lines, vectors=(0x21, 0x2F, 0x31), software_only=True):
    """Software interrupts of the guest in protected mode, one dict each."""
    entry = None
    for raw in lines:
        line = raw.rstrip("\n")
        match = _INT_LINE.match(line)
        if match:
            if entry is not None:
                yield entry
            vector, error, is_int, cpl, cs, ip = match.groups()
            vector = int(vector, 16)
            keep = vector in vectors and (is_int == "1" or not software_only)
            entry = {"v": vector, "cpl": int(cpl), "cs": int(cs, 16), "ip": int(ip, 16)} if keep else None
            continue
        if entry is None:
            continue
        for name, value in _REGS.findall(line):
            entry.setdefault(name.lower(), int(value, 16))
        seg = _SEG.match(line)
        if seg:
            entry.setdefault(seg.group(1).lower(), int(seg.group(2), 16))
    if entry is not None:
        yield entry


def format_int(entry):
    ax = entry.get("eax", 0) & 0xFFFF
    parts = [f"INT {entry['v']:02X}", f"AX={ax:04X}"]
    for name in ("ebx", "ecx", "edx", "esi", "edi"):
        if name in entry:
            parts.append(f"{name[1:].upper()}={entry[name] & 0xFFFF:04X}")
    for name in ("ds", "es"):
        if name in entry:
            parts.append(f"{name.upper()}={entry[name]:04X}")
    parts.append(f"from {entry['cs']:04X}:{entry['ip']:04X} cpl{entry['cpl']}")
    return " ".join(parts)


class Machine:
    """A running QEMU described by a run folder (sockets, logs, state)."""

    def __init__(self, run_dir):
        self.run_dir = pathlib.Path(run_dir)

    @property
    def state_path(self):
        return self.run_dir / "state.json"

    def state(self):
        try:
            return json.loads(self.state_path.read_text())
        except (OSError, ValueError):
            return {}

    def save_state(self, **changes):
        state = self.state()
        state.update(changes)
        self.state_path.write_text(json.dumps(state, indent=1))

    def pid(self):
        try:
            pid = int((self.run_dir / "qemu.pid").read_text().strip())
            os.kill(pid, 0)
            return pid
        except (OSError, ValueError):
            return None

    def running(self):
        return self.pid() is not None and (self.run_dir / "qmp.sock").exists()

    def launch(self, args, wait=10.0):
        if self.running():
            raise QemuError(f"a VM already runs in {self.run_dir}")
        self.run_dir.mkdir(parents=True, exist_ok=True)
        for name in ("qmp.sock", "qemu.pid", "serial.log", "int.log"):
            (self.run_dir / name).unlink(missing_ok=True)
        with open(self.run_dir / "qemu.out", "wb") as out:
            # QEMU's temporary layer for a disk goes to the run folder too.
            subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                             start_new_session=True, env={**os.environ, "TMPDIR": str(self.run_dir.resolve())})
        deadline = time.monotonic() + wait
        while time.monotonic() < deadline:
            if (self.run_dir / "qmp.sock").exists():
                try:
                    with self.qmp():
                        self.save_state(args=args, serial_offset=0)
                        return
                except OSError:
                    pass
            time.sleep(0.1)
        raise QemuError("QEMU did not start: " + (self.run_dir / "qemu.out").read_text(errors="replace")[-2000:])

    def qmp(self):
        return Qmp(self.run_dir / "qmp.sock")

    def serial(self, everything=False):
        """Serial-port text that arrived since the last call (or all of it)."""
        path = self.run_dir / "serial.log"
        data = path.read_bytes() if path.exists() else b""
        start = 0 if everything else min(self.state().get("serial_offset", 0), len(data))
        self.save_state(serial_offset=len(data))
        return data[start:].decode("cp437", errors="replace")

    def int_trace(self, action, vectors=(0x21, 0x2F, 0x31), limit=200):
        log = self.run_dir / "int.log"
        if action == "start":
            log.unlink(missing_ok=True)
            with self.qmp() as qmp:
                qmp.hmp(f"logfile {log}")
                qmp.hmp("log int")
            return "tracing interrupts"
        if action == "stop":
            with self.qmp() as qmp:
                qmp.hmp("log none")
        if not log.exists():
            return ""
        with open(log, errors="replace") as lines:
            entries = [format_int(entry) for entry in parse_int_log(lines, vectors)]
        shown = entries[-limit:] if limit else entries
        header = f"{len(entries)} calls" + (f", last {len(shown)}" if len(shown) < len(entries) else "")
        return "\n".join([header, *shown])

    def quit(self, timeout=5.0):
        pid = self.pid()
        if pid is None:
            return False
        try:
            with self.qmp() as qmp:
                qmp.command("quit")
        except (OSError, QemuError):
            os.kill(pid, signal.SIGTERM)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline and self.pid() is not None:
            time.sleep(0.1)
        if self.pid() is not None:
            os.kill(pid, signal.SIGKILL)
        (self.run_dir / "qmp.sock").unlink(missing_ok=True)
        return True


def require_tools(names=("qemu-system-i386", "qemu-img", "tesseract")):
    missing = [name for name in names if shutil.which(name) is None]
    if missing:
        raise QemuError(f"these programs are not installed, and neo3x needs them: {', '.join(missing)}")
