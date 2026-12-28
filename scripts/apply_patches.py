#!/usr/bin/env python3
# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.
"""Apply required Cling source patches.

Usage: python scripts/apply_patches.py [--all] [--cling-src <path>]

  --all            Also apply optional patches (undo crash fix, etc.)
  --cling-src <p>  Path to cling source directory (default: auto-detect)

Auto-detection order:
  1. --cling-src flag
  2. CLING_SRC_DIR environment variable
  3. deps/cling-src (auto-cloned by build_cling.py)
  4. ../3rd_party/cling-src (sibling layout)

Safe to run multiple times — already-applied patches are skipped.
"""

import os
import subprocess
import sys
from pathlib import Path
from typing import Optional

SCRIPT_DIR = Path(__file__).resolve().parent
ROOT_DIR = SCRIPT_DIR.parent
PATCHES_DIR = ROOT_DIR / "patches"


def find_cling_src() -> Optional[Path]:
    """Locate cling-src directory; None when nothing is found."""
    # 1. --cling-src flag
    for i, arg in enumerate(sys.argv):
        if arg == "--cling-src" and i + 1 < len(sys.argv):
            return Path(sys.argv[i + 1]).resolve()

    # 2. Environment variable
    env = os.environ.get("CLING_SRC_DIR")
    if env:
        return Path(env).resolve()

    # 3. Local deps (auto-cloned by build_cling.py)
    candidate = ROOT_DIR / "deps" / "cling-src"
    if (candidate / ".git").exists():
        return candidate

    # 4. Sibling layout: ../3rd_party/cling-src
    candidate = ROOT_DIR.parent / "3rd_party" / "cling-src"
    if (candidate / ".git").exists():
        return candidate

    # Not Path(): that is ".", which would patch whatever repo the caller is in.
    return None


CLING_SRC = find_cling_src()

REQUIRED_PATCHES = [
    ("0001-noruntime-atexit-guard.patch",
     "required: guard atexit interception for clean PCH generation"),
    ("0002-msvc-clang-build-static.patch",
     "required: suppress LLVM/Clang dllexport in static builds"),
    ("0004-redirectable-cling-outs.patch",
     "required: make cling::outs() redirectable for output capture"),
    # 0005 (build UserInterface), 0006 (libcling links clangInterpreter) and
    # 0007 (disable concurrent compilation) were dropped: upstream cling has
    # the same changes (298db457 with CLING_MINIMAL=OFF, libcling linkage,
    # d17bb76e). See git history for the old patch files.
    ("0009-value-display-hook.patch",
     "required: cling::Value::setDisplayHook for Interpreter::setDisplayCallback"),
    ("0010-reuse-weak-symbols-keep-aliasees.patch",
     "required: keep alias targets defined (Clang 22 MSVC ??_E -> ??_G aliases)"),
    ("0011-autocomplete-syntax-only.patch",
     "required: code completion parses only (no temp object file; invalid name on Windows)"),
    ("0012-namespace-aware-code-completion.patch",
     "required: complete inside namespaces/classes and the interpreter's macros (cling-owned completer, not clang-repl's)"),
    ("0013-windows-no-legacy-msvcrt-binding.patch",
     "required: Windows: JIT code never binds to msvcrt.dll (printf output was lost), prefers msvcp140.dll to msvcp_win.dll"),
]

OPTIONAL_PATCHES = [
    ("0003-fix-declunloader-usingshadowdecl-crash.patch",
     "optional: fix undo() crash with using-shadow declarations"),
    ("0008-msvc-skip-filesystem-printvalue.patch",
     "optional: skip <filesystem> in RuntimePrintValue.h on MSVC (xlocmon mangling bug)"),
]


def apply_patch(patch: str, label: str) -> str:
    """Apply one patch. Returns "applied", "already", "missing" or "conflict"."""
    patch_path = PATCHES_DIR / patch
    if not patch_path.exists():
        print(f"  WARNING: {patch} not found in {PATCHES_DIR}")
        return "missing"

    def check(*extra):
        return subprocess.run(
            ["git", "-C", str(CLING_SRC), "apply", "--check", *extra,
             str(patch_path)],
            capture_output=True, text=True)

    fwd = check()
    if fwd.returncode == 0:
        subprocess.run(
            ["git", "-C", str(CLING_SRC), "apply", str(patch_path)],
            check=True)
        print(f"  Applied: {patch} ({label})")
        return "applied"
    if check("-R").returncode == 0:
        print(f"  Already applied: {patch}")
        return "already"
    print(f"  CONFLICT: {patch} ({label})")
    for line in fwd.stderr.strip().splitlines()[:5]:
        print(f"    {line}")
    return "conflict"


def main() -> int:
    if "-h" in sys.argv or "--help" in sys.argv:
        print(__doc__)
        return 0
    if CLING_SRC is None or not (CLING_SRC / ".git").exists():
        print("Error: cling-src directory not found.")
        print("Either:")
        print("  - Pass: --cling-src <path>")
        print("  - Set:  env CLING_SRC_DIR=<path>")
        print("  - Place cling-src in ../3rd_party/ (monorepo layout)")
        print(f"  (tried: {CLING_SRC or 'deps/cling-src, ../3rd_party/cling-src'})")
        return 1

    apply_all = "--all" in sys.argv

    print("Applying cling-src patches...")
    failed = [patch for patch, label in REQUIRED_PATCHES
              if apply_patch(patch, label) in ("conflict", "missing")]

    if apply_all:
        for patch, label in OPTIONAL_PATCHES:
            if apply_patch(patch, label) == "conflict":
                print(f"  (optional patch {patch} skipped)")

    if failed:
        print(f"\nERROR: required patches did not apply: {', '.join(failed)}")
        print("cling-src may have moved; rebase these patches.")
        return 1
    print("\nDone.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
