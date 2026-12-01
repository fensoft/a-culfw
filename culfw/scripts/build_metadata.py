"""Shared CI firmware version metadata for GNU Make and PlatformIO builds."""
import argparse
import datetime
import json
import os
from pathlib import Path
import re
import subprocess


def source_tag(project_dir):
    """Nearest reachable version tag, not the highest unrelated release."""
    try:
        result = subprocess.run(["git", "-C", str(project_dir), "describe", "--tags", "--abbrev=0",
                                 "--match", "v[0-9]*", "--match", "[0-9]*"],
                                capture_output=True, text=True, timeout=5, check=False)
    except (OSError, subprocess.TimeoutExpired):
        return None
    tag = result.stdout.strip()
    return tag if result.returncode == 0 and valid_tag(tag) else None


def valid_tag(tag):
    return len(tag) <= 64 and re.fullmatch(r"v?[0-9]+(?:\.[0-9]+)*(?:[-+][A-Za-z0-9][A-Za-z0-9.+-]*)?", tag)


def development_version(base, increment):
    return f"v{base.removeprefix('v')}-dev-{increment}"


def next_local_build(project_dir):
    """Share the existing counter across Make/PlatformIO, including parallel builds."""
    project_dir = Path(project_dir)
    with (project_dir / ".build_number.lock").open("a+b") as lock:
        lock.seek(0, os.SEEK_END)
        if not lock.tell():
            lock.write(b"\0")
            lock.flush()
        lock.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(lock.fileno(), msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
        try:
            counter = project_dir / ".build_number"
            previous = counter.read_text().strip() if counter.exists() else "0"
            number = int(previous) + 1 if previous.isdigit() else 1
            temporary = project_dir / ".build_number.tmp"
            temporary.write_text(str(number), encoding="ascii")
            os.replace(temporary, counter)
            return number
        finally:
            lock.seek(0)
            if os.name == "nt":
                msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(lock.fileno(), fcntl.LOCK_UN)


def build_date(now=None):
    now = now or datetime.datetime.now(datetime.timezone.utc)
    return now.astimezone(datetime.timezone.utc).strftime("%Y-%m-%d_%H-%M-%S")


def metadata_from_environment(base_version, environ=None, now=None, source=None):
    environ = os.environ if environ is None else environ
    if "GITHUB_RUN_NUMBER" in environ:
        run = environ["GITHUB_RUN_NUMBER"]
        attempt = environ.get("GITHUB_RUN_ATTEMPT", "1")
        if not run.isdigit() or not attempt.isdigit():
            raise ValueError("GitHub run number and attempt must be numeric")
        build_number = f"{run}.{attempt}"
        tag = environ.get("GITHUB_REF_NAME", "") if environ.get("GITHUB_REF_TYPE") == "tag" else None
    elif "CI_PIPELINE_IID" in environ:
        run = environ["CI_PIPELINE_IID"]
        if not run.isdigit():
            raise ValueError("GitLab pipeline number must be numeric")
        build_number, tag = run, None
    else:
        return None  # Local builds retain the existing counter/manual behavior.
    version = development_version(source or base_version, run)
    if tag is not None:
        if not valid_tag(tag):
            raise ValueError(f"Unsupported firmware release tag: {tag!r}")
        version = tag[1:] if tag.startswith("v") else tag
    return {"version": version, "build_number": build_number,
            "build_date": build_date(now)}


def metadata_for_build(base_version, project_dir, environ=None, now=None):
    tag = source_tag(project_dir)
    metadata = metadata_from_environment(base_version, environ, now, source=tag)
    if metadata is not None:
        return metadata
    increment = next_local_build(project_dir)
    return {"version": development_version(tag or base_version, increment),
            "build_number": str(increment), "build_date": build_date(now)}


def write_build_header(path, metadata):
    contents = "/* Generated build metadata; do not edit or commit. */\n"
    for macro, key in [("VERSION", "version"), ("BUILD_NUMBER", "build_number"), ("BUILD_DATE", "build_date")]:
        contents += f"#ifndef {macro}\n#define {macro} {json.dumps(metadata[key])}\n#endif\n"
    if not path.exists() or path.read_text(encoding="utf-8") != contents:
        path.write_text(contents, encoding="utf-8")


def update_header(path, metadata):
    contents = path.read_text(encoding="utf-8")
    for macro, key in [("VERSION", "version"), ("BUILD_NUMBER", "build_number"), ("BUILD_DATE", "build_date")]:
        pattern = rf"^([ \t]*#[ \t]*define[ \t]+{macro}[ \t]+).*$"
        contents, count = re.subn(pattern, lambda match: match[1] + json.dumps(metadata[key]),
                                  contents, flags=re.MULTILINE)
        if count != 1:
            raise ValueError(f"Expected exactly one {macro} definition in {path}")
    path.write_text(contents, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version-file", type=Path, default=Path(__file__).resolve().parents[1] / "version.h")
    parser.add_argument("--project-dir", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output-header", type=Path, help="Generate a separate header; enables local Git/counter versions")
    args = parser.parse_args()
    contents = args.version_file.read_text(encoding="utf-8")
    base = re.search(r'^\s*#define\s+BASE_VERSION\s+"([^"\n]+)"', contents, re.MULTILINE)
    if not base:
        parser.error("BASE_VERSION is missing from the version header")
    try:
        if args.output_header:
            metadata = metadata_for_build(base[1], args.project_dir)
            write_build_header(args.output_header, metadata)
        else:
            metadata = metadata_from_environment(base[1], source=source_tag(args.project_dir))
        if metadata is None:
            parser.error("CI run metadata is required; local version defaults are left unchanged")
        if not args.output_header:
            update_header(args.version_file, metadata)
    except ValueError as error:
        parser.error(str(error))
    print(f"Firmware version {metadata['version']}; build {metadata['build_number']}; UTC {metadata['build_date']}")


if __name__ == "__main__":
    main()
