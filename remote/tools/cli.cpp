// cli.cpp — clinglite::remote interactive CLI client.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
// Connects to a clinglite remote server and provides a REPL interface.

#include <clinglite/remote/client.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <io.h>
#define CLI_ISATTY(fd) _isatty(fd)
#define CLI_FILENO(f) _fileno(f)
#else
#include <unistd.h>
#define CLI_ISATTY(fd) isatty(fd)
#define CLI_FILENO(f) fileno(f)
#endif

using clinglite::remote::RemoteInterpreter;

static void usage(const char* argv0) {
    fprintf(stderr,
        "Usage: %s [HOST:PORT] [--host HOST] [--port PORT] [--timeout SEC] [--exec FILE]\n"
        "\n"
        "Options:\n"
        "  HOST:PORT      Server address (also HOST, :PORT or PORT)\n"
        "  --host HOST    Server hostname (default: %s)\n"
        "  --port PORT    Server port 1..65535 (default: %d)\n"
        "  --timeout SEC  Seconds to wait for each response (default: 300)\n"
        "  --exec FILE    Run FILE on the server, then exit (exit code 1 on failure)\n"
        "\n"
        "Interactive commands: .help  .info  .complete TEXT  .shutdown  .q\n",
        argv0, clinglite::remote::DEFAULT_HOST, clinglite::remote::DEFAULT_PORT);
}

static void help() {
    printf(
        "Enter C++ statements or expressions; they run on the server and its\n"
        "state persists between lines. An expression without a trailing ';'\n"
        "prints its value. printf/std::cout output stays in the server process.\n"
        "A line with unbalanced ( [ { or ending in \\ continues on the next line.\n"
        "\n"
        "  .help            this text\n"
        "  .info            server version, platform, pid, plugins\n"
        "  .complete TEXT   code completions for TEXT\n"
        "  .shutdown        stop the server and quit\n"
        "  .q, .quit        quit (the server keeps running)\n");
}

static bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

