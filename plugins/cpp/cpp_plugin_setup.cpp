// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// cpp_plugin_setup.cpp — C++ STL extension plugin setup.
//
// Preloads C++ Standard Library headers so users can reference std::string,
// std::vector, std::map, std::optional, std::thread, etc. without explicit
// #include.

#include "cpp_plugin_setup.h"
#include <clinglite/clinglite.h>
#include <iostream>

void cpp_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& /*opts*/) {
    // Undo macro poisoning (harmless no-op if not poisoned)
    clinglite::undoStdMacroPoisoning(interp);

    // windows.h defines min/max macros that break STL (e.g.
    // std::numeric_limits<int>::max()).  Undef them for C++ use.
    interp.execute("#undef min");
    interp.execute("#undef max");

    // On MSVC /MT builds, the C++ STL is statically linked and its symbols
    // are not exported.  Load msvcp140.dll so the JIT can resolve STL
    // functions (ostringstream, basic_streambuf, etc.) at runtime.
#ifdef _MSC_VER
    interp.loadLibrary("msvcp140.dll");
#endif

    // Include C++ STL headers — hits include guards if already in PCH.
    static const char* headers[] = {
        // Strings
        "string",
        "string_view",
        // Containers
        "vector",
        "array",
        "map",
        "unordered_map",
        "set",
        "unordered_set",
        "deque",
        "list",
        // Algorithms & numerics
        "algorithm",
        "numeric",
        // Memory & ownership
        "memory",
        "functional",
        "utility",
        "tuple",
        // Vocabulary types (C++17)
        "optional",
        "variant",
        "any",
        // Type support
        "type_traits",
        "iterator",
        "initializer_list",
        "limits",
        "stdexcept",
        "bitset",
        // I/O
        "iostream",
        "sstream",
        "fstream",
        "iomanip",
        // Time
        "chrono",
        // Threading
        "thread",
        "mutex",
        "condition_variable",
        "atomic",
        // Text
        "regex",
    };

    int loaded = 0;
    for (const char* hdr : headers) {
        if (interp.includeHeader(hdr))
            ++loaded;
    }

    std::cerr << "Plugin cpp: " << loaded << "/"
              << (sizeof(headers)/sizeof(headers[0])) << " headers loaded\n";
}
