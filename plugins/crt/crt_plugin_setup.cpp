// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// crt_plugin_setup.cpp — C runtime extension plugin setup.
//
// Preloads C standard library headers (C++ wrappers) so users can reference
// printf, memcpy, malloc, uint64_t, etc. without explicit #include.

#include "crt_plugin_setup.h"
#include <clinglite/clinglite.h>
#include <iostream>

void crt_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& /*opts*/) {
    // Undo macro poisoning (harmless no-op if not poisoned)
    clinglite::undoStdMacroPoisoning(interp);

    // Include C runtime headers (C++ wrappers) — hits include guards if already in PCH.
    static const char* headers[] = {
        "cstdio",
        "cstdlib",
        "cstring",
        "cmath",
        "cerrno",
        "cassert",
        "cstdint",
        "climits",
        "cfloat",
        "cstddef",
        "ctime",
        "cctype",
        "cstdarg",
        "cinttypes",
    };

    int loaded = 0;
    for (const char* hdr : headers) {
        if (interp.includeHeader(hdr))
            ++loaded;
    }

    std::cerr << "Plugin crt: " << loaded << "/"
              << (sizeof(headers)/sizeof(headers[0])) << " headers loaded\n";
}
