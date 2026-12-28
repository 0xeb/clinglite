// server_basic.cpp — minimal clinglite::remote server example.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// Creates a clinglite interpreter and exposes it via HTTP.

#include <clinglite/clinglite.h>
#include <clinglite/remote/server.h>
#include <cstdio>
#include <cstdlib>
#include <string>

// Usage: server_basic [PORT] [BIND_ADDRESS]
//   PORT          1..65535, or 0 for any free port (default 19730)
//   BIND_ADDRESS  default 127.0.0.1 (use 0.0.0.0 to accept other machines;
//                 the server runs any code it receives, with no authentication)
int main(int argc, char** argv) {
    int port = clinglite::remote::DEFAULT_PORT;
    if (argc > 1 && std::string(argv[1]) == "0")
        port = 0;
    else if (argc > 1 && !clinglite::remote::parsePort(argv[1], &port)) {
        fprintf(stderr, "Invalid port '%s' (expected 0..65535)\n", argv[1]);
        return 1;
    }
    std::string bindAddress = argc > 2 ? argv[2] : "127.0.0.1";

    const char* clingDir = getenv("CLING_DIR");
#ifdef CLINGLITE_DEFAULT_CLING_DIR
    if (!clingDir) clingDir = CLINGLITE_DEFAULT_CLING_DIR;
#endif
    if (!clingDir) {
        fprintf(stderr, "Set CLING_DIR to the Cling/LLVM build tree\n");
        return 1;
    }

    // Initialize clinglite
    clinglite::Environment env("clinglite-remote-server");

    clinglite::Options opts;
    opts.args = {"clinglite-remote-server"};
    opts.llvmDir = clingDir;

    clinglite::Interpreter interp(opts);
    if (!interp.isValid()) {
        fprintf(stderr, "Interpreter init failed\n");
        return 1;
    }

    // Load MSVC runtime DLLs for JIT symbol resolution
#ifdef _WIN32
    interp.loadLibrary("vcruntime140.dll");
    interp.loadLibrary("ucrtbase.dll");
    interp.loadLibrary("msvcp140.dll");
#endif

    // Run plugins
    clinglite::PluginSetupOptions pluginOpts;
    clinglite::plugins::setupAll(interp, pluginOpts);

    // Create session + start server
    clinglite::Session session(&interp);
    clinglite::remote::ServerOptions srvOpts;
    srvOpts.port = port;
    srvOpts.bind_address = bindAddress;
    clinglite::remote::Server server(&session, srvOpts);

    if (!server.bind()) {
        fprintf(stderr, "Server failed to start: %s\n", server.lastError().c_str());
        return 1;
    }
    fprintf(stderr, "clinglite remote server listening on http://%s:%d\n",
            bindAddress.c_str(), server.port());
    fprintf(stderr, "Test: curl http://localhost:%d/info\n", server.port());
    if (!server.run()) {  // blocks until POST /shutdown
        fprintf(stderr, "Server failed: %s\n", server.lastError().c_str());
        return 1;
    }

    return 0;
}
