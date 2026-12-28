// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// winsdk_plugin_setup.cpp — Windows SDK extension plugin setup.
//
// Preloads Windows SDK headers so users can reference Win32 types
// (HANDLE, HMODULE, IMAGE_NT_HEADERS, etc.).

#include "winsdk_plugin_setup.h"
#include <clinglite/clinglite.h>
#include <iostream>

void winsdk_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& /*opts*/) {
    // Undo macro poisoning (harmless no-op if not poisoned)
    clinglite::undoStdMacroPoisoning(interp);

    // Prevent windows.h from defining min/max macros that break the STL
    // (e.g. std::numeric_limits<int>::max()).
    interp.execute("#define NOMINMAX");

    // Include Windows SDK headers — hits include guards if already in PCH.
    // winsock2.h + ws2tcpip.h MUST come before windows.h to prevent
    // the classic winsock.h vs winsock2.h redefinition conflict.
    // windows.h includes winsock.h by default; winsock2.h defines
    // _WINSOCKAPI_ which suppresses that.
    static const char* headers[] = {
        "winsock2.h",
        "ws2tcpip.h",
        "windows.h",
        "shlwapi.h",
        "dbghelp.h",
        "tlhelp32.h",
        "psapi.h",
        "winternl.h",
    };

    int loaded = 0;
    for (const char* hdr : headers) {
        if (interp.includeHeader(hdr))
            ++loaded;
    }

    std::cerr << "Plugin winsdk: " << loaded << "/"
              << (sizeof(headers)/sizeof(headers[0])) << " headers loaded\n";
}
