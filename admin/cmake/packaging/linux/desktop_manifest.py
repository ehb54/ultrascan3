#!/usr/bin/env python3
"""Write and verify the OL10 desktop accessibility manifest."""

import argparse
import hashlib
import os
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import tarfile


ROOT = "UltraScan3"
MANIFEST = "accessibility-build-manifest.txt"
TRACKED_DIRS = ("bin", "lib")
QT_GUI_LIBRARY = re.compile(r"lib/libQt6Gui\.so(?:\.6(?:\.\d+)*)?")
# This setting is read by QtGui's Linux AT-SPI bridge when the bridge is built.
QT_ATSPI_MARKER = b"QT_LINUX_ACCESSIBILITY_ALWAYS_ON"


def sha256(stream, require_atspi=False):
    digest = hashlib.sha256()
    found_atspi = False
    tail = b""
    for block in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(block)
        if require_atspi and not found_atspi:
            window = tail + block
            found_atspi = QT_ATSPI_MARKER in window
            tail = window[-(len(QT_ATSPI_MARKER) - 1):]
    if require_atspi and not found_atspi:
        raise ValueError("Packaged QtGui lacks the AT-SPI bridge. Rebuild the OL10 toolchain with AT-SPI enabled.")
    return digest.hexdigest()


def check_qt_gui_inventory(files, require_atspi):
    if require_atspi and not any(QT_GUI_LIBRARY.fullmatch(path) for path in files):
        raise ValueError("Missing regular QtGui library directly under lib/")


def render_manifest(commit, files):
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Expected a full Git commit")
    if not files:
        raise ValueError("No packaged regular files under bin/ or lib/")
    lines = [f"source_commit={commit}\n"]
    for relative in sorted(files):
        if any(char in relative for char in "\r\n"):
            raise ValueError(f"Manifest path contains a line break: {relative!r}")
        lines.append(f"{files[relative]}  {relative}\n")
    return "".join(lines).encode("utf-8")


def staged_inventory(stage, require_atspi=False):
    result = {}

    def raise_walk_error(error):
        raise error

    for directory in TRACKED_DIRS:
        folder = stage / directory
        if folder.is_symlink() or not folder.is_dir():
            raise ValueError(f"Missing regular package directory: {folder}")
        for parent, _, filenames in os.walk(folder, onerror=raise_walk_error, followlinks=False):
            for name in filenames:
                path = Path(parent) / name
                if not stat.S_ISREG(path.lstat().st_mode):
                    continue
                relative = path.relative_to(stage).as_posix()
                with path.open("rb") as stream:
                    result[relative] = sha256(stream, require_atspi and bool(QT_GUI_LIBRARY.fullmatch(relative)))
    check_qt_gui_inventory(result, require_atspi)
    return result


def verify_archive(commit, archive, require_atspi=False):
    files = {}
    members = set()
    manifest = None
    with tarfile.open(archive, "r|*") as package:
        for member in package:
            path = PurePosixPath(member.name)
            if not path.parts or path.parts[0] != ROOT or ".." in path.parts:
                raise ValueError(f"Unexpected archive path: {member.name}")
            if path in members:
                raise ValueError(f"Duplicate archive path: {member.name}")
            members.add(path)
            if path == PurePosixPath(ROOT, MANIFEST):
                if not member.isfile():
                    raise ValueError("Embedded manifest must be a regular file")
                with package.extractfile(member) as stream:
                    manifest = stream.read()
            elif len(path.parts) > 2 and path.parts[1] in TRACKED_DIRS and member.isfile():
                relative = PurePosixPath(*path.parts[1:]).as_posix()
                with package.extractfile(member) as stream:
                    files[relative] = sha256(stream, require_atspi and bool(QT_GUI_LIBRARY.fullmatch(relative)))
    check_qt_gui_inventory(files, require_atspi)
    if manifest != render_manifest(commit, files):
        raise ValueError("Embedded manifest differs from the source commit or archive file inventory and hashes")
    print(f"Verified {len(files)} packaged bin/ and lib/ files at {commit}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("write", "verify"))
    parser.add_argument("repository", type=Path)
    parser.add_argument("package", type=Path)
    parser.add_argument("--require-atspi", action="store_true")
    args = parser.parse_args()
    try:
        commit = subprocess.check_output(
            ["git", "-C", str(args.repository), "rev-parse", "--verify", "HEAD"], text=True
        ).strip()
        if args.action == "write":
            files = staged_inventory(args.package, args.require_atspi)
            manifest = args.package / MANIFEST
            # Unlink first so a stale symlink cannot redirect this write.
            manifest.unlink(missing_ok=True)
            manifest.write_bytes(render_manifest(commit, files))
        else:
            verify_archive(commit, args.package, args.require_atspi)
    except (OSError, ValueError, EOFError, tarfile.TarError, subprocess.CalledProcessError) as error:
        print(f"Desktop manifest: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
