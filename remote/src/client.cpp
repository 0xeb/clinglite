// client.cpp — clinglite::remote HTTP client implementation.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// No LLVM dependency.

#include <clinglite/remote/client.h>

#define CPPHTTPLIB_NO_EXCEPTIONS
#include <httplib.h>
#include <json.hpp>

using json = nlohmann::json;

namespace clinglite::remote {

namespace {

// Field readers that never throw: a missing or wrongly typed field (an old or
// broken server) yields the default instead of a json::type_error.

std::string str(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

bool boolean(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

int64_t i64(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_number_integer() ? it->get<int64_t>() : 0;
}

uint64_t u64(const json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end()) return 0;
    if (it->is_number_unsigned()) return it->get<uint64_t>();
    if (it->is_number_integer()) return static_cast<uint64_t>(it->get<int64_t>());
    return 0;
}

double dbl(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : 0.0;
}

std::vector<std::string> strings(const json& j, const char* key) {
    std::vector<std::string> out;
    auto it = j.find(key);
    if (it != j.end() && it->is_array())
        for (const auto& e : *it)
            if (e.is_string())
                out.push_back(e.get<std::string>());
    return out;
}

} // namespace

struct RemoteInterpreter::Impl {
    std::string host;
    int port;
    int readTimeoutSec = 300;  // long: compilation can take a while
    std::unique_ptr<httplib::Client> cli;
    bool connected = false;
    std::string lastError;

    Impl(const std::string& h, int p) : host(h), port(p) {}

    /// Turn an HTTP result into a JSON object, or set lastError and return null.
    json handle(const httplib::Result& res) {
        if (!res) {
            if (res.error() == httplib::Error::Read)
                lastError = "no response: timed out after " + std::to_string(readTimeoutSec)
                          + " s or the connection was lost (the request may still be executing on the server)";
            else
                lastError = "connection error: " + httplib::to_string(res.error());
            return json();
        }
        auto j = json::parse(res->body, nullptr, false);
        if (res->status != 200) {
            std::string msg = j.is_object() ? str(j, "error") : std::string();
            if (msg.empty())
                msg = res->body;
            if (res->status == 503)
                lastError = msg;  // "server busy: ..."
            else
                lastError = "server error (HTTP " + std::to_string(res->status) + "): " + msg;
            return json();
        }
        if (!j.is_object()) {
            lastError = "server sent an invalid response";
            return json();
        }
        lastError.clear();
        return j;
    }

    json postJson(const std::string& path, const json& body) {
        if (!cli) { lastError = "not connected"; return json(); }
        return handle(cli->Post(path, body.dump(), "application/json"));
    }

    json getJson(const std::string& path) {
        if (!cli) { lastError = "not connected"; return json(); }
        return handle(cli->Get(path));
    }

    template <class R>
    bool fillExec(const json& j, R& r) {
        if (j.is_null()) {
            r.error_message = lastError;
            return false;
        }
        r.success = str(j, "status") == "success";
        r.stdout_text = str(j, "stdout");
        r.stderr_text = str(j, "stderr");
        r.error_message = str(j, "error_message");
        return true;
    }
};

RemoteInterpreter::RemoteInterpreter(const std::string& host, int port)
    : m_impl(std::make_unique<Impl>(host, port)) {}

RemoteInterpreter::~RemoteInterpreter() = default;
RemoteInterpreter::RemoteInterpreter(RemoteInterpreter&&) noexcept = default;
RemoteInterpreter& RemoteInterpreter::operator=(RemoteInterpreter&&) noexcept = default;

void RemoteInterpreter::setReadTimeout(int seconds) {
    m_impl->readTimeoutSec = seconds > 0 ? seconds : 1;
    if (m_impl->cli)
        m_impl->cli->set_read_timeout(m_impl->readTimeoutSec);
}

bool RemoteInterpreter::connect() {
    m_impl->cli = std::make_unique<httplib::Client>(m_impl->host, m_impl->port);
    m_impl->cli->set_connection_timeout(5);
    m_impl->cli->set_read_timeout(m_impl->readTimeoutSec);

    // Test the connection and the protocol version with /info
    m_impl->connected = false;
    auto j = m_impl->getJson("/info");
    if (j.is_null())
        return false;
    int protocol = static_cast<int>(i64(j, "protocol"));
    if (protocol != PROTOCOL_VERSION) {
        m_impl->lastError = "server speaks protocol " + std::to_string(protocol)
                          + ", this client speaks " + std::to_string(PROTOCOL_VERSION);
        return false;
    }
    m_impl->connected = true;
    return true;
}

bool RemoteInterpreter::isConnected() const {
    return m_impl->connected;
}

void RemoteInterpreter::disconnect() {
    m_impl->cli.reset();
    m_impl->connected = false;
}

std::string RemoteInterpreter::lastError() const {
    return m_impl->lastError;
}

ExecResult RemoteInterpreter::execSnippet(const std::string& code) {
    ExecResult r;
    m_impl->fillExec(m_impl->postJson("/exec/snippet", {{"code", code}}), r);
    return r;
}

ExprResult RemoteInterpreter::execExpr(const std::string& code) {
    ExprResult r;
    auto j = m_impl->postJson("/exec/snippet", {{"code", code}, {"expr", true}});
    if (!m_impl->fillExec(j, r))
        return r;
    auto it = j.find("value");
    if (it != j.end() && it->is_object()) {
        const auto& v = *it;
        r.value.has_value = boolean(v, "has_value");
        r.value.kind = parseValueKind(str(v, "kind"));
        r.value.printed_type = str(v, "printed_type");
        r.value.as_int = i64(v, "as_int");
        r.value.as_uint = u64(v, "as_uint");
        r.value.as_double = dbl(v, "as_double");
        r.value.as_ptr = static_cast<uintptr_t>(u64(v, "as_ptr"));
        r.value.to_string = str(v, "to_string");
    }
    return r;
}

ExecResult RemoteInterpreter::execFile(const std::string& filename,
                                        const std::string& content) {
    ExecResult r;
    m_impl->fillExec(m_impl->postJson("/exec/file", {{"filename", filename}, {"content", content}}), r);
    return r;
}

CompletionResult RemoteInterpreter::complete(const std::string& line, size_t cursor) {
    CompletionResult r;
    auto j = m_impl->postJson("/complete", {{"line", line}, {"cursor", cursor}});
    if (j.is_null())
        return r;
    r.completions = strings(j, "completions");
    r.prefix = str(j, "prefix");
    r.matchStart = static_cast<size_t>(u64(j, "matchStart"));
    r.matchEnd = static_cast<size_t>(u64(j, "matchEnd"));
    return r;
}

ServerInfo RemoteInterpreter::info() {
    ServerInfo si;
    auto j = m_impl->getJson("/info");
    if (j.is_null())
        return si;
    si.protocol = static_cast<int>(i64(j, "protocol"));
    si.version = str(j, "version");
    si.cling_version = str(j, "cling_version");
    si.platform = str(j, "platform");
    si.pid = static_cast<int>(i64(j, "pid"));
    si.busy = boolean(j, "busy");
    si.plugins = strings(j, "plugins");
    return si;
}

void RemoteInterpreter::shutdown() {
    m_impl->postJson("/shutdown", json::object());
    m_impl->connected = false;
}

} // namespace clinglite::remote
