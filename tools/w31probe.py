#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""w31probe: what the original USER and GDI ask of KERNEL, measured in the
reference VM. docs/KERNEL.md holds the findings.

    w31probe.py map  --machine DIR [--out DIR]
        starts Windows and prints its modules, their segments, and its tasks
    w31probe.py run  --machine DIR [--out DIR] [--scenario FILE]
        starts it twice: first for the map, then with the plugin w31probe.so
        logging every call of a KERNEL function, and every access to KERNEL's
        blocks by other code; prints a summary. The logs stay in --out.

A scenario is a text file with one step per line: `keys alt-f r`, `type text`,
`sleep seconds`, `wait text on the screen`, `started NAME` and `ended NAME` (wait
until the task of that name is there or gone). Without one, a set of programs is
opened and closed, and Windows is left at the end.

Only how the modules use KERNEL is looked at. KRNL386's own code is neither
read nor logged (CLAUDE.md)."""
import argparse
import collections
import pathlib
import struct
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "setup"), str(ROOT / "tools")]
import ne  # noqa: E402
import qemu  # noqa: E402

PLUGIN = ROOT / "build" / "w31probe.so"
MEMORY = 16 << 20
# Offsets in the task database (docs/KERNEL.md)
TDB_NAME, TDB_SIGNATURE = 0xF2, 0xFA

# Functions the modules hand to KERNEL: in which argument word, and our name.
CALLBACKS = [("SETTASKSIGNALPROC.38", 0, "SignalProc"), ("SETRESOURCEHANDLER.67", 0, "ResourceHandler"),
             ("GLOBALNOTIFY.154", 0, "NotifyProc"), ("FILECDR.130", 0, "FileCdrProc")]

SCENARIO = """
keys alt-f r
sleep 1
type drwatson
keys ret
started DRWATSON
sleep 2
keys alt-f r
sleep 1
type notepad
keys ret
started NOTEPAD
sleep 1
type neo3x
keys alt-e a
keys ctrl-insert
keys alt-f o
sleep 2
keys esc
sleep 1
keys alt-f4
sleep 1
keys n
ended NOTEPAD
keys alt-f r
sleep 1
type calc
keys ret
started CALC
sleep 1
type 12*12=
sleep 1
keys alt-f4
ended CALC
keys alt-f r
sleep 1
type winfile
keys ret
started WINFILE
sleep 1
sleep 2
keys alt-f4
ended WINFILE
keys alt-f r
sleep 1
type control
keys ret
started CONTROL
sleep 1
keys ret
sleep 2
keys esc
sleep 1
keys alt-f4
ended CONTROL
keys alt-f r
sleep 1
type pbrush
keys ret
started PBRUSHX
sleep 1
sleep 2
keys alt-f4
ended PBRUSHX
keys alt-f r
sleep 1
type sol
keys ret
started SOL
sleep 1
sleep 2
keys alt-f4
ended SOL
keys alt-f r
sleep 1
type write
keys ret
started WRITE
sleep 1
type neo3x
sleep 1
keys alt-f4
sleep 1
keys n
ended WRITE
keys alt-f4
sleep 1
keys ret
sleep 5
"""


class Map:
    """Windows' modules, tasks and segments, from a copy of the VM's memory."""

    def __init__(self, memory, ldt, gdt=0):
        self.memory, self.ldt, self.gdt = memory, ldt, gdt
        self.segments = {}  # selector -> (base, limit, access byte)
        for index in range(1, 8192):
            low, high = struct.unpack_from("<II", memory, ldt + 8 * index)
            if high & 0x9000 == 0x9000:
                limit = low & 0xFFFF | high & 0xF0000
                self.segments[index << 3 | 7] = (low >> 16 | (high & 0xFF) << 16 | high & 0xFF000000,
                                                 limit << 12 | 0xFFF if high & 0x800000 else limit, high >> 8 & 0xFF)
        self.modules = collections.OrderedDict()  # name -> (selector, [segment selectors])
        self.starts = {}  # name -> (selector, ip) where KERNEL starts the module
        self.tasks = {}  # selector -> name
        for selector, (base, limit, access) in self.segments.items():
            if access & 8 or base + limit >= len(memory):
                continue
            if limit >= 0xFF and memory[base + TDB_SIGNATURE:base + TDB_SIGNATURE + 2] == b"TD":
                self.tasks[selector] = memory[base + TDB_NAME:base + TDB_NAME + 8].rstrip(b"\0").decode("latin-1")
            elif limit >= 0x40 and memory[base:base + 2] == b"NE":
                self._add_module(selector, base)
        self._order()

    def word(self, address):
        return struct.unpack_from("<H", self.memory, address)[0]

    def _add_module(self, selector, base):
        name_at = base + self.word(base + 0x26)
        name = self.memory[name_at + 1:name_at + 1 + self.memory[name_at]].decode("latin-1")
        # In memory a segment entry has a fifth word, its handle; bit 0 makes
        # the handle of a movable segment its selector.
        table, count = base + self.word(base + 0x22), self.word(base + 0x1C)
        handles = [self.word(table + 10 * i + 8) for i in range(count)]
        segments = [handle | 1 if handle else 0 for handle in handles]
        start_ip, start_segment = self.word(base + 0x14), self.word(base + 0x16)
        if name not in self.modules and name != "KERNEL" and start_segment:
            self.starts[name] = (segments[start_segment - 1], start_ip)
        self.modules.setdefault(name, (selector, segments))

    def _order(self):
        """The modules in the order KERNEL keeps them: as they were loaded."""
        by_selector = {selector: name for name, (selector, _) in self.modules.items()}
        order, at = [], self.modules.get("KERNEL", (0,))[0]
        while at in by_selector and by_selector[at] not in order:
            order.append(by_selector[at])
            at = self.word(self.segments[at][0] + 6) | 7
        for name in order:
            self.modules.move_to_end(name)

    def segment(self, selector):
        """('USER', 45) for the selector of USER's segment 45, or None."""
        for name, (_, segments) in self.modules.items():
            if selector in segments:
                return name, segments.index(selector) + 1
        return None


