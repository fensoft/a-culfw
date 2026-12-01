import os
import re
import subprocess
import sys

Import("env")

if env.GetOption("clean"):
    Return()

sys.path.insert(0, os.path.join(env["PROJECT_DIR"], "scripts"))
from build_metadata import development_version, metadata_for_build, source_tag

# Pfade
VERSION_FILE = os.path.join(env['PROJECT_DIR'], "version.h")
COUNTER_FILE = os.path.join(env['PROJECT_DIR'], ".build_number")


# ----------------------------------------------------------------------------
# Optional local snapshot. Normal builds never stage or commit source files.
# CULFW_BUILD_SNAPSHOT=1 explicitly enables staging the whole working tree.
# ----------------------------------------------------------------------------

def _is_ci():
    return (any(k in os.environ for k in ("GITHUB_RUN_NUMBER", "CI_PIPELINE_IID"))
            or os.environ.get("CI", "").lower() in ("1", "true", "yes"))


def _peek_prev_build_number():
    """Aktueller Counter-Stand auf der Platte (= zuletzt gebauter Build)."""
    if not os.path.exists(COUNTER_FILE):
        return 0
    try:
        with open(COUNTER_FILE, 'r') as f:
            content = f.read().strip()
            if content.isdigit():
                return int(content)
    except Exception:
        pass
    return 0


def _git(args, project_dir, capture=False):
    try:
        return subprocess.run(
            ["git"] + args,
            cwd=project_dir,
            capture_output=capture,
            text=True,
            check=False,
        )
    except FileNotFoundError:
        return None  # git nicht installiert


def maybe_build_snapshot(base_ver, project_dir):
    if os.environ.get("CULFW_BUILD_SNAPSHOT") != "1" or _is_ci():
        return
    # in einem git-Repo?
    r = _git(["rev-parse", "--git-dir"], project_dir, capture=True)
    if r is None or r.returncode != 0:
        return
    # dirty WT?
    r = _git(["status", "--porcelain"], project_dir, capture=True)
    if r is None or r.returncode != 0 or not r.stdout.strip():
        return
    prev_build = _peek_prev_build_number()
    prev_version = development_version(source_tag(project_dir) or base_ver, prev_build)
    staged = _git(["add", "-A"], project_dir)
    if staged is None or staged.returncode != 0:
        print(f"[increment_version] git add failed; skip snapshot")
        return
    cm = _git(
        ["commit", "-m", f"build snapshot {prev_version}"],
        project_dir, capture=True,
    )
    if cm is None:
        return
    if cm.returncode != 0:
        # i.d.R. "nothing to commit" - nach add waren alle Aenderungen evtl. gitignored
        print(f"[increment_version] snapshot skipped: "
              f"{(cm.stdout or cm.stderr).strip()}")
        return
    print(f"\033[96m[increment_version] snapshot committed @ {prev_version}\033[0m")

def get_base_version():
    """Liest BASE_VERSION aus version.h"""
    ver_str = "0.00"
    if os.path.exists(VERSION_FILE):
        with open(VERSION_FILE, 'r') as f:
            content = f.read()
            # Suche nach: #define BASE_VERSION "1.26"
            match = re.search(r'#define\s+BASE_VERSION\s+"(.*)"', content)
            if match:
                ver_str = match.group(1)
    return ver_str

# --- MAIN ---

# 1. Daten sammeln
base_ver = get_base_version()

# 1a. Snapshot des dirty WT VOR dem Counter-Bump (lokal, nicht in CI).
#     Label = vorherige Version (= zuletzt gebauter Stand, jetzt mit Edits).
maybe_build_snapshot(base_ver, env['PROJECT_DIR'])

metadata = metadata_for_build(base_ver, env['PROJECT_DIR'])
build_num = metadata["build_number"]
build_date = metadata["build_date"]

# Shared metadata supplies the release tag or source-tag development version.
full_version = metadata["version"]

# 3. Ausgabe für dich
print("\033[96m")
print("*******************************************")
print("* FIRMWARE VERSION UPDATE                 *")
print("*******************************************")
print(f"* Base Version: {base_ver}")
print(f"* Build Number: {build_num}")
print(f"* New Version:  {full_version}")
print(f"* Build Date:   {build_date}")
print("*******************************************")
print("\033[0m")

# 4. Injecting: Wir überschreiben das Makro VERSION für den Compiler
# Die Backslashes sind wichtig für C-Strings: \"1.26.42\"
env.Append(CPPDEFINES=[
    ("VERSION", f'\\"{full_version}\\"'),
    ("BUILD_NUMBER", f'\\"{build_num}\\"'),
    ("BUILD_DATE", f'\\"{build_date}\\"')
])
