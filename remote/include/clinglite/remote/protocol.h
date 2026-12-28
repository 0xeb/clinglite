// protocol.h — clinglite::remote shared constants and result types.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// Used by both server and client. No LLVM or 3rdparty dependencies.

#pragma once

#include <cctype>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace clinglite::remote {

constexpr int DEFAULT_PORT = 19730;
constexpr const char* DEFAULT_BIND = "127.0.0.1";  // loopback; other machines need an explicit "0.0.0.0"
constexpr const char* DEFAULT_HOST = "127.0.0.1";

/// Wire protocol version. GET /info reports the server's; the client refuses
/// to connect to a server that speaks a different one. Bump on any change
/// that an older peer would misread.
constexpr int PROTOCOL_VERSION = 1;

struct ExecResult {
    bool success = false;
    std::string stdout_text;
    std::string stderr_text;
    std::string error_message;  ///< on failure: compiler diagnostics or the transport/server error
};

/// Classification of a value's type. Mirrors clinglite::ValueKind (kept
/// separate so the client does not depend on clinglite).
enum class ValueKind {
    Invalid,
    Void,
    Bool,
    Char,             ///< char, signed/unsigned char, wchar_t, char8/16/32_t
    SignedInteger,    ///< short .. long long
    UnsignedInteger,  ///< unsigned short .. unsigned long long
    Enum,
    Floating,
    Pointer,          ///< pointers, member pointers, nullptr_t
    Other             ///< class types, arrays, references, wider integers, ...
};

/// Wire name of a ValueKind ("signed_integer", ...).
inline const char* valueKindName(ValueKind k) {
    switch (k) {
    case ValueKind::Void:            return "void";
    case ValueKind::Bool:            return "bool";
    case ValueKind::Char:            return "char";
    case ValueKind::SignedInteger:   return "signed_integer";
    case ValueKind::UnsignedInteger: return "unsigned_integer";
    case ValueKind::Enum:            return "enum";
    case ValueKind::Floating:        return "floating";
    case ValueKind::Pointer:         return "pointer";
    case ValueKind::Other:           return "other";
    case ValueKind::Invalid:         break;
    }
    return "invalid";
}

/// Inverse of valueKindName(); unknown names give ValueKind::Invalid.
inline ValueKind parseValueKind(const std::string& name) {
    for (ValueKind k : {ValueKind::Void, ValueKind::Bool, ValueKind::Char,
                        ValueKind::SignedInteger, ValueKind::UnsignedInteger,
                        ValueKind::Enum, ValueKind::Floating, ValueKind::Pointer,
                        ValueKind::Other})
        if (name == valueKindName(k))
            return k;
    return ValueKind::Invalid;
}

struct ValueInfo {
    bool has_value = false;
    ValueKind kind = ValueKind::Invalid;
    std::string printed_type;  ///< Cling's type prefix, e.g. "(int)"
    int64_t as_int = 0;
    uint64_t as_uint = 0;
    double as_double = 0.0;
    uintptr_t as_ptr = 0;
    std::string to_string;     ///< Cling's full rendering, e.g. "(int) 42"
};

struct ExprResult : ExecResult {
    ValueInfo value;
};

struct ServerInfo {
    int protocol = 0;           ///< wire protocol version (0 = server predates versioning)
    std::string version;        ///< clinglite version, e.g. "0.0.3"
    std::string cling_version;  ///< Cling version, e.g. "1.3~dev"
    std::string platform;       ///< e.g. "windows-x86_64"
    int pid = 0;
    std::vector<std::string> plugins;
    bool busy = false;  ///< the interpreter is in use right now: a request or Server::runExclusive (/info never waits)
};

struct CompletionResult {
    std::vector<std::string> completions;
    std::string prefix;
    size_t matchStart = 0;
    size_t matchEnd = 0;
};

/// Parse a TCP port: 1-5 decimal digits in the range 1..65535.
/// Never throws; returns false (leaving *port unchanged) on bad input.
inline bool parsePort(const std::string& text, int* port)
{
  if (text.empty() || text.size() > 5)
    return false;
  int value = 0;
  for (char c : text) {
    if (!std::isdigit(static_cast<unsigned char>(c)))
      return false;
    value = value * 10 + (c - '0');
  }
  if (value < 1 || value > 65535)
    return false;
  *port = value;
  return true;
}

/// Parse "host:port" string with remote defaults.
/// Accepts "host:port", "host", ":port" or "port" (all-digit).
/// Unspecified parts get DEFAULT_HOST / DEFAULT_PORT.
/// Never throws. Returns false for an invalid port (non-numeric, out of
/// range, or empty after ':'); *host and *port then keep the defaults.
inline bool parseHostPort(
    const std::string& args,
    std::string* host,
    int* port)
{
  *host = DEFAULT_HOST;
  *port = DEFAULT_PORT;

  size_t start = args.find_first_not_of(" \t");
  if (start == std::string::npos)
    return true;

  std::string trimmed = args.substr(start);
  size_t end = trimmed.find_last_not_of(" \t");
  if (end != std::string::npos)
    trimmed = trimmed.substr(0, end + 1);

  size_t colon = trimmed.rfind(':');
  if (colon == std::string::npos) {
    bool allDigits = !trimmed.empty();
    for (char c : trimmed) {
      if (!std::isdigit(static_cast<unsigned char>(c))) {
        allDigits = false;
        break;
      }
    }
    if (allDigits)
      return parsePort(trimmed, port);
    *host = trimmed;
    return true;
  }

  int parsed = 0;
  if (!parsePort(trimmed.substr(colon + 1), &parsed))
    return false;  // "host:", "host:abc", "host:99999"
  if (colon > 0)
    *host = trimmed.substr(0, colon);
  *port = parsed;
  return true;
}

} // namespace clinglite::remote
