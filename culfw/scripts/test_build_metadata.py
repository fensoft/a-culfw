"""Release metadata regression tests; run with python -m unittest discover -s culfw/scripts."""
import datetime
import os
from pathlib import Path
import runpy
import tempfile
import subprocess
import unittest
from unittest.mock import patch

from build_metadata import metadata_from_environment, metadata_for_build, update_header

HERE = Path(__file__).resolve().parent
STAMP = datetime.datetime(2026, 12, 1, 12, 34, 56, tzinfo=datetime.timezone.utc)
HEADER = '''#define VERSION_1 1
#define VERSION_2 26
#define BASE_VERSION "1.31"
#ifndef VERSION
    #define VERSION BASE_VERSION ".00-manual"
#endif
#ifndef BUILD_NUMBER
    #define BUILD_NUMBER "0"
#endif
#ifndef BUILD_DATE
    #define BUILD_DATE "unknown"
#endif
'''


def run_hook(project, environ):
    class FakeEnv(dict):
        def GetOption(self, name):
            return False
        def Append(self, **values):
            self.update(values)
    env = FakeEnv(PROJECT_DIR=str(project))
    with patch.dict(os.environ, environ, clear=True):
        runpy.run_path(str(HERE / "increment_version.py"),
                       init_globals={"env": env, "Import": lambda name: None})
    return env


def github(tag=None):
    result = {"GITHUB_RUN_NUMBER": "42", "GITHUB_RUN_ATTEMPT": "2",
              "GITHUB_REF_TYPE": "branch", "GITHUB_REF_NAME": "feature/test"}
    if tag is not None:
        result.update(GITHUB_REF_TYPE="tag", GITHUB_REF_NAME=tag)
    return result


