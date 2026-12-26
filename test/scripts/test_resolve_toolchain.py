"""Unit tests for scripts/resolve-toolchain.py."""

from __future__ import annotations

import copy
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_PATH = REPO_ROOT / "scripts/resolve-toolchain.py"


def _load_module():
    spec = importlib.util.spec_from_file_location("resolve_toolchain", SCRIPT_PATH)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    sys.modules["resolve_toolchain"] = module
    spec.loader.exec_module(module)
    return module


rt = _load_module()


class ResolveToolchainTest(unittest.TestCase):
    def setUp(self) -> None:
        self.live_lock = json.loads((REPO_ROOT / "buildsys/toolchain.lock.json").read_text(encoding="utf-8"))

    def _write_lock(self, root: Path, lock_data: dict) -> Path:
        lock_path = root / "buildsys/toolchain.lock.json"
        lock_path.parent.mkdir(parents=True, exist_ok=True)
        lock_path.write_text(json.dumps(lock_data, indent=2) + "\n", encoding="utf-8")
        return lock_path

    def _init_git_repo(self, root: Path) -> None:
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        subprocess.run(["git", "config", "user.email", "test@example.com"], cwd=root, check=True)
        subprocess.run(["git", "config", "user.name", "Test"], cwd=root, check=True)
        for rel in [
            "vcpkg.json",
            "vcpkg-configuration.json",
            "buildsys/vcpkg/overlay-ports/dummy.txt",
            "qwtplot3d/dummy.txt",
            "admin/cmake/triplets/x64-linux-dynamic.cmake",
            "admin/cmake/toolchain.cmake",
            ".github/workflows/toolchain-build.yml",
            "scripts/build-toolchain.sh",
            "scripts/bootstrap-linux.sh",
            "buildsys/docker/ubuntu2404.Dockerfile",
        ]:
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(f"placeholder {rel}\n", encoding="utf-8")
        subprocess.run(["git", "add", "."], cwd=root, check=True)

    def test_live_lock_all_targets_validate(self) -> None:
        expected_runners = {
            "macos-arm64": ("macos-15", "archive", "false"),
            "macos-x64": ("macos-15-intel", "archive", "false"),
            "windows-x64": ("windows-2022", "archive", "false"),
            "ubuntu2404-x64": ("ubuntu-24.04", "container", "true"),
            "oraclelinux8-x64": ("ubuntu-24.04", "container", "true"),
            "oraclelinux10-x64": ("ubuntu-24.04", "container", "true"),
        }
        for target, (runner, kind, needs_container) in expected_runners.items():
            with self.subTest(target=target):
                outputs = rt.resolve_toolchain(
                    target=target,
                    lock_file=Path("buildsys/toolchain.lock.json"),
                    repo_root=REPO_ROOT,
                    allowed_owners={"ehb54"},
                    allowed_repos={"ehb54/ultrascan3"},
                    skip_freshness_check=True,
                )
                self.assertEqual(outputs["runner"], runner)
                self.assertEqual(outputs["kind"], kind)
                self.assertEqual(outputs["needs_container"], needs_container)
                self.assertEqual(outputs["inputs_digest"], self.live_lock["targets"][target]["inputs_digest"])
                self.assertRegex(rt.compute_inputs_digest(target, REPO_ROOT), r"^[0-9a-f]{64}$")
                if kind == "container":
                    pin = self.live_lock["targets"][target]
                    self.assertEqual(outputs["container"], f"{pin['image']}@{pin['digest']}")
                else:
                    self.assertEqual(outputs["container"], "")

    def test_container_validation_rejects_bad_pins(self) -> None:
        cases = [
            ("empty digest", {"digest": ""}),
            ("tag instead of digest", {"digest": "qt6"}),
            ("short sha256", {"digest": "sha256:abcd"}),
            ("uppercase hex digest", {"digest": "sha256:" + "A" * 64}),
            ("non-ghcr registry", {"image": "docker.io/ehb54/us3-toolchain-ubuntu2404"}),
            ("untrusted owner", {"image": "ghcr.io/attacker/us3-toolchain-ubuntu2404"}),
            ("wrong image name", {"image": "ghcr.io/ehb54/us3-toolchain-oraclelinux8"}),
            ("newline in digest", {"digest": self.live_lock["targets"]["ubuntu2404-x64"]["digest"] + "\nfoo=bar"}),
            ("newline in image", {"image": "ghcr.io/ehb54/us3-toolchain-ubuntu2404\nfoo=bar"}),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for label, override in cases:
                with self.subTest(case=label):
                    lock = copy.deepcopy(self.live_lock)
                    lock["targets"]["ubuntu2404-x64"].update(override)
                    lock_path = self._write_lock(root, lock)
                    with self.assertRaises(rt.ToolchainResolveError):
                        rt.resolve_toolchain(
                            target="ubuntu2404-x64",
                            lock_file=lock_path,
                            repo_root=root,
                            allowed_owners={"ehb54"},
                            allowed_repos={"ehb54/ultrascan3"},
                            skip_freshness_check=True,
                        )

    def test_archive_validation_rejects_bad_pins(self) -> None:
        cases = [
            ("missing sha256", {"sha256": ""}),
            ("bad sha256", {"sha256": "not-a-hash"}),
            ("untrusted repo", {"repository": "attacker/ultrascan3"}),
            ("invalid repo format", {"repository": "ehb54/ultrascan3/extra"}),
            ("path traversal asset", {"asset": "../evil.tar.zst"}),
            ("slash in asset", {"asset": "dir/evil.tar.zst"}),
            ("dotdot in asset", {"asset": "us3..evil.tar.zst"}),
            ("invalid release tag", {"release_tag": "tag/with/slash"}),
            ("newline in asset", {"asset": "us3.tar.zst\nrunner=evil"}),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for label, override in cases:
                with self.subTest(case=label):
                    lock = copy.deepcopy(self.live_lock)
                    lock["targets"]["macos-arm64"].update(override)
                    lock_path = self._write_lock(root, lock)
                    with self.assertRaises(rt.ToolchainResolveError):
                        rt.resolve_toolchain(
                            target="macos-arm64",
                            lock_file=lock_path,
                            repo_root=root,
                            allowed_owners={"ehb54"},
                            allowed_repos={"ehb54/ultrascan3"},
                            skip_freshness_check=True,
                        )

    def test_fork_allowlists_accept_fork_and_defaults_reject(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lock = copy.deepcopy(self.live_lock)
            lock["targets"]["ubuntu2404-x64"]["image"] = "ghcr.io/doluk/us3-toolchain-ubuntu2404"
            lock["targets"]["macos-arm64"]["repository"] = "doluk/ultrascan3"
            lock_path = self._write_lock(root, lock)

            for target in ("ubuntu2404-x64", "macos-arm64"):
                with self.assertRaises(rt.ToolchainResolveError):
                    rt.resolve_toolchain(
                        target=target,
                        lock_file=lock_path,
                        repo_root=root,
                        allowed_owners={"ehb54"},
                        allowed_repos={"ehb54/ultrascan3"},
                        skip_freshness_check=True,
                    )
                resolved = rt.resolve_toolchain(
                    target=target,
                    lock_file=lock_path,
                    repo_root=root,
                    allowed_owners={"ehb54", "doluk"},
                    allowed_repos={"ehb54/ultrascan3", "doluk/ultrascan3"},
                    skip_freshness_check=True,
                )
                self.assertTrue(resolved["runner"])

    def test_freshness_check_detects_modified_inputs_and_skip_flag_bypasses(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._init_git_repo(root)
            digest = rt.compute_inputs_digest("ubuntu2404-x64", root)

            lock = copy.deepcopy(self.live_lock)
            lock["targets"]["ubuntu2404-x64"]["inputs_digest"] = digest
            lock_path = self._write_lock(root, lock)

            resolved = rt.resolve_toolchain(
                target="ubuntu2404-x64",
                lock_file=lock_path,
                repo_root=root,
                allowed_owners={"ehb54"},
                allowed_repos={"ehb54/ultrascan3"},
            )
            self.assertEqual(resolved["inputs_digest"], digest)

            (root / "vcpkg.json").write_text('{"changed": true}\n', encoding="utf-8")
            subprocess.run(["git", "add", "vcpkg.json"], cwd=root, check=True)

            with self.assertRaises(rt.ToolchainResolveError) as ctx:
                rt.resolve_toolchain(
                    target="ubuntu2404-x64",
                    lock_file=lock_path,
                    repo_root=root,
                    allowed_owners={"ehb54"},
                    allowed_repos={"ehb54/ultrascan3"},
                )
            self.assertIn("toolchain-build.yml", str(ctx.exception))

            bypassed = rt.resolve_toolchain(
                target="ubuntu2404-x64",
                lock_file=lock_path,
                repo_root=root,
                allowed_owners={"ehb54"},
                allowed_repos={"ehb54/ultrascan3"},
                skip_freshness_check=True,
            )
            self.assertEqual(bypassed["inputs_digest"], digest)

    def test_unknown_target_and_kind_mismatch_fail(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lock = copy.deepcopy(self.live_lock)
            lock["targets"]["ubuntu2404-x64"]["kind"] = "archive"
            lock_path = self._write_lock(root, lock)

            with self.assertRaises(rt.ToolchainResolveError):
                rt.resolve_toolchain(
                    target="nonexistent-target",
                    lock_file=lock_path,
                    repo_root=root,
                    allowed_owners={"ehb54"},
                    allowed_repos={"ehb54/ultrascan3"},
                    skip_freshness_check=True,
                )
            with self.assertRaises(rt.ToolchainResolveError):
                rt.resolve_toolchain(
                    target="ubuntu2404-x64",
                    lock_file=lock_path,
                    repo_root=root,
                    allowed_owners={"ehb54"},
                    allowed_repos={"ehb54/ultrascan3"},
                    skip_freshness_check=True,
                )

    def test_cli_github_output_writes_exact_lines(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_file = Path(tmp) / "github_output.txt"
            proc = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT_PATH),
                    "--target",
                    "ubuntu2404-x64",
                    "--repo-root",
                    str(REPO_ROOT),
                    "--skip-freshness-check",
                    "--github-output",
                    str(out_file),
                ],
                text=True,
                capture_output=True,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(proc.stdout, "")
            content = out_file.read_text(encoding="utf-8")
            lines = dict(line.split("=", 1) for line in content.strip().splitlines())
            pin = self.live_lock["targets"]["ubuntu2404-x64"]
            self.assertEqual(
                lines,
                {
                    "runner": "ubuntu-24.04",
                    "container": f"{pin['image']}@{pin['digest']}",
                    "needs_container": "true",
                    "kind": "container",
                    "inputs_digest": pin["inputs_digest"],
                },
            )


if __name__ == "__main__":
    unittest.main()
