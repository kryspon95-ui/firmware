#!/usr/bin/env python3
"""Compare the CI build matrix with the environments declared by PlatformIO.

The workflow keeps a hand-maintained list of ``env:`` entries, while PlatformIO
derives its environments from ``platformio.ini`` plus ``boards/*/*.ini``.  The
two lists drift silently: a board can be added to the tree and never built, or
an env can be renamed and the CI keeps building a name that no longer exists.

This script reports the differences.  It is advisory only -- it never edits the
workflow and exits 0 unless ``--strict`` is passed.

Usage:
    python tools/check_ci_matrix.py [--strict]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORKFLOW = ROOT / ".github" / "workflows" / "buil_parallel.yml"

# PlatformIO ini files that can declare a concrete ``[env:<name>]`` section.
INI_GLOBS = ("platformio.ini", "boards/*.ini", "boards/*/*.ini")

_ENV_SECTION = re.compile(r"^\s*\[env:([^\]]+)\]")
# Matrix entries look like: - { env: "m5stack-cardputer", family: "ESP32-S3", }
_MATRIX_ENTRY = re.compile(r'^\s*-\s*\{\s*env:\s*"([^"]+)"')


def declared_envs() -> list[str]:
    """Every concrete env declared anywhere in the PlatformIO config tree."""
    found: set[str] = set()
    for pattern in INI_GLOBS:
        for ini in sorted(ROOT.glob(pattern)):
            for line in ini.read_text(encoding="utf-8", errors="replace").splitlines():
                match = _ENV_SECTION.match(line)
                if match:
                    found.add(match.group(1).strip())
    return sorted(found)


def matrix_envs() -> list[str]:
    """The env names the workflow actually builds."""
    text = WORKFLOW.read_text(encoding="utf-8")
    return sorted(
        match.group(1)
        for match in (_MATRIX_ENTRY.match(line) for line in text.splitlines())
        if match
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--strict",
        action="store_true",
        help="exit 1 when the two lists differ (for CI gating)",
    )
    args = parser.parse_args()

    if not WORKFLOW.exists():
        print(f"workflow not found: {WORKFLOW}", file=sys.stderr)
        return 2

    declared = declared_envs()
    built = matrix_envs()

    missing = sorted(set(declared) - set(built))
    orphaned = sorted(set(built) - set(declared))

    print(f"envs declared in PlatformIO : {len(declared)}")
    print(f"envs built by the CI matrix : {len(built)}")
    print()

    if orphaned:
        print(f"!! {len(orphaned)} env(s) built by CI but not declared anywhere:")
        for env in orphaned:
            print(f"     {env}")
        print("   -> the workflow references a name that no longer exists")
        print()

    if missing:
        print(f".. {len(missing)} env(s) declared but never built:")
        for env in missing:
            print(f"     {env}")
        print("   -> expected for LAUNCHER_*/experimental boards, otherwise a gap")
        print()

    if not missing and not orphaned:
        print("matrix and PlatformIO environments agree")

    return 1 if (args.strict and (missing or orphaned)) else 0


if __name__ == "__main__":
    raise SystemExit(main())
