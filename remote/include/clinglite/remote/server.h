// server.h — clinglite::remote HTTP server.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// Wraps a clinglite::Session with an HTTP API for remote C++ execution.

#pragma once

#include <clinglite/remote/protocol.h>
#include <functional>
#include <memory>
#include <string>

namespace clinglite { class Session; }

namespace clinglite::remote {

struct ServerOptions {
    int port = DEFAULT_PORT;  ///< 0 = let the OS pick a free port (see Server::port())
    std::string bind_address = DEFAULT_BIND;
    /// How long a request waits for the interpreter while another request is
    /// executing, before it is answered with HTTP 503 "server busy". Negative
    /// = wait without limit. A running snippet cannot be interrupted.
    int busy_timeout_ms = 5000;
};

/// Serves one clinglite::Session over HTTP (see remote/README.md for the
/// protocol).
///
/// Threading: requests are handled on the server's worker threads, one at a
/// time, under one interpreter lock. Host code that uses the same interpreter
/// while the server is running must do so inside runExclusive(), which takes
/// that lock.
///
/// Output: while the server exists it owns the interpreter's output and error
/// callbacks. Output produced by a remote request goes to that request's
/// response; any other output (including inside runExclusive) is forwarded to
/// the callbacks that were installed before the server was created.
/// Destroying the server restores those callbacks.
///
/// Lifetime: the session and its interpreter must outlive the server, and
/// run() must have returned before the server is destroyed.
class Server {
public:
    Server(clinglite::Session* session, const ServerOptions& opts = {});
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    /// Bind the listening socket now, without serving. Optional: run() binds
    /// if this was not called. Lets the caller learn port() (useful with
    /// port 0) before starting run() on another thread. Returns false if the
    /// address/port cannot be bound (see lastError()); true if bound or
    /// already bound.
    bool bind();

    /// Serve until stop() or POST /shutdown. Binds first unless bind()
    /// succeeded already. Returns false at once if binding fails (see
    /// lastError()); true after a clean stop. A server runs once: a second
    /// run() returns false.
    bool run();

    /// Signal shutdown (thread-safe). Never lost: a stop() that comes before
    /// or while run() starts makes run() return promptly. A server that was
    /// bound but never run releases its port when destroyed.
    void stop();
    int port() const;        ///< Bound port once bound; until then, the configured port
    bool isRunning() const;  ///< True while run() is accepting requests
    std::string lastError() const;  ///< Why bind()/run() returned false

    /// Run `fn` while holding the interpreter lock, so it never overlaps a
    /// remote request. Blocks until any running request finishes. Use this
    /// for every host-side use of the interpreter while the server runs.
    /// Output produced inside `fn` goes to the host's own callbacks.
    void runExclusive(const std::function<void()>& fn);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace clinglite::remote
