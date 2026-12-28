// server.cpp — clinglite::remote HTTP server implementation.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

#include <clinglite/remote/server.h>
#include <clinglite/clinglite.h>

#include <httplib.h>
#include <json.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <process.h>
#define CLINGLITE_REMOTE_GETPID() _getpid()
#else
#include <unistd.h>
#define CLINGLITE_REMOTE_GETPID() getpid()
#endif

#ifndef CLINGLITE_VERSION_STRING
#define CLINGLITE_VERSION_STRING "unknown"
#endif

using json = nlohmann::json;

namespace clinglite::remote {

namespace {

using RemoteValueKind = clinglite::remote::ValueKind;

const char* platformName() {
#if defined(__linux__)
#  if defined(__aarch64__)
    return "linux-aarch64";
#  elif defined(__x86_64__)
    return "linux-x86_64";
#  else
    return "linux";
#  endif
#elif defined(_WIN32)
#  if defined(_M_ARM64)
    return "windows-arm64";
#  else
    return "windows-x86_64";
#  endif
#elif defined(__APPLE__)
#  if defined(__aarch64__)
    return "macos-arm64";
#  else
    return "macos-x86_64";
#  endif
#else
    return "unknown";
#endif
}

void sendError(httplib::Response& res, int status, const std::string& message) {
    res.status = status;
    res.set_content(json{{"error", message}}.dump(), "application/json");
}

/// Parse the request body as a JSON object. On failure answers 400 and returns false.
bool parseBody(const httplib::Request& req, httplib::Response& res, json& body) {
    body = json::parse(req.body, nullptr, false);
    if (body.is_discarded() || !body.is_object()) {
        sendError(res, 400, "request body must be a JSON object");
        return false;
    }
    return true;
}

/// Read a required string field. On failure answers 400 and returns false.
bool requireString(const json& body, const char* key, httplib::Response& res, std::string& out) {
    auto it = body.find(key);
    if (it == body.end() || !it->is_string()) {
        sendError(res, 400, std::string("missing or non-string '") + key + "' field");
        return false;
    }
    out = it->get<std::string>();
    return true;
}

RemoteValueKind toRemoteKind(clinglite::ValueKind k) {
    switch (k) {
    case clinglite::ValueKind::Void:            return RemoteValueKind::Void;
    case clinglite::ValueKind::Bool:            return RemoteValueKind::Bool;
    case clinglite::ValueKind::Char:            return RemoteValueKind::Char;
    case clinglite::ValueKind::SignedInteger:   return RemoteValueKind::SignedInteger;
    case clinglite::ValueKind::UnsignedInteger: return RemoteValueKind::UnsignedInteger;
    case clinglite::ValueKind::Enum:            return RemoteValueKind::Enum;
    case clinglite::ValueKind::Floating:        return RemoteValueKind::Floating;
    case clinglite::ValueKind::Pointer:         return RemoteValueKind::Pointer;
    case clinglite::ValueKind::Other:           return RemoteValueKind::Other;
    case clinglite::ValueKind::Invalid:         break;
    }
    return RemoteValueKind::Invalid;
}

/// "#line 1 \"name\"" so diagnostics for /exec/file content name the file.
/// Cling's value printer ends its text with a newline; the wire value is the
/// bare rendering ("(int) 42") so clients can lay it out themselves.
std::string withoutTrailingNewlines(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        s.pop_back();
    return s;
}

std::string lineDirective(const std::string& filename) {
    std::string quoted;
    for (char c : filename) {
        if (c == '\\' || c == '"') quoted += '\\';
        if (c == '\n' || c == '\r') continue;
        quoted += c;
    }
    return "#line 1 \"" + quoted + "\"\n";
}

} // namespace

struct Server::Impl {
    clinglite::Session* session;
    ServerOptions opts;
    httplib::Server http;
    std::timed_mutex interpMutex;  // clinglite::Interpreter is not thread-safe
    std::atomic<bool> busy{false};
    std::atomic<int> boundPort{0};
    bool bound = false;
    std::string lastError;

    // run()/stop() handshake. httplib's stop() only acts while the server is
    // listening, so a stop() that lands between bind() and the start of
    // listening would be lost, and a socket that was bound but never served
    // would never be closed (httplib's destructor does not close it).
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> listenStarted{false};
    std::atomic<bool> listenDone{false};

    /// Close a socket that was bound but will never be served: httplib can
    /// only close it from a running listen loop, so run one and stop it.
    void closeUnservedSocket() {
        std::thread t([this] { http.listen_after_bind(); });
        http.wait_until_ready();
        http.stop();
        t.join();
        listenDone = true;
    }

    // Callbacks that were installed before the server; restored by ~Impl.
    clinglite::OutputCallback prevOut, prevErr;

    // Per-request output capture (protected by interpMutex)
    std::atomic<bool> capturing{false};
    std::string capturedOut;
    std::string capturedErr;

