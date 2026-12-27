#!/usr/bin/env python3
"""Resolve and validate a pinned UltraScan3 toolchain target from toolchain.lock.json."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

TARGETS: dict[str, dict[str, str]] = {
    "macos-arm64": {
        "runner": "macos-15",
        "group": "macos",
        "kind": "archive",
    },
    "macos-x64": {
        "runner": "macos-15-intel",
        "group": "macos",
        "kind": "archive",
    },
    "windows-x64": {
        "runner": "windows-2022",
        "group": "windows",
        "kind": "archive",
    },
    "ubuntu2404-x64": {
        "runner": "ubuntu-24.04",
        "group": "linux",
        "kind": "container",
        "dockerfile": "buildsys/docker/ubuntu2404.Dockerfile",
        "image_name": "us3-toolchain-ubuntu2404",
    },
    "oraclelinux8-x64": {
        "runner": "ubuntu-24.04",
        "group": "linux",
        "kind": "container",
        "dockerfile": "buildsys/docker/oraclelinux8.Dockerfile",
        "image_name": "us3-toolchain-oraclelinux8",
    },
    "oraclelinux10-x64": {
        "runner": "ubuntu-24.04",
        "group": "linux",
        "kind": "container",
        "dockerfile": "buildsys/docker/oraclelinux10.Dockerfile",
        "image_name": "us3-toolchain-oraclelinux10",
    },
}

# Keep in sync with .github/workflows/toolchain-build.yml (plan job).
COMMON_PATHS = [
    "vcpkg.json",
    "vcpkg-configuration.json",
    "buildsys/vcpkg/overlay-ports",
    "qwtplot3d",
    "admin/cmake/triplets",
    "admin/cmake/toolchain.cmake",
    ".github/workflows/toolchain-build.yml",
]

DRIVER_PATHS = {
    "macos": ["scripts/build-toolchain.sh", "scripts/bootstrap-macos.sh"],
    "windows": ["scripts/build-toolchain.ps1", "scripts/bootstrap-windows.ps1"],
    "linux": ["scripts/build-toolchain.sh", "scripts/bootstrap-linux.sh", ".dockerignore"],
}

_CONTAINER_IMAGE_RE = re.compile(r"^ghcr\.io/(?P<owner>[a-z0-9][a-z0-9._-]*)/(?P<name>[a-z0-9._-]+)\Z")
_CONTAINER_DIGEST_RE = re.compile(r"^sha256:[0-9a-f]{64}\Z")
_ARCHIVE_SHA256_RE = re.compile(r"^[0-9a-f]{64}\Z")
_ASSET_OR_TAG_RE = re.compile(r"^[A-Za-z0-9._-]+\Z")
_REPOSITORY_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*/[A-Za-z0-9._-]+\Z")


class ToolchainResolveError(RuntimeError):
    """Raised when toolchain lock validation or freshness checks fail."""


def _require_safe_str(name: str, value: object, allow_empty: bool = False) -> str:
    if not isinstance(value, str):
        raise ToolchainResolveError(f"Invalid toolchain pin field '{name}': expected string.")
    if "\n" in value or "\r" in value:
        raise ToolchainResolveError(f"Invalid toolchain pin field '{name}': newline characters are forbidden.")
    if not allow_empty and not value:
        raise ToolchainResolveError(f"Missing required toolchain pin field '{name}'.")
    return value


def compute_inputs_digest(target: str, repo_root: Path) -> str:
    """Compute the git-index fingerprint matching toolchain-build.yml."""
    spec = TARGETS.get(target)
    if spec is None:
        raise ToolchainResolveError(f"Unknown toolchain target '{target}'.")

    paths = list(COMMON_PATHS) + list(DRIVER_PATHS[spec["group"]])
    if "dockerfile" in spec:
        dockerfile = spec["dockerfile"]
        paths.extend([dockerfile, dockerfile + ".dockerignore"])

    try:
        tracked = subprocess.check_output(
            ["git", "ls-files", "-s", "-z", "--", *paths],
            cwd=repo_root,
            stderr=subprocess.PIPE,
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        detail = exc.stderr.decode("utf-8", "replace").strip() if isinstance(exc, subprocess.CalledProcessError) else str(exc)
        raise ToolchainResolveError(f"Failed to inspect git inputs for '{target}': {detail}") from exc

    return hashlib.sha256(target.encode() + b"\0" + tracked).hexdigest()


def resolve_toolchain(
    target: str,
    lock_file: Path,
    repo_root: Path,
    allowed_owners: set[str],
    allowed_repos: set[str],
    skip_freshness_check: bool = False,
) -> dict[str, str]:
    """Validate and resolve outputs for a single toolchain target."""
    spec = TARGETS.get(target)
    if spec is None:
        known = ", ".join(sorted(TARGETS))
        raise ToolchainResolveError(f"Unknown toolchain target '{target}'. Known targets: {known}.")

    resolved_lock = lock_file if lock_file.is_absolute() else repo_root / lock_file
    try:
        lock = json.loads(resolved_lock.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ToolchainResolveError(f"Failed to read toolchain lock '{resolved_lock}': {exc}") from exc

    targets = lock.get("targets")
    if not isinstance(targets, dict) or target not in targets or not isinstance(targets[target], dict):
        raise ToolchainResolveError(f"No toolchain pin for target '{target}' in '{resolved_lock}'.")

    pin = targets[target]
    kind = _require_safe_str("kind", pin.get("kind"))
    if kind != spec["kind"]:
        raise ToolchainResolveError(f"Toolchain pin for '{target}' has kind '{kind}', expected '{spec['kind']}'.")

    if kind == "container":
        digest = _require_safe_str("digest", pin.get("digest"))
        if not _CONTAINER_DIGEST_RE.fullmatch(digest):
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' has invalid image digest '{digest}'. "
                "Run .github/workflows/toolchain-build.yml and commit the updated pin."
            )
        image = _require_safe_str("image", pin.get("image"))
        match = _CONTAINER_IMAGE_RE.fullmatch(image)
        if not match:
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' has disallowed container image '{image}' (must be a ghcr.io image)."
            )
        owner = match.group("owner").lower()
        image_name = match.group("name")
        if owner not in allowed_owners:
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' uses untrusted image owner '{match.group('owner')}' "
                f"(allowed: {', '.join(sorted(allowed_owners))})."
            )
        if image_name != spec["image_name"]:
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' points to image '{image_name}', expected '{spec['image_name']}'."
            )
        container = f"{image}@{digest}"
        needs_container = "true"
    else:
        sha256 = _require_safe_str("sha256", pin.get("sha256"))
        if not _ARCHIVE_SHA256_RE.fullmatch(sha256):
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' has invalid sha256 '{sha256}'. "
                "Run .github/workflows/toolchain-build.yml and commit the updated pin."
            )
        asset = _require_safe_str("asset", pin.get("asset"))
        if not _ASSET_OR_TAG_RE.fullmatch(asset) or ".." in asset:
            raise ToolchainResolveError(f"Toolchain pin for '{target}' has invalid asset name '{asset}'.")
        release_tag = _require_safe_str("release_tag", pin.get("release_tag"))
        if not _ASSET_OR_TAG_RE.fullmatch(release_tag) or ".." in release_tag:
            raise ToolchainResolveError(f"Toolchain pin for '{target}' has invalid release_tag '{release_tag}'.")
        repository = _require_safe_str("repository", pin.get("repository"))
        if not _REPOSITORY_RE.fullmatch(repository) or ".." in repository:
            raise ToolchainResolveError(f"Toolchain pin for '{target}' has invalid repository '{repository}'.")
        if repository.lower() not in allowed_repos:
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' uses untrusted repository '{repository}' "
                f"(allowed: {', '.join(sorted(allowed_repos))})."
            )
        container = ""
        needs_container = "false"

    recorded_digest = _require_safe_str("inputs_digest", pin.get("inputs_digest", ""), allow_empty=skip_freshness_check)
    if not skip_freshness_check:
        expected_digest = compute_inputs_digest(target, repo_root)
        if recorded_digest != expected_digest:
            raise ToolchainResolveError(
                f"Toolchain pin for '{target}' is stale: buildsys/toolchain.lock.json records "
                f"inputs_digest='{recorded_digest}', but current inputs hash to '{expected_digest}'. "
                "Dispatch .github/workflows/toolchain-build.yml on this branch to build and commit the "
                "updated pin before re-running CI."
            )

    outputs = {
        "runner": spec["runner"],
        "container": container,
        "needs_container": needs_container,
        "kind": kind,
        "inputs_digest": recorded_digest,
    }
    for key, val in outputs.items():
        _require_safe_str(key, val, allow_empty=(key in ("container", "inputs_digest")))
    return outputs


def _parse_csv_set(value: str) -> set[str]:
    return {item.strip().lower() for item in value.split(",") if item.strip()}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Resolve and validate an UltraScan3 toolchain target.")
    parser.add_argument("--target", required=True, help="Target key in buildsys/toolchain.lock.json")
    parser.add_argument("--lock-file", default="buildsys/toolchain.lock.json", help="Path to toolchain.lock.json")
    parser.add_argument("--repo-root", default=".", help="Repository root for git input hashing")
    parser.add_argument("--allowed-owners", default="ehb54", help="Comma-separated allowed GHCR image owners")
    parser.add_argument("--allowed-repos", default="ehb54/ultrascan3", help="Comma-separated allowed GitHub repositories")
    parser.add_argument("--skip-freshness-check", action="store_true", help="Skip comparing inputs_digest with git ls-files")
    parser.add_argument("--github-output", default="", help="Append key=value lines to the given GITHUB_OUTPUT path")
    args = parser.parse_args(argv)

    try:
        outputs = resolve_toolchain(
            target=args.target,
            lock_file=Path(args.lock_file),
            repo_root=Path(args.repo_root),
            allowed_owners=_parse_csv_set(args.allowed_owners),
            allowed_repos=_parse_csv_set(args.allowed_repos),
            skip_freshness_check=args.skip_freshness_check,
        )
    except ToolchainResolveError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    lines = [f"{key}={value}" for key, value in outputs.items()]
    rendered = "\n".join(lines) + "\n"
    if args.github_output:
        with open(args.github_output, "a", encoding="utf-8") as fh:
            fh.write(rendered)
        print("--- resolved ---", file=sys.stderr)
        print(rendered, end="", file=sys.stderr)
    else:
        print(rendered, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