class Vm:
    def __init__(self, machine, run_dir, plugin_args=None):
        self.run_dir = pathlib.Path(run_dir)
        self.machine = qemu.Machine(self.run_dir)
        reference = pathlib.Path(machine) / "reference"
        self.args = qemu.qemu_args(run_dir=run_dir, disk=reference / "disk.img", floppy=reference / "boot.img",
                                   boot="a", memory_mb=MEMORY >> 20, disk_snapshot=True)
        if plugin_args:
            self.args += ["-plugin", f"file={PLUGIN}," + plugin_args]

    def __enter__(self):
        self.machine.launch(self.args)
        return self

    def __exit__(self, *_):
        self.machine.quit()

    def wait(self, text, timeout=240):
        deadline = time.monotonic() + timeout
        with self.machine.qmp() as qmp:
            while time.monotonic() < deadline:
                shown = str(qemu.screen_text(qmp, self.run_dir)[1])
                if text.lower() in " ".join(shown.lower().split()):
                    return
                time.sleep(1)
        raise qemu.QemuError(f"{text!r} did not appear; the screen shows:\n{shown}")

    def map(self):
        with self.machine.qmp() as qmp:
            qmp.command("stop")
            try:
                registers = qmp.hmp("info registers")
                ldt, gdt = (next(line for line in registers.splitlines() if line.startswith(table)).split()[1]
                            for table in ("LDT", "GDT"))
                return Map(qemu.read_memory(qmp, 0, MEMORY), int(ldt, 16), int(gdt, 16))
            finally:
                qmp.command("cont")

    def wait_task(self, name, there, timeout=60):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            now = self.map()
            if (name in now.tasks.values()) == there:
                return now
            time.sleep(0.5)
        with self.machine.qmp() as qmp:
            shown = str(qemu.screen_text(qmp, self.run_dir, keep_image=self.run_dir / "failed.png")[1])
        raise qemu.QemuError(f"the task {name} did not {'start' if there else 'end'}; tasks: "
                             f"{', '.join(now.tasks.values())}; the screen shows:\n{shown}")

    def play(self, scenario):
        """Returns the maps taken on the way: they name the modules of programs
        that are gone at the end."""
        maps = []
        for line in scenario.strip().splitlines():
            step, _, rest = line.partition(" ")
            if step == "wait":
                self.wait(rest)
            elif step == "sleep":
                time.sleep(float(rest))
            elif step in ("started", "ended"):
                maps.append(self.wait_task(rest.upper(), step == "started"))
            else:
                with self.machine.qmp() as qmp:
                    {"keys": qemu.send_keys, "type": qemu.type_text}[step](qmp, rest)
        return maps


