# SPDX-License-Identifier: GPL-2.0-or-later
import unittest

import qemu

# Shape of QEMU's `-d int` output in protected mode (target/i386 do_interrupt_all).
INT_LOG = """\
     4: v=08 e=0000 i=0 cpl=3 IP=00b7:000012a0 pc=0001c2a0 SP=00bf:0000fff0 env->regs[R_EAX]=00000000
EAX=00000000 EBX=00000000 ECX=00000000 EDX=00000000
     5: v=21 e=0000 i=1 cpl=3 IP=00b7:000012a4 pc=0001c2a4 SP=00bf:0000fff0 env->regs[R_EAX]=00003d00
EAX=00003d00 EBX=00000000 ECX=00000000 EDX=00000042
ESI=00000000 EDI=00000000 EBP=0000fff8 ESP=0000fff0
EIP=000012a4 EFL=00000202 [-------] CPL=3 II=0 A20=1 SMM=0 HLT=0
ES =00af 0001b000 0000ffff 00f30001 DPL=3 DS16 [-WA]
CS =00b7 0001b000 0000ffff 00fb0001 DPL=3 CS16 [-RA]
DS =00c7 0001c000 0000ffff 00f30001 DPL=3 DS16 [-WA]
     6: v=31 e=0000 i=1 cpl=3 IP=00b7:000012b0 pc=0001c2b0 SP=00bf:0000fff0 env->regs[R_EAX]=00000501
EAX=00000501 EBX=00000001 ECX=00000000 EDX=00000000
"""


class IntLog(unittest.TestCase):
    def test_keeps_software_interrupts_of_the_vectors(self):
        entries = list(qemu.parse_int_log(INT_LOG.splitlines(True)))
        self.assertEqual([e["v"] for e in entries], [0x21, 0x31])
        self.assertEqual(entries[0]["eax"], 0x3D00)
        self.assertEqual(entries[0]["ds"], 0xC7)
        self.assertEqual(qemu.format_int(entries[0]),
                         "INT 21 AX=3D00 BX=0000 CX=0000 DX=0042 SI=0000 DI=0000 DS=00C7 ES=00AF from 00B7:12A4 cpl3")

    def test_hardware_interrupts_on_request(self):
        entries = list(qemu.parse_int_log(INT_LOG.splitlines(True), vectors=(8,), software_only=False))
        self.assertEqual([e["v"] for e in entries], [8])


class Keys(unittest.TestCase):
    def test_characters(self):
        self.assertEqual(qemu.char_keys("a"), ["a"])
        self.assertEqual(qemu.char_keys("A"), ["shift", "a"])
        self.assertEqual(qemu.char_keys(":"), ["shift", "semicolon"])
        self.assertEqual(qemu.char_keys("\\"), ["backslash"])
        with self.assertRaises(qemu.QemuError):
            qemu.char_keys("é")

    def test_combos(self):
        self.assertEqual(qemu.combo_keys("alt-f"), ["alt", "f"])
        self.assertEqual(qemu.combo_keys("ctrl-alt-del"), ["ctrl", "alt", "delete"])
        self.assertEqual(qemu.combo_keys("enter"), ["ret"])


class TextMode(unittest.TestCase):
    def test_cp437(self):
        self.assertEqual(qemu._decode_cp437(b"A:\\>\xcd\xb3\x00"), "A:\\>═│ ")


if __name__ == "__main__":
    unittest.main()
