#!/usr/bin/env python3
"""Runs clang-tidy only on the lines changed since <base-ref> (no dependency on clang-tidy-diff.py).

usage: clang-tidy-changed.py [--fix] <base-ref> <compile-db-dir> [<compile-db-dir> ...]
Raw clang-tidy output goes to stdout.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
import re
import shutil
import subprocess
import sys

SCOPE = ("gui/", "utils/", "programs/", "test/")
EXT = (".cpp", ".cc", ".cxx", ".h", ".hpp")
TU_EXT = (".cpp", ".cc", ".cxx")
HDR_EXT = (".h", ".hpp")


def _norm_rel(path: str, cwd: str, cwd_real: str) -> str:
    if os.path.isabs(path):
        return os.path.relpath(os.path.realpath(path), cwd_real)
    return os.path.normpath(path)


def main() -> int:
    args = sys.argv[1:]
    fix = "--fix" in args
    args = [a for a in args if a != "--fix"]
    if len(args) < 2:
        sys.stderr.write("usage: clang-tidy-changed.py [--fix] <base-ref> <compile-db-dir> [<compile-db-dir> ...]\n")
        return 2

    base = args[0]
    dbs = args[1:]
    tidy = os.environ.get("CLANG_TIDY", "clang-tidy")
    tidy_bin = shutil.which(tidy)
    if tidy_bin is None:
        sys.stderr.write(f"error: clang-tidy binary not found: {tidy}\n")
        return 2

    for db in dbs:
        db_json = os.path.join(db, "compile_commands.json")
        if not os.path.isfile(db_json):
            sys.stderr.write(f"error: {db_json} not found\n")
            return 2

    diff = subprocess.run(
        ["git", "diff", "-U0", "--no-color", "--diff-filter=AM", base],
        check=True,
        capture_output=True,
        text=True,
        errors="replace",
    ).stdout

    ranges: dict[str, list[list[int]]] = {}
    cur = None
    for line in diff.splitlines():
        if line.startswith("+++ b/"):
            cur = line[6:]
        elif line.startswith("+++ "):
            cur = None
        elif line.startswith("@@") and cur and cur.startswith(SCOPE) and cur.endswith(EXT):
            m = re.search(r"\+(\d+)(?:,(\d+))?", line)
            start, count = int(m.group(1)), int(m.group(2) or 1)
            if count:
                ranges.setdefault(cur, []).append([start, start + count - 1])

    if not ranges:
        return 0

    cwd = os.getcwd()
    cwd_real = os.path.realpath(cwd)
    changed_headers = [f for f in sorted(ranges) if f.endswith(HDR_EXT)]

    invocations: list[tuple[str, str]] = []
    for db in dbs:
        with open(os.path.join(db, "compile_commands.json"), encoding="utf-8") as fh:
            entries = json.load(fh)
        db_files = {_norm_rel(e["file"], cwd, cwd_real) for e in entries}
        db_units = sorted(f for f in ranges if f in db_files and f.endswith(TU_EXT))
        for header in changed_headers:
            tus = sorted(t for t in db_files if os.path.dirname(t) == os.path.dirname(header))
            if tus and not any(t in db_units for t in tus):
                db_units.append(tus[0])
        for unit in db_units:
            invocations.append((db, unit))

    if not invocations:
        return 0

    line_filter = json.dumps([{"name": f, "lines": r} for f, r in ranges.items()])

    def run(item: tuple[str, str]) -> tuple[int, str]:
        db, unit = item
        cmd = (
            [tidy_bin, "-p", db, "--quiet", "--extra-arg=-Wno-unknown-warning-option", "--line-filter=" + line_filter]
            + (["--fix"] if fix else [])
            + [unit]
        )
        res = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
        return res.returncode, res.stdout + res.stderr

    exit_code = 0
    # --fix: run serially so that two TUs never rewrite the same header concurrently
    with ThreadPoolExecutor(max_workers=1 if fix else (os.cpu_count() or 2)) as ex:
        for rc, out in ex.map(run, invocations):
            sys.stdout.write(out)
            if rc not in (0, 1):
                exit_code = 2
            elif rc == 1 and exit_code == 0:
                exit_code = 1
    return exit_code


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:
        sys.stderr.write(f"error: {exc}\n")
        sys.exit(2)