# The files of the modules whose functions KERNEL may call.
FILES = {"USER": "USER.EXE", "GDI": "GDI.EXE", "SYSTEM": "SYSTEM.DRV", "KEYBOARD": "KEYBOARD.DRV",
         "MOUSE": "MOUSE.DRV", "DISPLAY": "VGA.DRV", "SOUND": "MMSOUND.DRV", "COMM": "COMM.DRV"}


def functions(machine, windows, module, file):
    """{(selector, ip): name} of a module's exports in the running Windows."""
    source = ne.NeFile(pathlib.Path(machine) / "drive_c" / "WINDOWS" / "SYSTEM" / file)
    names, (_, segments) = source.names(), windows.modules[module]
    return {(segments[segment - 1], ip): f"{names.get(ordinal, module)}.{ordinal}"
            for ordinal, (segment, ip) in source.entries().items()
            if segment <= len(segments) and segments[segment - 1] and not source.segments[segment - 1].flags & 1}


def write_config(path, windows, machine):
    lines = [f"L {windows.ldt:x}", f"G {windows.gdt:x}"] + [f"K {s:x}" for s in windows.modules["KERNEL"][1]]
    lines += [f"V {selector:x} {ip:x} {module}!{name}" for module, file in FILES.items()
              for (selector, ip), name in functions(machine, windows, module, file).items()]
    lines += [f"W {selector:x} {ip:x} {name}"
              for (selector, ip), name in functions(machine, windows, "KERNEL", "KRNL386.EXE").items()]
    lines += [f"W {selector:x} {ip:x} start:{name}" for name, (selector, ip) in windows.starts.items()]
    lines += [f"P {function} {word} {name}" for function, word, name in CALLBACKS]
    path.write_text("\n".join(lines) + "\n")


def print_map(windows):
    print("Modules, in the order they were loaded:")
    for name, (selector, segments) in windows.modules.items():
        print(f"  {name:9} {selector:04X}  segments " + " ".join(f"{s:04X}" for s in segments))
    print("Tasks:")
    for selector, name in windows.tasks.items():
        print(f"  {name or '(no name)':9} {selector:04X}")


Call = collections.namedtuple("Call", "number name registers words result")
CALL_REGISTERS = ("ss", "sp", "caller_cs", "caller_ip", "ax", "bx", "cx", "dx", "si", "di", "bp", "ds", "es")


def read_calls(log):
    """The logged calls in order. `words` starts with the last argument;
    `result` has ax, bx, cx, dx, ds, es and sp, or is None if it never returned."""
    calls, results = [], {}
    for line in log.read_text().splitlines():
        kind, *fields = line.split()
        if kind == "C":
            numbers = [int(value, 16) for value in fields[2:]]
            split = len(CALL_REGISTERS)
            registers = dict(zip(CALL_REGISTERS, numbers[:split], strict=True))
            calls.append(Call(int(fields[0]), fields[1], registers, numbers[split:], None))
        elif kind == "R":
            results[int(fields[0])] = dict(zip(("ax", "bx", "cx", "dx", "ds", "es", "sp"),
                                               (int(value, 16) for value in fields[1:]), strict=True))
    return [call._replace(result=results.get(call.number)) for call in calls]


def print_starts(calls):
    print("Starts of modules and programs, in order, with their registers:")
    for call in calls:
        if call.name.startswith("start:"):
            shown = " ".join(f"{name.upper()}={call.registers[name]:04X}"
                             for name in ("ax", "bx", "cx", "dx", "si", "di", "ds", "es", "ss"))
            result = f"returns AX={call.result['ax']:04X}" if call.result else "does not return"
            print(f"  {call.name[6:]:9} {shown}  {result}")


def print_direct_calls(calls):
    print("Exports of other modules that KERNEL calls itself (first call, times):")
    seen = collections.OrderedDict()
    for call in calls:
        if "!" in call.name:
            seen.setdefault(call.name, [call, 0])[1] += 1
    for name, (call, count) in seen.items():
        result = f"{call.result['ax']:04X}" if call.result else "-"
        print(f"  {call.number:6} {name:32} " + " ".join(f"{w:04X}" for w in call.words[:5]) + f" -> {result}  x{count}")