/// Net count of open ( [ { in `code`, ignoring string/char literals and
/// comments. `inBlockComment` carries a /* ... */ across lines.
static int bracketDepth(const std::string& code, bool& inBlockComment) {
    int depth = 0;
    for (size_t i = 0; i < code.size(); ++i) {
        char c = code[i];
        char next = i + 1 < code.size() ? code[i + 1] : '\0';
        if (inBlockComment) {
            if (c == '*' && next == '/') { inBlockComment = false; ++i; }
            continue;
        }
        if (c == '/' && next == '/') {  // line comment: skip to end of line
            while (i < code.size() && code[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && next == '*') { inBlockComment = true; ++i; continue; }
        if (c == '"' || c == '\'') {
            char quote = c;
            for (++i; i < code.size() && code[i] != quote; ++i)
                if (code[i] == '\\') ++i;
            continue;
        }
        if (c == '(' || c == '[' || c == '{') ++depth;
        else if (c == ')' || c == ']' || c == '}') --depth;
    }
    return depth;
}

/// True if `code` needs more input before it can be sent.
static bool needsMore(const std::string& code) {
    bool inBlockComment = false;
    if (bracketDepth(code, inBlockComment) > 0 || inBlockComment)
        return true;
    size_t end = code.find_last_not_of(" \t\r\n");
    return end != std::string::npos && code[end] == '\\';
}

static void printOutput(const clinglite::remote::ExecResult& r) {
    if (!r.stdout_text.empty()) {
        printf("%s", r.stdout_text.c_str());
        fflush(stdout);
    }
    if (!r.stderr_text.empty())
        fprintf(stderr, "%s", r.stderr_text.c_str());
}

static void printInfo(RemoteInterpreter& remote) {
    auto si = remote.info();
    if (si.pid == 0) {
        fprintf(stderr, "Error: %s\n", remote.lastError().c_str());
        return;
    }
    printf("clinglite %s | cling %s | %s | PID %d | protocol %d",
           si.version.c_str(), si.cling_version.c_str(), si.platform.c_str(),
           si.pid, si.protocol);
    if (!si.plugins.empty()) {
        printf(" | plugins:");
        for (const auto& p : si.plugins)
            printf(" %s", p.c_str());
    }
    printf("\n");
}

static void complete(RemoteInterpreter& remote, const std::string& text) {
    auto cr = remote.complete(text, text.size());
    if (cr.completions.empty() && !remote.lastError().empty()) {
        fprintf(stderr, "Error: %s\n", remote.lastError().c_str());
        return;
    }
    for (const auto& c : cr.completions)
        printf("%s\n", c.c_str());
}

int main(int argc, char** argv) {
    std::string host = clinglite::remote::DEFAULT_HOST;
    int port = clinglite::remote::DEFAULT_PORT;
    int timeoutSec = 0;
    std::string execFile;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--host" && i + 1 < argc) {
            host = argv[++i];
        } else if (a == "--port" && i + 1 < argc) {
            if (!clinglite::remote::parsePort(argv[++i], &port)) {
                fprintf(stderr, "Invalid port '%s' (expected 1..65535)\n", argv[i]);
                return 1;
            }
        } else if (a == "--timeout" && i + 1 < argc) {
            timeoutSec = atoi(argv[++i]);
            if (timeoutSec <= 0) {
                fprintf(stderr, "Invalid timeout '%s' (expected seconds > 0)\n", argv[i]);
                return 1;
            }
        } else if (a == "--exec" && i + 1 < argc) {
            execFile = argv[++i];
        } else if (a == "--help" || a == "-h") {
            usage(argv[0]);
            return 0;
        } else if (!a.empty() && a[0] != '-') {
            if (!clinglite::remote::parseHostPort(a, &host, &port)) {
                fprintf(stderr, "Invalid address '%s' (expected HOST:PORT)\n", a.c_str());
                return 1;
            }
        } else {
            fprintf(stderr, "Unknown option: %s\n", a.c_str());
            usage(argv[0]);
            return 1;
        }
    }

    RemoteInterpreter remote(host, port);
    if (timeoutSec > 0)
        remote.setReadTimeout(timeoutSec);

    if (!remote.connect()) {
        fprintf(stderr, "Failed to connect to %s:%d: %s\n", host.c_str(), port,
                remote.lastError().c_str());
        return 1;
    }

    auto si = remote.info();
    fprintf(stderr, "Connected to %s:%d (clinglite %s, %s, PID %d)\n", host.c_str(), port,
            si.version.c_str(), si.platform.c_str(), si.pid);

    // --exec mode: send file and exit
    if (!execFile.empty()) {
        std::string content;
        if (!readFile(execFile, content)) {
            fprintf(stderr, "Failed to read %s\n", execFile.c_str());
            return 1;
        }
        auto r = remote.execFile(execFile, content);
        printOutput(r);
        if (!r.success) {
            fprintf(stderr, "Error: %s\n", r.error_message.c_str());
            return 1;
        }
        return 0;
    }

    // Interactive REPL (prompts only when stdin is a terminal)
    const bool interactive = CLI_ISATTY(CLI_FILENO(stdin)) != 0;
    char prompt[64], cont[64];
    snprintf(prompt, sizeof(prompt), "[remote:%d]$ ", si.pid);
    snprintf(cont, sizeof(cont), "[remote:%d]... ", si.pid);

    std::string pending;
    std::string line;
    while (true) {
        if (interactive) {
            printf("%s", pending.empty() ? prompt : cont);
            fflush(stdout);
        }
        if (!std::getline(std::cin, line))
            break;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        if (pending.empty()) {
            if (line.empty())
                continue;
            // Dot commands (only at the start of a statement)
            if (line == ".q" || line == ".quit")
                break;
            if (line == ".help") { help(); continue; }
            if (line == ".info") { printInfo(remote); continue; }
            if (line == ".complete" || line.rfind(".complete ", 0) == 0) {
                complete(remote, line.size() > 10 ? line.substr(10) : std::string());
                continue;
            }
            if (line == ".shutdown") {
                remote.shutdown();
                printf("Server shutdown requested.\n");
                break;
            }
            if (line[0] == '.') {
                fprintf(stderr, "Unknown command %s (try .help)\n", line.c_str());
                continue;
            }
        }

        pending += line;
        pending += '\n';
        if (needsMore(pending))
            continue;

        // Sent as a snippet, so Cling applies its REPL rules: an expression
        // without a trailing ';' prints its value (returned in stdout_text),
        // one with ';' prints nothing.
        auto r = remote.execSnippet(pending);
        pending.clear();
        printOutput(r);
        if (!r.success)
            fprintf(stderr, "Error: %s\n", r.error_message.c_str());
        fflush(stdout);
    }

    if (!pending.empty())
        fprintf(stderr, "Error: incomplete input at end of file\n");
    return 0;
}