class MetadataTests(unittest.TestCase):
    def _local_git_project(self, project):
        def git(*args):
            return subprocess.run(["git", *args], cwd=project, check=True,
                                  capture_output=True, text=True)
        git("init")
        git("config", "user.name", "Metadata Test")
        git("config", "user.email", "test@example.invalid")
        git("config", "core.hooksPath", str(project / ".git/hooks"))
        (project / "version.h").write_text(HEADER)
        (project / "source.c").write_text("original\n")
        (project / ".gitignore").write_text(".build_number*\n")
        git("add", ".")
        git("commit", "-m", "source")
        git("tag", "v11")
        (project / "source.c").write_text("modified\n")
        return git

    def test_local_platformio_build_does_not_stage_or_commit_by_default(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            git = self._local_git_project(project)
            previous = git("rev-parse", "HEAD").stdout
            environment = {key: value for key, value in os.environ.items()
                           if key not in ("GITHUB_RUN_NUMBER", "CI_PIPELINE_IID", "CULFW_BUILD_SNAPSHOT", "CI")}
            result = run_hook(project, environment)
            self.assertEqual(git("rev-parse", "HEAD").stdout, previous)
            self.assertEqual(git("diff", "--cached", "--name-only").stdout, "")
            self.assertEqual(dict(result["CPPDEFINES"])["VERSION"], '\\"v11-dev-1\\"')

    def test_opt_in_snapshot_honors_precommit_hook(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            git = self._local_git_project(project)
            previous = git("rev-parse", "HEAD").stdout
            hook = project / ".git/hooks/pre-commit"
            hook.write_text("#!/bin/sh\nprintf ran > hook-ran\nexit 1\n")
            hook.chmod(0o755)
            environment = {key: value for key, value in os.environ.items()
                           if key not in ("GITHUB_RUN_NUMBER", "CI_PIPELINE_IID", "CI")}
            environment["CULFW_BUILD_SNAPSHOT"] = "1"
            run_hook(project, environment)
            self.assertTrue((project / "hook-ran").exists())
            self.assertEqual(git("rev-parse", "HEAD").stdout, previous)

    def test_release_tags_are_the_firmware_version(self):
        for tag, expected in [("v11", "11"), ("1.31.2", "1.31.2"),
                              ("v1.32.0-rc.1", "1.32.0-rc.1")]:
            with self.subTest(tag=tag):
                result = metadata_from_environment("1.31", github(tag), STAMP)
                self.assertEqual(result["version"], expected)
                self.assertEqual(result["build_number"], "42.2")
                self.assertEqual(result["build_date"], "2026-12-01_12-34-56")

    def test_nonrelease_ci_uses_base_and_run(self):
        self.assertEqual(metadata_from_environment("1.31", github(), STAMP)["version"], "v1.31-dev-42")

    def test_local_metadata_is_left_to_existing_counter(self):
        self.assertIsNone(metadata_from_environment("1.31", {}, STAMP))

    def test_legacy_gitlab_ci(self):
        result = metadata_from_environment("1.31", {"CI_PIPELINE_IID": "9"}, STAMP)
        self.assertEqual((result["version"], result["build_number"]), ("v1.31-dev-9", "9"))

    def test_local_git_source_tag_and_persistent_increment(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            def git(*args):
                return subprocess.run(["git", "-c", "user.name=Metadata Test", "-c", "user.email=test@example.invalid", *args],
                                      cwd=project, check=True, capture_output=True, text=True)
            git("init")
            git("commit", "--allow-empty", "-m", "source")
            git("tag", "v11")
            git("commit", "--allow-empty", "-m", "development")
            git("branch", "unrelated")
            git("checkout", "unrelated")
            git("commit", "--allow-empty", "-m", "unrelated release")
            git("tag", "v999")
            git("checkout", "HEAD~1")
            first = metadata_for_build("1.31", project, {}, STAMP)
            second = metadata_for_build("1.31", project, {}, STAMP)
            self.assertEqual(first["version"], "v11-dev-1")
            self.assertEqual(second["version"], "v11-dev-2")
            self.assertEqual(second["build_number"], "2")
            self.assertEqual((project / ".build_number").read_text(), "2")

    def test_local_fallback_without_git_and_existing_counter(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            (project / ".build_number").write_text("41")
            self.assertEqual(metadata_for_build("1.31", project, {}, STAMP)["version"], "v1.31-dev-42")

    def test_ci_dev_uses_source_tag_without_touching_local_counter(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            with patch("build_metadata.source_tag", return_value="v11"):
                metadata = metadata_for_build("1.31", project, github(), STAMP)
            self.assertEqual(metadata["version"], "v11-dev-42")
            self.assertFalse((project / ".build_number").exists())

    def test_parallel_local_builds_have_unique_increments(self):
        with tempfile.TemporaryDirectory() as folder:
            project = Path(folder)
            header = project / "version.h"
            header.write_text(HEADER)
            environment = {key: value for key, value in os.environ.items()
                           if key not in ("GITHUB_RUN_NUMBER", "CI_PIPELINE_IID")}
            processes = [subprocess.Popen([os.sys.executable, str(HERE / "build_metadata.py"),
                         "--version-file", str(header), "--project-dir", str(project),
                         "--output-header", str(project / f"build-{index}.h")], env=environment,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for index in range(3)]
            for process in processes:
                stdout, stderr = process.communicate(timeout=15)
                self.assertEqual(process.returncode, 0, stdout + stderr)
            builds = [(project / f"build-{index}.h").read_text() for index in range(3)]
            for increment in range(1, 4):
                self.assertEqual(sum(f'"v1.31-dev-{increment}"' in contents for contents in builds), 1)
            self.assertEqual((project / ".build_number").read_text(), "3")

    def test_invalid_release_tag_is_rejected(self):
        for tag in ["", "v", 'v1.2"bad', "v1.2\n#define BAD 1", "release/test"]:
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                metadata_from_environment("1.31", github(tag), STAMP)

    def test_indented_header_defines_and_eeprom_magic(self):
        with tempfile.TemporaryDirectory() as folder:
            header = Path(folder) / "version.h"
            header.write_text(HEADER)
            metadata = metadata_from_environment("1.31", github("v11"), STAMP)
            update_header(header, metadata)
            contents = header.read_text()
            self.assertIn('#define VERSION "11"', contents)
            self.assertIn('#define BUILD_NUMBER "42.2"', contents)
            self.assertIn('#define BUILD_DATE "2026-12-01_12-34-56"', contents)
            self.assertIn('#define VERSION_1 1\n#define VERSION_2 26', contents)
            self.assertIn('#define BASE_VERSION "1.31"', contents)

    def test_header_failure_does_not_partially_rewrite_file(self):
        with tempfile.TemporaryDirectory() as folder:
            header = Path(folder) / "version.h"
            original = HEADER.replace('    #define BUILD_DATE "unknown"\n', '')
            header.write_text(original)
            with self.assertRaises(ValueError):
                update_header(header, metadata_from_environment("1.31", github("v11"), STAMP))
            self.assertEqual(header.read_text(), original)

    def test_actual_platformio_hook_matches_make_metadata(self):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "version.h").write_text(HEADER)
            env = run_hook(folder, github("v11"))
            values = dict(env["CPPDEFINES"])
            self.assertEqual(values["VERSION"], '\\"11\\"')
            self.assertEqual(values["BUILD_NUMBER"], '\\"42.2\\"')
            self.assertFalse((Path(folder) / ".build_number").exists())
            self.assertEqual((Path(folder) / "version.h").read_text(), HEADER)


if __name__ == "__main__":
    unittest.main()
