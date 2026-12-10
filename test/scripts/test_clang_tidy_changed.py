"""Unit tests for scripts/clang-tidy-changed.py and scripts/run-clang-tidy-diff.sh."""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = Path(__file__).resolve().parents[2]
CHANGED_PY = REPO_ROOT / "scripts/clang-tidy-changed.py"
DIFF_SH = REPO_ROOT / "scripts/run-clang-tidy-diff.sh"


class ClangTidyChangedTest(unittest.TestCase):
    def _setup_repo(self, root: Path) -> tuple[Path, Path, Path, Path]:
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        subprocess.run(["git", "config", "user.email", "test@example.com"], cwd=root, check=True)
        subprocess.run(["git", "config", "user.name", "Test"], cwd=root, check=True)

        # Copy helper scripts into the temp repo so run-clang-tidy-diff.sh runs cleanly there.
        (root / "scripts").mkdir(parents=True, exist_ok=True)
        shutil.copy2(CHANGED_PY, root / "scripts/clang-tidy-changed.py")
        shutil.copy2(DIFF_SH, root / "scripts/run-clang-tidy-diff.sh")
        (root / "scripts/run-clang-tidy-diff.sh").chmod(0o755)

        files = {
            "utils/a.cpp": "int a() { return 0; }\n",
            "programs/us_mpi_analysis/b.cpp": "int b() { return 0; }\n",
            "test/c.cpp": "int c() { return 0; }\n",
        }
        for rel, content in files.items():
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(content, encoding="utf-8")

        subprocess.run(["git", "add", "."], cwd=root, check=True)
        subprocess.run(["git", "commit", "-q", "-m", "base"], cwd=root, check=True)

        # Modify all 3 files after base commit.
        for rel in files:
            (root / rel).write_text(files[rel] + "int extra = 1;\n", encoding="utf-8")
        subprocess.run(["git", "add", "."], cwd=root, check=True)
        subprocess.run(["git", "commit", "-q", "-m", "change"], cwd=root, check=True)

        # Create two compile databases with distinct translation unit sets.
        db1 = root / "build/db1"
        db2 = root / "build/db2"
        db1.mkdir(parents=True)
        db2.mkdir(parents=True)
        (db1 / "compile_commands.json").write_text(
            json.dumps([
                {"directory": str(db1), "command": "g++ -c utils/a.cpp", "file": str(root / "utils/a.cpp")},
                {"directory": str(db1), "command": "g++ -c test/c.cpp", "file": str(root / "test/c.cpp")},
            ]),
            encoding="utf-8",
        )
        (db2 / "compile_commands.json").write_text(
            json.dumps([
                {"directory": str(db2), "command": "g++ -c utils/a.cpp", "file": str(root / "utils/a.cpp")},
                {
                    "directory": str(db2),
                    "command": "g++ -c programs/us_mpi_analysis/b.cpp",
                    "file": str(root / "programs/us_mpi_analysis/b.cpp"),
                },
            ]),
            encoding="utf-8",
        )

        # Fake clang-tidy recording every invocation and emitting sample findings.
        log_file = root / "invocations.log"
        fake_tidy = root / "fake-clang-tidy"
        fake_tidy.write_text(
            f"""#!/usr/bin/env python3
import json, os, sys
log_path = {str(log_file)!r}
with open(log_path, "a", encoding="utf-8") as fh:
    fh.write(json.dumps(sys.argv[1:]) + "\\n")
db = sys.argv[sys.argv.index("-p") + 1]
unit = sys.argv[-1]
if unit == "utils/a.cpp":
    # Identical finding emitted in both DB1 and DB2 to verify deduplication.
    print("utils/a.cpp:2:1: warning: Null pointer dereference [clang-analyzer-core.NullDereference]")
    sys.exit(1)
if unit == "programs/us_mpi_analysis/b.cpp":
    print("programs/us_mpi_analysis/b.cpp:2:1: warning: use nullptr [modernize-use-nullptr]")
if unit == "test/c.cpp":
    print("test/c.cpp:2:1: warning: use nullptr [modernize-use-nullptr]")
sys.exit(0)
""",
            encoding="utf-8",
        )
        fake_tidy.chmod(0o755)
        return db1, db2, fake_tidy, log_file

    def test_missing_clang_tidy_fails_loudly(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            db1, _db2, _fake, _log = self._setup_repo(root)
            env = {**os.environ, "CLANG_TIDY": str(root / "does-not-exist")}

            proc_py = subprocess.run(
                [sys.executable, "scripts/clang-tidy-changed.py", "HEAD~1", str(db1)],
                cwd=root,
                env=env,
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc_py.returncode, 2)
            self.assertIn("not found", proc_py.stderr)

            proc_sh = subprocess.run(
                ["bash", "scripts/run-clang-tidy-diff.sh", "HEAD~1", str(db1)],
                cwd=root,
                env=env,
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc_sh.returncode, 2)
            self.assertIn("not found", proc_sh.stderr)

    def test_multi_db_routing_dedup_summary_and_blocking_flag(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            db1, db2, fake_tidy, log_file = self._setup_repo(root)
            env = {**os.environ, "CLANG_TIDY": str(fake_tidy), "TIDY_SECURITY_BLOCKING": "false"}

            proc = subprocess.run(
                ["bash", "scripts/run-clang-tidy-diff.sh", "HEAD~1", "build/db1", "build/db2"],
                cwd=root,
                env=env,
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr + proc.stdout)

            calls = [json.loads(line) for line in log_file.read_text(encoding="utf-8").splitlines()]
            seen_pairs = {(c[c.index("-p") + 1], c[-1]) for c in calls}
            self.assertEqual(
                seen_pairs,
                {
                    ("build/db1", "utils/a.cpp"),
                    ("build/db1", "test/c.cpp"),
                    ("build/db2", "utils/a.cpp"),
                    ("build/db2", "programs/us_mpi_analysis/b.cpp"),
                },
            )
            for c in calls:
                self.assertIn("--extra-arg=-Wno-unknown-warning-option", c)

            # Deduplicated counts: 1 security finding (from utils/a.cpp across 2 DBs), 2 style findings.
            summary = json.loads((root / "tidy-summary.json").read_text(encoding="utf-8"))
            self.assertEqual(summary["security_count"], 1)
            self.assertEqual(summary["style_count"], 2)
            self.assertEqual(summary["files_with_issues"], 3)
            self.assertEqual(summary["security_files_with_issues"], 1)
            self.assertEqual((root / "tidy.security.count").read_text(encoding="utf-8"), "1")
            self.assertIn("::error file=utils/a.cpp,line=2,col=1,title=clang-tidy clang-analyzer-core.NullDereference::", proc.stdout)
            self.assertIn("::warning file=programs/us_mpi_analysis/b.cpp", proc.stdout)
            self.assertIn("::warning file=test/c.cpp", proc.stdout)

            # Blocking mode returns exit code 1 when security findings > 0.
            env_block = {**env, "TIDY_SECURITY_BLOCKING": "true"}
            proc_block = subprocess.run(
                ["bash", "scripts/run-clang-tidy-diff.sh", "HEAD~1", "build/db1", "build/db2"],
                cwd=root,
                env=env_block,
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc_block.returncode, 1)

    def test_compile_errors_crash_and_bad_db_exit_2(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            db1, _db2, _fake, _log = self._setup_repo(root)

            diag_tidy = root / "diag-clang-tidy"
            diag_tidy.write_text(
                """#!/usr/bin/env python3
import sys
unit = sys.argv[-1]
if unit == "test/c.cpp":
    print("test/c.cpp:1:10: error: 'missing.moc' file not found [clang-diagnostic-error]")
    sys.exit(1)
sys.exit(0)
""",
                encoding="utf-8",
            )
            diag_tidy.chmod(0o755)

            proc_diag = subprocess.run(
                ["bash", "scripts/run-clang-tidy-diff.sh", "HEAD~1", str(db1)],
                cwd=root,
                env={**os.environ, "CLANG_TIDY": str(diag_tidy), "TIDY_SECURITY_BLOCKING": "false"},
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc_diag.returncode, 2)
            summary = json.loads((root / "tidy-summary.json").read_text(encoding="utf-8"))
            self.assertEqual(summary["compile_errors"], 1)
            self.assertEqual(summary["style_count"], 0)
            self.assertIn("compile error", proc_diag.stdout)

            crash_tidy = root / "crash-clang-tidy"
            crash_tidy.write_text("#!/bin/sh\nexit 3\n", encoding="utf-8")
            crash_tidy.chmod(0o755)
            for cmd in (
                [sys.executable, "scripts/clang-tidy-changed.py", "HEAD~1", str(db1)],
                ["bash", "scripts/run-clang-tidy-diff.sh", "HEAD~1", str(db1)],
            ):
                proc_crash = subprocess.run(
                    cmd,
                    cwd=root,
                    env={**os.environ, "CLANG_TIDY": str(crash_tidy)},
                    text=True,
                    capture_output=True,
                )
                self.assertEqual(proc_crash.returncode, 2)

            (db1 / "compile_commands.json").write_text("{not-json", encoding="utf-8")
            proc_bad_json = subprocess.run(
                [sys.executable, "scripts/clang-tidy-changed.py", "HEAD~1", str(db1)],
                cwd=root,
                env={**os.environ, "CLANG_TIDY": str(diag_tidy)},
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc_bad_json.returncode, 2)
            self.assertIn("error:", proc_bad_json.stderr)


if __name__ == "__main__":
    unittest.main()