def print_callbacks(calls):
    print("Calls of KERNEL into the modules (the last argument first):")
    for call in calls:
        if call.name in {name for _, _, name in CALLBACKS}:
            result = f"{call.result['ax']:04X}" if call.result else "-"
            print(f"  {call.number:6} {call.name:15} " + " ".join(f"{w:04X}" for w in call.words[:5]) + f" -> {result}")


def print_traps(traps, owner):
    print("Instructions outside KERNEL that neo3x has to serve (times; INT with AH, or AX for 2Fh and 31h):")
    names = {0xE4: "IN", 0xE5: "IN", 0xEC: "IN", 0xED: "IN", 0xE6: "OUT", 0xE7: "OUT", 0xEE: "OUT", 0xEF: "OUT",
             0xFA: "CLI", 0xFB: "STI", 0xF4: "HLT"}
    counts = collections.Counter()
    for cs, _, opcode, number, ax, count in traps:
        name = names.get(int(opcode, 16)) or f"INT {number.upper()}/" + (ax if number in ("2f", "31") else ax[:2]).upper()
        counts[(owner(cs)[0], name)] += int(count)
    for module in sorted({who for who, _ in counts}):
        print(f"  {module}: " + ", ".join(f"{name} {n}" for (who, name), n in counts.most_common() if who == module))


def summarize(log, maps):
    def owner(selector):
        """Module and segment of a code selector. Windows uses the selectors of
        ended programs again: then both are given for each module that had it."""
        found = list(dict.fromkeys(filter(None, (m.segment(int(selector, 16)) for m in maps))))
        return ("/".join(name for name, _ in found) or "?", "/".join(str(number) for _, number in found) or selector)

    logged = read_calls(log)
    print_starts(logged)
    print_callbacks(logged)
    print_direct_calls(logged)
    calls = collections.Counter()
    for call in logged:
        calls[(owner(f"{call.registers['caller_cs']:x}")[0], call.name)] += 1
    lines = [line.split() for line in log.read_text().splitlines()]
    print_traps([line[1:] for line in lines if line[0] == "X"], owner)
    accesses = [line[1:] for line in lines if line[0] == "M"]
    print("Calls of KERNEL functions, by caller:")
    for module in sorted({who for who, _ in calls}):
        print(f"  {module}: " + ", ".join(f"{name} {n}" for (who, name), n in calls.most_common() if who == module))
    print("What they read and write in KERNEL's blocks (offsets in hexadecimal, times, places in the code):")
    kinds = {"T": "task database", "N": "module table", "P": "PSP", "K": "KERNEL's segment",
             "S": "KERNEL's segment as the stack", "I": "the head of a data segment",
             "H": "a local heap's description", "E": "a local handle's entry", "A": "a local block's header"}
    touched = collections.defaultdict(lambda: [0, set()])
    for cs, ip, _selector, kind, mode, count, low, high in accesses:
        module, part = owner(cs)
        use = touched[(kinds[kind], module, "reads" if mode == "r" else "writes",
                       low if low == high else f"{low}-{high}")]
        use[0] += int(count)
        use[1].add(f"{part}:{ip}")
    for (what, who, mode, offsets), (count, places) in sorted(touched.items()):
        shown = " ".join(sorted(places)[:4]) + (f" and {len(places) - 4} more" if len(places) > 4 else "")
        print(f"  {what}: {who} {mode} {offsets}, {count} times, at {shown}")
    if not touched:
        print("  nothing")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("map", "run"))
    parser.add_argument("--machine", required=True, type=pathlib.Path)
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build/tmp/w31probe")
    parser.add_argument("--scenario", type=pathlib.Path)
    args = parser.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    with Vm(args.machine, args.out / "vm") as vm:
        vm.wait("program manager")
        windows = vm.map()
    if args.command == "map":
        return print_map(windows)
    config, log = args.out / "config.txt", args.out / "log.txt"
    write_config(config, windows, args.machine)
    with Vm(args.machine, args.out / "vm", f"config={config},log={log}") as vm:
        vm.wait("program manager")
        again = vm.map()
        if again.modules["KERNEL"] != windows.modules["KERNEL"]:
            raise qemu.QemuError("the second start gave KERNEL other segments than the first")
        maps = [again] + vm.play(args.scenario.read_text() if args.scenario else SCENARIO)
    print_map(again)
    summarize(log, maps)


if __name__ == "__main__":
    try:
        main()
    except (qemu.QemuError, OSError) as error:
        sys.exit(f"w31probe: {error}")
