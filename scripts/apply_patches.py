#!/usr/bin/env python3
# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.
"""Apply the required Cling and LLVM source patches.

Usage: python scripts/apply_patches.py [--all] [--cling-src <path>] [--llvm-src <path>]

  --all            Also apply optional patches (undo crash fix, etc.)
  --cling-src <p>  Path to the cling source directory (default: auto-detect)
  --llvm-src <p>   Path to the llvm-project root, or to its llvm/ directory
                   (default: auto-detect)

Patches in patches/ apply to cling-src, patches in patches/llvm/ to
llvm-project. Auto-detection order, cling-src / llvm-project:
  1. --cling-src / --llvm-src flag
  2. CLING_SRC_DIR / LLVM_SRC_DIR environment variable
     (LLVM_SRC_DIR names llvm-project/llvm, as for CMake; its parent is used)
  3. deps/cling-src / deps/llvm-project (auto-cloned by build_cling.py)
  4. ../3rd_party/cling-src / ../3rd_party/llvm-project (sibling layout)

Safe to run multiple times: already-applied patches are skipped. When an LLVM
patch is newly applied, an existing Cling build must rebuild the LLVM library
it changes (the message names it).
"""

import os
import subprocess
import sys
from pathlib import Path
from typing import Optional

SCRIPT_DIR = Path(__file__).resolve().parent
ROOT_DIR = SCRIPT_DIR.parent
PATCHES_DIR = ROOT_DIR / "patches"
LLVM_PATCHES_DIR = PATCHES_DIR / "llvm"


def flag_value(name: str) -> Optional[str]:
    for i, arg in enumerate(sys.argv):
        if arg == name and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
    return None


def find_cling_src() -> Optional[Path]:
    """Locate cling-src directory; None when nothing is found."""
    flag = flag_value("--cling-src")
    if flag:
        return Path(flag).resolve()

    env = os.environ.get("CLING_SRC_DIR")
    if env:
        return Path(env).resolve()

    candidate = ROOT_DIR / "deps" / "cling-src"
    if (candidate / ".git").exists():
        return candidate

    candidate = ROOT_DIR.parent / "3rd_party" / "cling-src"
    if (candidate / ".git").exists():
        return candidate

    # Not Path(): that is ".", which would patch whatever repo the caller is in.
    return None


def llvm_project_root(path: Path) -> Path:
    """Accept llvm-project/ or llvm-project/llvm/ (what LLVM_SRC_DIR names)."""
    path = path.resolve()
    if not (path / "clang").is_dir() and (path.parent / "clang").is_dir():
        return path.parent
    return path


def find_llvm_src() -> Optional[Path]:
    """Locate the llvm-project root; None when nothing is found."""
    flag = flag_value("--llvm-src")
    if flag:
        return llvm_project_root(Path(flag))

    env = os.environ.get("LLVM_SRC_DIR")
    if env:
        return llvm_project_root(Path(env))

    candidate = ROOT_DIR / "deps" / "llvm-project"
    if (candidate / "clang").is_dir():
        return candidate

    candidate = ROOT_DIR.parent / "3rd_party" / "llvm-project"
    if (candidate / "clang").is_dir():
        return candidate

    return None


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

# (patch, label, the LLVM library an existing Cling build must rebuild)
LLVM_PATCHES = [
    ("0001-repl-compound-stmt-input-end.patch",
     "required: a compound statement stops at the end of REPL input "
     "(an unbalanced '(' in a snippet hung the parser forever)",
     "clangParse"),
]


def apply_patch(src: Path, patch_path: Path, label: str) -> str:
    """Apply one patch to `src`. Returns "applied", "already", "missing" or "conflict"."""
    if not patch_path.exists():
        print(f"  WARNING: {patch_path.name} not found in {patch_path.parent}")
        return "missing"

    def check(*extra):
        return subprocess.run(
            ["git", "-C", str(src), "apply", "--check", *extra, str(patch_path)],
            capture_output=True, text=True)

    fwd = check()
    if fwd.returncode == 0:
        subprocess.run(["git", "-C", str(src), "apply", str(patch_path)], check=True)
        print(f"  Applied: {patch_path.name} ({label})")
        return "applied"
    if check("-R").returncode == 0:
        print(f"  Already applied: {patch_path.name}")
        return "already"
    print(f"  CONFLICT: {patch_path.name} ({label})")
    for line in fwd.stderr.strip().splitlines()[:5]:
        print(f"    {line}")
    return "conflict"


def main() -> int:
    if "-h" in sys.argv or "--help" in sys.argv:
        print(__doc__)
        return 0

    cling_src = find_cling_src()
    if cling_src is None or not (cling_src / ".git").exists():
        print("Error: cling-src directory not found.")
        print("Either:")
        print("  - Pass: --cling-src <path>")
        print("  - Set:  env CLING_SRC_DIR=<path>")
        print("  - Place cling-src in ../3rd_party/ (monorepo layout)")
        print(f"  (tried: {cling_src or 'deps/cling-src, ../3rd_party/cling-src'})")
        return 1

    llvm_src = find_llvm_src()
    if LLVM_PATCHES and (llvm_src is None or not (llvm_src / "clang").is_dir()):
        print("Error: llvm-project directory not found (its patches are required).")
        print("Either:")
        print("  - Pass: --llvm-src <llvm-project or llvm-project/llvm>")
        print("  - Set:  env LLVM_SRC_DIR=<llvm-project/llvm>")
        print("  - Place llvm-project in deps/ or ../3rd_party/")
        print(f"  (tried: {llvm_src or 'deps/llvm-project, ../3rd_party/llvm-project'})")
        return 1

    apply_all = "--all" in sys.argv

    print("Applying cling-src patches...")
    failed = [patch for patch, label in REQUIRED_PATCHES
              if apply_patch(cling_src, PATCHES_DIR / patch, label) in ("conflict", "missing")]

    if apply_all:
        for patch, label in OPTIONAL_PATCHES:
            if apply_patch(cling_src, PATCHES_DIR / patch, label) == "conflict":
                print(f"  (optional patch {patch} skipped)")

    rebuild = []
    if LLVM_PATCHES:
        print(f"Applying llvm-project patches ({llvm_src})...")
        for patch, label, library in LLVM_PATCHES:
            result = apply_patch(llvm_src, LLVM_PATCHES_DIR / patch, label)
            if result in ("conflict", "missing"):
                failed.append(f"llvm/{patch}")
            elif result == "applied":
                rebuild.append(library)

    if failed:
        print(f"\nERROR: required patches did not apply: {', '.join(failed)}")
        print("The sources may have moved; rebase these patches.")
        return 1
    if rebuild:
        libs = ", ".join(sorted(set(rebuild)))
        print(f"\nREBUILD CLING: LLVM patched ({libs} changed). An existing Cling build "
              f"must rebuild it before clinglite links against it: "
              f"`cmake --build <cling-build> --target {' '.join(sorted(set(rebuild)))}`.")
    print("\nDone.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
