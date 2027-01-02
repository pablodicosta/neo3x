# SPDX-License-Identifier: GPL-2.0-or-later
import json
import pathlib
import shutil
import tempfile
import unittest
import unittest.mock

import lint

SPDX = b"// SPDX-License-Identifier: GPL-2.0-or-later\n"


class Rules(unittest.TestCase):
    def assert_broken(self, name, content, message):
        problems = lint.broken_rules(name, content)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn(message, problems[0])
        self.assertTrue(problems[0].startswith(name + ":"))

    def test_files_that_follow_the_rules(self):
        self.assertEqual(lint.broken_rules("src/a.cpp", SPDX + b"int a;\n"), [])
        self.assertEqual(lint.broken_rules("tools/hook", b"#!/bin/sh\n# SPDX-License-Identifier: MIT\n"), [])
        self.assertEqual(lint.broken_rules("README.md", b"<!-- SPDX-License-Identifier: MIT -->\n"), [])

    def test_no_spdx_line(self):
        self.assert_broken("src/a.cpp", b"int a;\n", "no SPDX line")
        self.assert_broken("src/a.cpp", b"int a;\n\n\n" + SPDX, "no SPDX line")
        self.assert_broken("tests/kernel/notes.txt", b"text\n", "no SPDX line")

    def test_files_that_cannot_hold_one(self):
        for name in ("COPYING", "setup/toolkit.json", "tests/kernel/expected/boot.txt"):
            self.assertEqual(lint.broken_rules(name, b"{}\n"), [])

    def test_other_licenses(self):
        self.assert_broken("src/a.h", b"// SPDX-License-Identifier: LicenseRef-Microsoft\n", "LicenseRef-Microsoft")

    def test_binary_files(self):
        self.assert_broken("VGA.DRV", b"MZ\x00\x01", "binary")
        self.assert_broken("a.json", b"\xff\xfe\x80", "binary")


class Fixes(unittest.TestCase):
    def test_order_of_includes(self):
        mixed = '// text\n#include "b/b.h"\n#include <vector>\n\n#include "a/a.h"\n#include <map>\n#include <map>\n\nint a;\n'
        self.assertEqual(lint.sorted_includes("src/a/a.cpp", mixed),
                         '// text\n#include "a/a.h"\n#include <map>\n#include <vector>\n#include "b/b.h"\n\nint a;\n')
        self.assertEqual(lint.sorted_includes("src/a/a.cpp", "int a;\n"), "int a;\n")
        end = "#include <map>\n#include <vector>"
        self.assertEqual(lint.sorted_includes("src/a/a.cpp", end), end)

    def test_reads_what_clang_tidy_exports(self):
        exported = ("      Replacements:\n"
                    "        - FilePath:        '/src/it''s.cpp'\n          Offset:          7\n"
                    '          Length:          0\n          ReplacementText: "#include \\"a.h\\"\\n"\n'
                    "        - FilePath:        '/src/b.cpp'\n          Offset:          9\n"
                    "          Length:          3\n          ReplacementText: ''\n")
        self.assertEqual(lint.replacements_in(exported),
                         {("/src/it's.cpp", 7, 0, '#include "a.h"\n'), ("/src/b.cpp", 9, 3, "")})

    def test_changes_in_one_place(self):
        self.assertEqual(lint.with_replacements(b"abcdef", {(2, 0, "1"), (2, 0, "2"), (2, 2, ""), (6, 0, "!")}), b"ab12ef!")
        # Of two that overlap, one waits for the next run.
        self.assertEqual(lint.with_replacements(b"abcdef", {(1, 3, ""), (2, 3, "")}), b"abf")
        self.assertEqual(lint.with_replacements(b"abcdef", {(1, 3, ""), (2, 0, "x")}), b"abxcdef")


class Uncalled(unittest.TestCase):
    def test_only_own_functions_that_were_left_out(self):
        compiled = {"_ZN5neo3x4UsedEv", "_ZN5neo3x4LeftEi", "neo3x_left", "_ZNSt6vectorIiE4sizeEv", "_ZN5neo3x5EventC1Ev"}
        self.assertEqual(lint.uncalled(compiled, {"_ZN5neo3x4UsedEv"}), ["neo3x::Left(int)", "neo3x_left"])