    Impl(clinglite::Session* s, const ServerOptions& o)
        : session(s), opts(o) {
        auto* interp = session->interp();
        prevOut = interp->getOutputCallback();
        prevErr = interp->getErrorCallback();
        // Output from a remote request goes to its response; anything else
        // (the host using the interpreter itself) goes where it went before.
        interp->setOutputCallback([this](const std::string& text) {
            if (capturing) capturedOut += text;
            else if (prevOut) prevOut(text);
        });
        interp->setErrorCallback([this](const std::string& text) {
            if (capturing) capturedErr += text;
            else if (prevErr) prevErr(text);
        });

        // Bind exclusively: httplib's defaults (SO_REUSEADDR on Windows,
        // SO_REUSEPORT elsewhere) let a second server bind a port that is
        // already listening, so two servers silently share it.
        http.set_socket_options([](socket_t sock) {
            int opt = 1;
#ifdef _WIN32
            setsockopt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                       reinterpret_cast<const char*>(&opt), sizeof(opt));
#else
            setsockopt(sock, SOL_SOCKET, SO_REUSEADDR,  // TIME_WAIT reuse only
                       reinterpret_cast<const void*>(&opt), sizeof(opt));
#endif
        });

        http.set_exception_handler([](const httplib::Request&, httplib::Response& res,
                                      std::exception_ptr ep) {
            std::string what = "internal server error";
            try {
                if (ep) std::rethrow_exception(ep);
            } catch (const std::exception& e) {
                what = std::string("internal server error: ") + e.what();
            } catch (...) {
            }
            sendError(res, 500, what);
        });

        setupRoutes();
    }

    ~Impl() {
        http.stop();
        if (bound && !listenStarted.exchange(true))
            closeUnservedSocket();
        auto* interp = session->interp();
        interp->setOutputCallback(prevOut);
        interp->setErrorCallback(prevErr);
    }

    /// Holds the interpreter for one request and captures its output.
    struct RequestScope {
        Impl& self;
        std::unique_lock<std::timed_mutex> lock;
        RequestScope(Impl& s) : self(s), lock(s.interpMutex, std::defer_lock) {}
        /// Wait for the interpreter (opts.busy_timeout_ms). False = busy; 503 already sent.
        bool acquire(httplib::Response& res) {
            if (self.opts.busy_timeout_ms < 0)
                lock.lock();
            else if (!lock.try_lock_for(std::chrono::milliseconds(self.opts.busy_timeout_ms))) {
                sendError(res, 503, "server busy: another request is still executing");
                return false;
            }
            self.busy = true;
            self.capturedOut.clear();
            self.capturedErr.clear();
            self.capturing = true;
            return true;
        }
        ~RequestScope() {
            if (lock.owns_lock()) {
                self.capturing = false;
                self.busy = false;
            }
        }
    };

