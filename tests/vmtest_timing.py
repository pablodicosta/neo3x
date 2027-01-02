# SPDX-License-Identifier: GPL-2.0-or-later
"""What depends on the time: timers and sound. No recording can stand in for the original here, so it runs live
beside neo3x, whenever something of this has changed (run_tests.py, WHEN_CHANGED). Part of `make test-vm`."""
import concurrent.futures
import shutil

import programs
import sounds
import vmtest_setup
import w31run


class Timing(vmtest_setup.WithWindows):
    WHEN_CHANGED = ("tools/w31run.py", *(f"src/drivers/{name}.cpp" for name in ("midi", "sound", "sound_client", "system", "timer", "wave", "wave_in")),
                    "src/host/sound.cpp", *(f"tests/kernel/{name}.asm" for name in ("timers", *programs.WITH_SOUND, *programs.WITHOUT_ORIGINAL)))

    def test_timers(self):
        """The original is late by a tick now and then, when the PC is busy. What neo3x gives: tests/kernel/test_kernel.py"""
        program = programs.assemble_one(vmtest_setup.fresh("timers"), "timers")
        for _ in range(3):
            expected, found = programs.expected_enhanced("timers", w31run.run(self.machine, [program], **self.enhanced)[program.name])
            if found == expected:
                break
        self.assertEqual(found, expected)

    def test_sound_as_on_the_original(self):
        """MMSYSTEM with neo3x's drivers, and with those of a Sound Blaster and an Ad Lib card. The original is in Standard
        mode: in the other one it gives the same, but for a sound that has not ended yet when waves looks."""
        folder = vmtest_setup.fresh("sound")
        made = {name: programs.assemble_one(folder, name) for name in (*programs.WITH_SOUND, *programs.WITHOUT_ORIGINAL)}
        library = programs.assemble_one(folder, programs.SOUND_LIBRARY, "DLL")
        with_original = [made[name] for name in programs.WITH_SOUND]
        with concurrent.futures.ThreadPoolExecutor() as pool:
            original = pool.submit(w31run.run, self.machine, with_original, [library], sound=self.sound)

            def neo3x(name, *options):
                machine = self.copy(f"sound/{name}{''.join(options)}", shell=made[name].name)
                for file in (made[name], library):
                    shutil.copy(file, machine / "drive_c/WINDOWS")
                return programs.run(machine, made[name], timeout=90, options=("--size", "640x480", *options))

            ways = [(name, *options) for name in made for options in ((), ("--move-memory",))]
            ours = {way: pool.submit(neo3x, *way) for way in ways}
            heard = folder / "heard.wav"
            played = pool.submit(neo3x, "waves", "--sound", str(heard))
            recorded = pool.submit(neo3x, "records", "--microphone", str(self.machine / "drive_c/WINDOWS/TADA.WAV"))
        for (name, *options), result in ours.items():
            with self.subTest(program=name, options=options):
                written, said = result.result()
                self.assertEqual(said, "exit code 0\n")
                answers = programs.expected(name) if name in programs.WITHOUT_ORIGINAL else original.result()[made[name].name]
                self.assertEqual(written.splitlines(), answers.splitlines())
        with self.subTest("a sound from a file reaches the host as it is"):
            self.assertEqual(played.result()[1], "exit code 0\n")
            rate, sound = sounds.read(self.machine / "drive_c/WINDOWS/DING.WAV")
            self.assertIsNotNone(sounds.place_in(sounds.read(heard)[1], sound, rate))
        with self.subTest("a microphone fills the buffers"):  # QEMU's cards have none
            self.assertEqual(recorded.result()[0].splitlines(), programs.expected("records").splitlines())
