"""Exercise the bootloader make graph in disposable fixtures, without ARM or hardware.

Run with MAKE set to GNU make; put its POSIX shell/tools on PATH on Windows.
Only the public Makefile is copied. No real key, configuration or firmware is read.
"""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import unittest


class BootloaderMakeTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="cube-make-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve()
        self.directory = self.root / "bootloader"
        self.directory.mkdir()
        shutil.copyfile(Path(__file__).resolve().parents[1] / "Makefile",
                        self.directory / "Makefile")
        for name, content in {
            "Make.conf": "SRCS := sample.c\n",
            "board_cstartup.S": "fixture assembly\n",
            "sample.c": "fixture source\n",
            "recovery_public_key.h": "fixture header, not a key\n",
            "bootloader_CUBE_flash.lds": "fixture linker script\n",
            "Makefile.local": "# fixture configuration\n",
            "recovery_local.mk": "# fixture recovery configuration\n",
            "fake.py": (
                "import json, pathlib, sys\n"
                "args = sys.argv[1:]\n"
                "with open('commands.jsonl', 'a') as log: log.write(json.dumps(args)+'\\n')\n"
                "output = args[args.index('-o')+1] if '-o' in args else args[-1]\n"
                "pathlib.Path(output).write_text('fixture output')\n"
            ),
        }.items():
            (self.directory / name).write_text(content)
        python = '"' + sys.executable.replace('\\', '/') + '" fake.py'
        self.options = ["CC=" + python + " compile", "LD=" + python + " link",
                        "OC=" + python + " copy", "SIZE=echo", "OPENOCD=echo OPENOCD"]

    def make(self, *arguments):
        result = subprocess.run([os.environ.get("MAKE", "make"), "--no-print-directory",
                                 *self.options, *arguments], cwd=self.directory,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(result.returncode, 0, result.stdout)
        return result.stdout

    def commands(self):
        log = self.directory / "commands.jsonl"
        return [json.loads(line) for line in log.read_text().splitlines()] if log.exists() else []

    def changed(self, name):
        path = self.directory / name
        # A future timestamp is unnecessary and can mask later incremental checks.
        # Some Windows make builds compare only whole-second timestamps.
        time.sleep(1.05)
        path.write_text(path.read_text() + "\n# changed\n")

    def test_linker_script_change_relinks_without_becoming_a_link_input(self):
        self.make("all")
        before = len(self.commands())
        self.changed("bootloader_CUBE_flash.lds")
        self.make("all")
        commands = self.commands()[before:]
        self.assertEqual([command[0] for command in commands], ["link", "copy"])
        self.assertNotIn("bootloader_CUBE_flash.lds", commands[0])
        self.assertTrue(all(not arg.endswith((".mk", "Makefile", "Make.conf"))
                            for arg in commands[0]))

    def test_make_and_local_configuration_changes_recompile_and_relink(self):
        self.make("all")
        for name in ("Makefile", "Make.conf", "Makefile.local", "recovery_local.mk"):
            with self.subTest(name=name):
                before = len(self.commands())
                self.changed(name)
                self.make("all")
                self.assertEqual([command[0] for command in self.commands()[before:]],
                                 ["compile", "compile", "link", "copy"])

    def test_effective_flag_changes_invalidate_outputs_but_noop_does_not(self):
        self.make("all")
        before = len(self.commands())
        self.make("all")
        self.assertEqual(len(self.commands()), before)
        time.sleep(1.05)
        self.make("all", "OPTFLAGS=-O1")
        self.assertIn("compile", [c[0] for c in self.commands()[before:]])
        before = len(self.commands())
        time.sleep(1.05)
        self.make("all", "OPTFLAGS=-O1", "LIBS=-lfixture")
        self.assertEqual([c[0] for c in self.commands()[before:]], ["link", "copy"])

    def test_programming_uses_selected_variant_even_with_stale_legacy_binary(self):
        (self.directory / "bootloader_CUBE.bin").write_text("stale fixture")
        for target in ("program", "programBL"):
            output = self.make("-n", target, "TRIAL=1", "STAGE_PAGE=42")
            self.assertIn("f_image", output)
            self.assertIn("build/stage-42/trial/bootloader_CUBE.bin", output)
            self.assertNotIn("f_image bootloader_CUBE.bin", output)
            self.assertNotIn("f_imageBL bootloader_CUBE.bin", output)

    def test_clean_aliases_only_remove_selected_configuration(self):
        # Inspect commands only: never execute any make clean target.
        for target in ("clean", "clean2", "clean3"):
            output = self.make("-n", target, "TRIAL=1", "STAGE_PAGE=42")
            commands = [line for line in output.splitlines() if line.startswith("rm ")]
            self.assertEqual([shlex.split(command) for command in commands],
                             [["rm", "-f", "-r", "build/stage-42/trial"]])
            self.assertNotIn("../", output)


if __name__ == "__main__":
    unittest.main()
