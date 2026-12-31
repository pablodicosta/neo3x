# SPDX-License-Identifier: GPL-2.0-or-later
"""Runs programs on the original Windows 3.1 with 256 colours, to learn what
neo3x has to do there.

    w31s3.py --machine DIR --drivers DIR [--with FILE ...] PROGRAM.EXE ...

As tools/w31run.py, but in DOSBox-X, which imitates a graphics card of S3, and
with a display driver of S3 (docs/DRIVERS.md, "256 colours"): 640x480 pixels, in
386 Enhanced mode, because these drivers refuse Standard mode. --drivers is a
folder with the driver (one .DRV, one .386, one .3GR) from the user's own files.
Each program gets a copy of the machine's drive C: and an emulator of its own.

A program asks for keys and pictures as for w31run.py, in C:\\INPUT.TXT, because
there is no serial port. A picture is NAME.ppm, and NAME.num has the number of
each pixel's colour, then the palette: 3 bytes of 6 bits for each of 256.

DOSBox-X has to be built with the patches of the DOSBox-X MCP (docs/DEVTOOLS.md);
NEO3X_DOSBOX_X says where it is."""
import concurrent.futures
import json
import os
import pathlib
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools")]

import w31run  # noqa: E402

DOSBOX_X = os.environ.get("NEO3X_DOSBOX_X") or str(pathlib.Path.home() / "src/devtools/dosbox-x/src/dosbox-x")
WIDTH, HEIGHT, COLORS = 640, 480, 256
AT_ONCE = 4  # emulators
# DOSBox-X's keys, by QMP's names, in the order of their numbers from 1 on
KEYS = ("1 2 3 4 5 6 7 8 9 0 q w e r t y u i o p a s d f g h j k l z x c v b n m f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12 esc tab "
        "backspace ret spc alt alt_r ctrl ctrl_r shift shift_r caps_lock scroll_lock num_lock grave_accent minus equal backslash "
        "bracket_left bracket_right semicolon apostrophe dot comma slash less print pause insert home pgup delete end pgdn left up "
        "down right kp_1 kp_2 kp_3 kp_4 kp_5 kp_6 kp_7 kp_8 kp_9 kp_0 kp_divide kp_multiply").split()
KEY_NUMBERS = {w31run.SCAN_CODES[name]: number for number, name in enumerate(KEYS, 1) if name in w31run.SCAN_CODES}
KEY_TIME = 30_000  # microseconds from one to the next
CONFIGURATION = """[sdl]
output=surface
[dosbox]
machine=svga_s3trio
memsize=16
quit warning=false
[cpu]
core=normal
cputype=pentium
cycles=max
[serial]
serial1=disabled
serial2=disabled
[autoexec]
@echo off
mount c "{drive_c}"
c:
set PATH=C:\\WINDOWS
set TEMP=C:\\WINDOWS\\TEMP
cd \\WINDOWS
win /3
exit
"""


class S3Error(RuntimeError):
    pass


def driver_files(folder):
    """{"drv": the display driver, "386": its virtual device, "3gr": its grabber}"""
    found = {}
    for kind in ("drv", "386", "3gr"):
        files = [file for file in pathlib.Path(folder).iterdir() if file.suffix.lower() == f".{kind}"]
        if len(files) != 1:
            raise S3Error(f"{folder} has to have one .{kind.upper()} file of an S3 driver, but has {len(files)}")
        found[kind] = files[0]
    return found


def system_ini(text, driver):
    """SYSTEM.INI for this driver with 256 colours."""
    for section, key, kind in (("boot", "display.drv", "drv"), ("boot", "386grabber", "3gr"), ("386Enh", "display", "386")):
        line = re.search(rf"(?ims)^\[{section}\][^\[]*?^{re.escape(key)}=([^\n]*)", text)
        if not line:
            raise S3Error(f"SYSTEM.INI has no line {key}= in its section [{section}]")
        text = text[:line.start(1)] + driver[kind].name + text[line.end(1):]
    return f"{text.rstrip()}\n\n[display]\nscreen-size={WIDTH}\ncolor-format=8\ndpi=96\n"


def key_events(codes):
    """The companion's events for scan codes, all in one request: it lets go of all keys at the end of each."""
    return [{"at": place * KEY_TIME, "order": place, "kind": "key_break" if code & 0x80 else "key_make",
             "key_id": KEY_NUMBERS[code & ~0x80]} for place, code in enumerate(codes)]


def picture_of(snapshot):
    """(the number of each pixel's colour, the palette) of what the companion gives."""
    size = (snapshot["width"], snapshot["height"], snapshot["bpp"])
    if size != (WIDTH, HEIGHT, 8):
        raise S3Error(f"the screen has {size[0]}x{size[1]} pixels of {size[2]} bits, and not {WIDTH}x{HEIGHT} of 8")
    memory, start, line = bytes.fromhex(snapshot["raw_hex"]), snapshot["start_address"], snapshot["pitch"]
    return (b"".join(memory[start + y * line:start + y * line + WIDTH] for y in range(HEIGHT)), bytes.fromhex(snapshot["dac_hex"]))


def ppm(numbers, palette):
    """A picture with 8 bits a colour; the card's 6 bits become the highest, and the rest repeats them."""
    colors = [bytes(part << 2 | part >> 4 for part in palette[i * 3:i * 3 + 3]) for i in range(COLORS)]
    return b"P6\n%d %d\n255\n" % (WIDTH, HEIGHT) + b"".join(colors[number] for number in numbers)


