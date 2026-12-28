#!/usr/bin/env python3
# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.

"""Generate a .def file from a static library using dumpbin.

Usage: gen_exports_def.py <static_lib> <output_def> [<keep_regex>]

Extracts all public symbols from the static library's linker member
table and writes a EXPORTS .def file. This works even when .obj files
are LTCG bitcode (which CMake's __create_def cannot parse).

With <keep_regex>, only symbols whose undecorated qualified name matches it
(re.search) are exported, e.g. "^ida::" for a library whose API lives in
namespace ida. Without it every public symbol is exported, including the
inline STL instantiations the library happened to emit: a JIT that loads the
DLL may then bind its own inline code to the DLL's copies (or drop its own
weak definitions in favour of them), which is fragile across compilers.
"""
import re
import subprocess
import sys
from pathlib import Path

SKIP_PREFIXES = (
    ".", "__real@", "__xmm@", "__imp_", "__NULL_IMPORT",
    "__IMPORT_DESCRIPTOR", "\x7fNULL_THUNK_DATA",
    "_vscprintf", "_vsprintf", "_vsnprintf", "_sprintf", "_snprintf",
    "_wcscmp", "_wmemcmp",
)

UNDNAME_NAME_ONLY = 0x1000  # dbghelp: just the qualified name, no type or arguments


def undecorator():
    """A function decorated -> qualified name (MSVC names), or None off Windows."""
    if sys.platform != "win32":
        return None
    import ctypes
    try:
        dbghelp = ctypes.WinDLL("dbghelp")
    except OSError:
        return None
    fn = dbghelp.UnDecorateSymbolName
    fn.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32]
    fn.restype = ctypes.c_uint32
    buf = ctypes.create_string_buffer(4096)

    def undecorate(sym: str) -> str:
        if not sym.startswith("?"):
            return sym  # C names are already plain
        n = fn(sym.encode(), buf, len(buf), UNDNAME_NAME_ONLY)
        return buf.value[:n].decode(errors="replace") if n else sym

    return undecorate


def main() -> int:
    if len(sys.argv) not in (3, 4):
        print(f"Usage: {sys.argv[0]} <static_lib> <output_def> [<keep_regex>]", file=sys.stderr)
        return 1

    lib_path = Path(sys.argv[1])
    def_path = Path(sys.argv[2])
    keep = re.compile(sys.argv[3]) if len(sys.argv) == 4 and sys.argv[3] else None

    if not lib_path.exists():
        print(f"Error: {lib_path} not found", file=sys.stderr)
        return 1

    # Run dumpbin to list all public symbols from the first linker member
    result = subprocess.run(
        ["dumpbin", "/LINKERMEMBER:1", str(lib_path)],
        capture_output=True, text=True)

    if result.returncode != 0:
        print(f"dumpbin failed: {result.stderr}", file=sys.stderr)
        return 1

    # Parse: lines look like "    00000010  ?func@ns@@..."
    # After the "public symbols" header, each line has hex offset + symbol
    symbols = []
    in_symbols = False
    for line in result.stdout.splitlines():
        stripped = line.strip()
        if "public symbols" in line.lower():
            in_symbols = True
            continue
        if not in_symbols:
            continue
        if not stripped:
            continue
        # Lines: "  count public symbols" or "  hex_offset  symbol_name"
        parts = stripped.split(None, 1)
        if len(parts) == 2 and len(parts[0]) >= 4:
            sym = parts[1]
            if any(sym.startswith(p) for p in SKIP_PREFIXES):
                continue
            symbols.append(sym)

    total = len(set(symbols))
    if keep is not None:
        undecorate = undecorator()
        if undecorate is None:
            print("Error: an export filter needs dbghelp (Windows)", file=sys.stderr)
            return 1
        symbols = [s for s in symbols if keep.search(undecorate(s))]
        if not symbols:
            print(f"Error: the filter {keep.pattern!r} keeps no symbol of {lib_path}",
                  file=sys.stderr)
            return 1

    # Write .def file
    with open(def_path, "w") as f:
        f.write("EXPORTS\n")
        for sym in sorted(set(symbols)):
            f.write(f"    {sym}\n")

    kept = len(set(symbols))
    note = f" (filter {keep.pattern!r}: {kept} of {total})" if keep is not None else ""
    print(f"Generated {def_path}: {kept} symbols{note}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