    void setupRoutes() {
        // GET /info — never waits for the interpreter
        http.Get("/info", [this](const httplib::Request&, httplib::Response& res) {
            json j;
            j["protocol"] = PROTOCOL_VERSION;
            j["version"] = CLINGLITE_VERSION_STRING;
            j["cling_version"] = clinglite::Environment::version();
            j["pid"] = CLINGLITE_REMOTE_GETPID();
            j["plugins"] = clinglite::plugins::pluginNames();
            j["platform"] = platformName();
            j["busy"] = busy.load();
            res.set_content(j.dump(), "application/json");
        });

        // POST /exec/snippet  {"code": "...", "expr": false}
        http.Post("/exec/snippet", [this](const httplib::Request& req, httplib::Response& res) {
            json body;
            std::string code;
            if (!parseBody(req, res, body) || !requireString(body, "code", res, code))
                return;
            auto exprIt = body.find("expr");
            if (exprIt != body.end() && !exprIt->is_boolean()) {
                sendError(res, 400, "'expr' must be a boolean");
                return;
            }
            bool exprMode = exprIt != body.end() && exprIt->get<bool>();

            RequestScope scope(*this);
            if (!scope.acquire(res))
                return;

            json j;
            std::string error;
            bool ok;
            clinglite::Value val;
            if (exprMode)
                ok = session->evalExpr(code, val, &error);
            else
                ok = session->evalSnippet(code, &error);

            j["status"] = ok ? "success" : "error";
            j["stdout"] = capturedOut;
            j["stderr"] = capturedErr;
            if (!ok) j["error_message"] = error;
            if (exprMode && ok && val.isValid() && val.hasValue()) {
                j["value"] = {
                    {"has_value", true},
                    {"kind", valueKindName(toRemoteKind(val.kind()))},
                    {"printed_type", val.printedType()},
                    {"as_int", val.asInt()},
                    {"as_uint", val.asUInt()},
                    {"as_double", val.asDouble()},
                    {"as_ptr", reinterpret_cast<uintptr_t>(val.asPtr())},
                    {"to_string", withoutTrailingNewlines(val.toString())}
                };
            }
            res.set_content(j.dump(), "application/json");
        });

        // POST /exec/file  {"filename": "...", "content": "..."}
        // The content is compiled like a snippet; a #line directive makes
        // diagnostics name `filename`. Nothing is written to disk, so the
        // file's own relative #includes are not resolved against it.
        http.Post("/exec/file", [this](const httplib::Request& req, httplib::Response& res) {
            json body;
            std::string filename, content;
            if (!parseBody(req, res, body) || !requireString(body, "filename", res, filename)
                || !requireString(body, "content", res, content))
                return;

            RequestScope scope(*this);
            if (!scope.acquire(res))
                return;

            std::string error;
            bool ok = session->evalSnippet(lineDirective(filename) + content, &error);

            json j;
            j["status"] = ok ? "success" : "error";
            j["stdout"] = capturedOut;
            j["stderr"] = capturedErr;
            if (!ok) j["error_message"] = error;
            res.set_content(j.dump(), "application/json");
        });

        // POST /complete  {"line": "...", "cursor": N}
        http.Post("/complete", [this](const httplib::Request& req, httplib::Response& res) {
            json body;
            std::string line;
            if (!parseBody(req, res, body) || !requireString(body, "line", res, line))
                return;
            auto cursorIt = body.find("cursor");
            if (cursorIt == body.end() || !cursorIt->is_number_unsigned()) {
                sendError(res, 400, "missing or non-numeric 'cursor' field");
                return;
            }
            size_t cursor = cursorIt->get<size_t>();

            RequestScope scope(*this);
            if (!scope.acquire(res))
                return;

            auto cr = session->interp()->codeCompleteWithContext(line, cursor);

            json j;
            j["completions"] = cr.completions;
            j["prefix"] = cr.prefix;
            j["matchStart"] = cr.matchStart;
            j["matchEnd"] = cr.matchEnd;
            res.set_content(j.dump(), "application/json");
        });

        // POST /shutdown
        http.Post("/shutdown", [this](const httplib::Request&, httplib::Response& res) {
            res.set_content("{}", "application/json");
            http.stop();
        });
    }
};

Server::Server(clinglite::Session* session, const ServerOptions& opts)
    : m_impl(std::make_unique<Impl>(session, opts)) {}

Server::~Server() {
    stop();
}

bool Server::bind() {
    auto& I = *m_impl;
    if (I.bound)
        return true;
    I.lastError.clear();
    if (I.opts.port == 0) {
        int p = I.http.bind_to_any_port(I.opts.bind_address);
        if (p <= 0) {
            I.lastError = "cannot bind " + I.opts.bind_address + " to any port";
            return false;
        }
        I.boundPort = p;
    } else {
        if (!I.http.bind_to_port(I.opts.bind_address, I.opts.port)) {
            I.lastError = "cannot bind " + I.opts.bind_address + ":" + std::to_string(I.opts.port)
                        + " (address in use or not available)";
            return false;
        }
        I.boundPort = I.opts.port;
    }
    I.bound = true;
    return true;
}

bool Server::run() {
    auto& I = *m_impl;
    if (!bind())
        return false;
    if (I.listenStarted.exchange(true)) {
        I.lastError = "run() was already called; a server runs once";
        return false;
    }
    // listenStarted is set before stopRequested is read, and stop() sets
    // stopRequested before it reads listenStarted, so one of the two always
    // sees the other: either we skip serving here, or stop() waits for the
    // listen loop to start and then stops it.
    if (I.stopRequested) {
        I.closeUnservedSocket();
        return true;
    }
    bool ok = I.http.listen_after_bind();
    I.listenDone = true;
    return ok;
}

void Server::stop() {
    auto& I = *m_impl;
    I.stopRequested = true;
    if (I.listenStarted) {
        // run() is past its check: wait until httplib is listening (or done)
        // so that http.stop() is not a no-op.
        while (!I.http.is_running() && !I.listenDone)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    I.http.stop();
}

int Server::port() const {
    int p = m_impl->boundPort;
    return p > 0 ? p : m_impl->opts.port;
}

bool Server::isRunning() const {
    return m_impl->http.is_running();
}

std::string Server::lastError() const {
    return m_impl->lastError;
}

void Server::runExclusive(const std::function<void()>& fn) {
    auto& I = *m_impl;
    std::lock_guard<std::timed_mutex> lock(I.interpMutex);
    struct BusyFlag {
        std::atomic<bool>& b;
        explicit BusyFlag(std::atomic<bool>& f) : b(f) { b = true; }
        ~BusyFlag() { b = false; }
    } busy(I.busy);
    fn();
}

} // namespace clinglite::remote