class Companion:
    """What the patches of the DOSBox-X MCP let others ask of the emulator: JSON behind its length, on a socket."""

    def __init__(self, pid, token):
        self.path = pathlib.Path(os.environ.get("XDG_RUNTIME_DIR") or f"/tmp/dosbox-x-mcp-{os.getuid()}") / f"dosbox-x-mcp-{pid}.sock"
        self.token = token

    def ask(self, operation, **payload):
        message = {"protocol": 2, "type": "request", "request_id": uuid.uuid4().hex, "token": self.token,
                   "operation": operation, "payload": payload}
        body = json.dumps(message, sort_keys=True, separators=(",", ":")).encode()
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as connection:
            connection.settimeout(20)
            connection.connect(str(self.path))
            with connection.makefile("rwb") as stream:
                stream.write(struct.pack("<I", len(body)) + body)
                stream.flush()
                answer = json.loads(stream.read(struct.unpack("<I", stream.read(4))[0]))
        if answer.get("status") != "ok":
            raise S3Error(f"DOSBox-X refused {operation}: {answer.get('error')}")
        return answer.get("result") or {}


def serve(companion, wish, pictures):
    """Does what a program asks for."""
    if wish.startswith("@picture "):
        if not pictures:
            raise S3Error(f'a program asked for "{wish}", but no folder for pictures was given')
        numbers, palette = picture_of(companion.ask("video_snapshot", after_frames=1, max_bytes=1 << 20))
        base = pathlib.Path(pictures) / wish.split()[1]
        base.with_suffix(".num").write_bytes(numbers + palette)
        base.with_suffix(".ppm").write_bytes(ppm(numbers, palette))
        wish = w31run.ESCAPE
    if wish.startswith("@wait "):  # tenths of a second
        time.sleep(int(wish.split()[1]) / 10)
        return
    for step in w31run.steps(wish):
        kind, *codes = step.split()
        if kind != "@keys":
            raise S3Error(f'a program asked for "{wish}": only keys and pictures work in DOSBox-X')
        companion.ask("run_timeline", clock="pic_us", events=key_events([int(code, 16) for code in codes]),
                      expire_after_pic_us=20_000_000)


def run_one(machine, program, files, driver, timeout, pictures, folder):
    """The text of the program's RESULT.TXT. The folder is a new one, for this program alone."""
    drive_c = folder / "drive_c"
    shutil.copytree(pathlib.Path(machine) / "drive_c", drive_c)
    windows = drive_c / "WINDOWS"
    for file in (program, *files):
        shutil.copy(file, windows / file.name.upper())
    for file in driver.values():
        shutil.copy(file, windows / "SYSTEM")
    ini = system_ini(w31run.shell_ini(machine, program.name.upper()), driver)
    (windows / "SYSTEM.INI").write_text(ini, encoding="cp437", newline="\r\n")
    (folder / "dosbox-x.conf").write_text(CONFIGURATION.format(drive_c=drive_c))
    token, result = uuid.uuid4().hex, drive_c / "RESULT.TXT"
    environment = {**os.environ, "DOSBOX_X_MCP_TOKEN": token, "SDL_VIDEODRIVER": "dummy", "SDL_AUDIODRIVER": "dummy"}
    end = time.monotonic() + timeout
    with open(folder / "said.txt", "w") as said, subprocess.Popen(
            [DOSBOX_X, "-conf", str(folder / "dosbox-x.conf")], cwd=folder, env=environment, stdin=subprocess.DEVNULL,
            stdout=said, stderr=said) as process:
        try:
            companion, served = Companion(process.pid, token), 0
            wishes, answers = drive_c / "INPUT.TXT", drive_c / "SERVED.TXT"
            while process.poll() is None:
                lines = wishes.read_text().splitlines(keepends=True) if wishes.exists() else []
                while served < len(lines) and lines[served].endswith("\n"):
                    serve(companion, lines[served].strip(), pictures)
                    served += 1
                    with answers.open("ab") as file:  # a session waits for it (ask.inc)
                        file.write(b".")
                if time.monotonic() > end:
                    so_far = result.read_text(encoding="cp437") if result.exists() else ""
                    raise S3Error(f"{program.name} did not end within {timeout} seconds. So far:\n{so_far}")
                time.sleep(0.02)
        finally:
            process.kill()
    if not result.exists():
        raise S3Error(f"{program.name} wrote no C:\\RESULT.TXT. DOSBox-X said last:\n{(folder / 'said.txt').read_text(errors='replace')[-600:]}")
    return result.read_text(encoding="cp437")


def run(machine, programs, drivers, files=(), timeout=60.0, pictures=None):
    """{program: the text of its RESULT.TXT}, with the driver in the folder `drivers`.
    pictures: the folder for the pictures that programs ask for"""
    if not pathlib.Path(DOSBOX_X).is_file():
        raise S3Error(f"there is no DOSBox-X at {DOSBOX_X}; docs/DEVTOOLS.md says how to build it, and NEO3X_DOSBOX_X where it is")
    driver = driver_files(drivers)
    files = [pathlib.Path(file) for file in files]
    with tempfile.TemporaryDirectory(prefix="neo3x-w31s3-") as folder, concurrent.futures.ThreadPoolExecutor(AT_ONCE) as pool:
        def one(program):
            own = pathlib.Path(tempfile.mkdtemp(dir=folder))
            return program.name.upper(), run_one(machine, program, files, driver, timeout, pictures, own)
        return dict(pool.map(one, [pathlib.Path(program) for program in programs]))


def main(argv=None):
    parser = w31run.argument_parser(__doc__)
    parser.add_argument("--drivers", required=True, help="a folder with the files of an S3 driver")
    args = parser.parse_args(argv)
    try:
        for name, result in run(args.machine, args.programs, args.drivers, args.files, args.timeout, args.pictures).items():
            print(f"== {name}\n{result}", end="")
        return 0
    except (S3Error, OSError) as error:
        print(f"w31s3: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