class Checkers(unittest.TestCase):
    """The checkers find what they are there for, with the project's settings."""

    def setUp(self):
        # Inside the project, where the checkers find their settings.
        (lint.ROOT / "build/tmp").mkdir(parents=True, exist_ok=True)
        folder = tempfile.TemporaryDirectory(dir=lint.ROOT / "build/tmp")
        self.addCleanup(folder.cleanup)
        self.folder = pathlib.Path(folder.name)

    def write(self, name, text):
        (self.folder / name).write_text(text)
        return str((self.folder / name).relative_to(lint.ROOT))

    def assert_found(self, problems, *messages):
        self.assertEqual(len(problems), len(messages), problems)
        for message in messages:
            self.assertTrue(any(message in problem for problem in problems), f"{message!r} is not in {problems}")

    def check_cpp(self, name, compiled=True):
        entry = {"directory": str(lint.ROOT), "file": name, "command": f"c++ -std=c++20 -Wall -Wextra -c {name}"}
        (self.folder / "compile_commands.json").write_text(json.dumps([entry] if compiled else []))
        return lint.check_cpp([name], self.folder)

    @unittest.skipUnless(shutil.which("clang-tidy"), "clang-tidy is not installed")
    def test_cpp(self):
        source = self.write("a.cpp", "#include <cstring>\n#include <string>\n#define UNUSED 1\n"
                                     "static int left() { return 1; }\n"
                                     "std::string_view all(const std::string &text) { return text; }\n")
        self.assert_found(self.check_cpp(source), "header cstring is not used", 'no header providing "std::string_view"',
                          "macro is not used", "unused function 'left'")
        header = self.write("a.h", "#pragma once\n#include <cstdint>\n#include <vector>\n"
                                   "inline uint8_t one() { return 1; }\nconstexpr int Constant = 1;\n")
        self.assert_found(self.check_cpp(header), "header vector is not used")

    @unittest.skipUnless(shutil.which("clang-tidy"), "clang-tidy is not installed")
    def test_a_clean_file_is_checked_again_when_it_or_a_header_changes(self):
        self.write("own.h", "#pragma once\ninline int one() { return 1; }\n")
        source = self.write("a.cpp", '#include "own.h"\nint two() { return one() + 1; }\n')
        checked = []
        with unittest.mock.patch.object(lint, "clang_tidy", side_effect=lambda command: checked.append(command) or []):
            for change, count in (((), 1), ((), 1), (("own.h", "#pragma once\ninline int one() { return 2; }\n"), 2),
                                  (("a.cpp", '#include "own.h"\nint two() { return one(); }\n'), 3), ((), 3)):
                if change:
                    self.write(*change)
                self.assertEqual(self.check_cpp(source), [])
                self.assertEqual(len(checked), count)
        self.write("a.cpp", '#include "own.h"\nstatic int left() { return one(); }\n')
        for _ in range(2):  # what is wrong is told each time
            self.assert_found(self.check_cpp(source), "unused function 'left'")

    @unittest.skipUnless(shutil.which("clang-tidy"), "clang-tidy is not installed")
    def test_fixes_cpp_and_leaves_the_rest(self):
        source = self.write("a.cpp", "#include <string>\n#include <cstring>\n"
                                     "static int left() { return 1; }\n"
                                     "std::string_view all(const std::string &text) { return text; }\n")
        self.check_cpp(source)
        self.assertEqual(lint.fix_cpp([source], self.folder), ([source], []))
        self.assert_found(lint.check_cpp([source], self.folder), "unused function 'left'")
        self.assertEqual((self.folder / "a.cpp").read_text().split("static")[0], "#include <string>\n#include <string_view>\n")

    @unittest.skipUnless(shutil.which("clang-tidy"), "clang-tidy is not installed")
    def test_leaves_code_that_does_not_compile(self):
        source = self.write("a.cpp", "#include <cstring>\nint a = missing;\n")
        self.check_cpp(source)
        changed, problems = lint.fix_cpp([source], self.folder)
        self.assertEqual(changed, [])
        self.assert_found(problems, "does not compile")

    def test_cpp_that_nobody_builds(self):
        self.assert_found(self.check_cpp(self.write("a.cpp", "int a;\n"), compiled=False), "CMakeLists.txt does not name it")

    @unittest.skipUnless(shutil.which("ruff"), "ruff is not installed")
    def test_python(self):
        source = self.write("a.py", "import os\n\n\ndef f():\n    left = 1\n    return missing\n")
        self.assert_found(lint.check_python([source], None), "F401", "F841", "F821")
        self.assertEqual(lint.fix_python([source], None), ([source], []))
        self.assert_found(lint.check_python([source], None), "F841", "F821")


if __name__ == "__main__":
    unittest.main()
