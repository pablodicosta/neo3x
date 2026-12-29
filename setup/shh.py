# SPDX-License-Identifier: GPL-2.0-or-later
"""SETUP.SHH: the answers for an unattended Windows 3.1 Setup (SETUP /H:).
The keys and values are those of the sample SETUP.SHH on disk 1 and the
profile names of SETUP.INF."""
import re

DEVICES = {
    "machine": "ibm_compatible",   # [machine] "MS-DOS System"
    "display": "vga",              # [display]
    "mouse": "ps2mouse",           # [pointing.device] "Microsoft, or IBM PS/2"
    "network": "nonet",            # [network]
    "keyboard": "t4s0enha",        # [keyboard.types] Enhanced 101 or 102 key
    "language": "enu",             # [language] English (American)
    "kblayout": "nodll",           # [keyboard.tables] US
}


def setup_shh(user="neo3x", windir="C:\\WINDOWS"):
    """Everything installed, no tutorial, no printer; the changes to
    CONFIG.SYS and AUTOEXEC.BAT saved as *.WIN files; Setup exits to DOS."""
    if not re.fullmatch(r"[ -!#-~]{1,30}", user):
        raise ValueError("the user name must be 1 to 30 printable ASCII characters without quotes")
    lines = ["[sysinfo]", "showsysinfo=no", "[configuration]"]
    lines += [f"{key} = {value}" for key, value in DEVICES.items()]
    lines += ["[windir]", windir, "[userinfo]", f'"{user}"', "[endinstall]", "configfiles = save", "endopt = exit"]
    return "".join(line + "\r\n" for line in lines)
