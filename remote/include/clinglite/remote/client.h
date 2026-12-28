// client.h — clinglite::remote HTTP client.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// Connects to a clinglite remote server and provides typed RPC wrappers.
// No LLVM dependency — links only 3rdparty HTTP + JSON.

#pragma once

#include <clinglite/remote/protocol.h>
#include <memory>
#include <string>

namespace clinglite::remote {

class RemoteInterpreter {
public:
    RemoteInterpreter(const std::string& host = DEFAULT_HOST,
                      int port = DEFAULT_PORT);
    ~RemoteInterpreter();

    RemoteInterpreter(RemoteInterpreter&&) noexcept;
    RemoteInterpreter& operator=(RemoteInterpreter&&) noexcept;
    RemoteInterpreter(const RemoteInterpreter&) = delete;
    RemoteInterpreter& operator=(const RemoteInterpreter&) = delete;

    /// Connect and check the server: GET /info must answer and report
    /// PROTOCOL_VERSION. On failure returns false; lastError() says why
    /// (unreachable, or "server speaks protocol N, this client speaks M").
    bool connect();
    bool isConnected() const;
    void disconnect();

    /// How long to wait for a response (compilation + execution). Default 300 s.
    /// Applies to the next connect(); call before connect().
    void setReadTimeout(int seconds);

    /// On failure, ExecResult/ExprResult::error_message says why: the server's
    /// own error ("server error (HTTP 400): ..."), "server busy ...", a timeout,
    /// or "connection error: ...". lastError() holds the same text for every
    /// call, including complete()/info() whose results have no error field.
    ExecResult       execSnippet(const std::string& code);
    ExprResult       execExpr(const std::string& code);
    ExecResult       execFile(const std::string& filename,
                              const std::string& content);
    CompletionResult complete(const std::string& line, size_t cursor);
    ServerInfo       info();
    void             shutdown();

    std::string lastError() const;  ///< Empty after a successful call

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace clinglite::remote
