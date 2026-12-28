// inject.cpp — clinglite::remote injectable server entry point.
// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.
//
// Auto-start mode (default):
//   LoadLibrary("clinglite_remote_server.dll")  — auto-starts server on background thread
//   Process exit                                — signals the server to stop
//   That's it. No explicit calls needed.
//
// Windows: once started, the DLL pins itself in the process, so FreeLibrary
// never unloads it (unloading would mean joining the server thread inside
// DllMain, under the loader lock — a deadlock — and tearing down this DLL's
// static CRT). Stop the server with clinglite_remote_stop().
//
// Manual mode (set CLINGLITE_REMOTE_AUTOSTART=0):
//   1. LoadLibrary("clinglite_remote_server.dll")  — loads the DLL, no init
//   2. Call exported clinglite_remote_start()       — spawns server on background thread
//   3. Call clinglite_remote_stop() or clinglite_remote_shutdown() to stop
//
// Exported functions (always available, idempotent):
//   clinglite_remote_start()     — start server (non-blocking). Returns 1 if already running.
//   clinglite_remote_port()      — bound port once listening, else 0 (use with port 0).
//   clinglite_remote_stop()      — stop server + join thread (blocks). Safe to call multiple times.
//   clinglite_remote_shutdown()  — signal stop without join (safe when only the calling
//                                  thread runs, e.g. a call injected by a debugger).
//
// All output goes to a log file (no console assumed):
//   Default: {TMPDIR}/clinglite-remote-{PID}.log
//   Override: CLINGLITE_REMOTE_LOG=/path/to/my.log
//
// NOTE: On Windows with /MT (static CRT), we use Win32 file APIs for logging
// instead of CRT stdio. setvbuf/fprintf on FILE* crash with STATUS_STACK_-
// BUFFER_OVERRUN (0xC0000409) when called from a background thread inside a
// dynamically loaded DLL with static CRT linkage.
//
// Environment variables:
//   CLINGLITE_REMOTE_AUTOSTART — set to "0" to disable auto-start (default: on)
//   CLINGLITE_REMOTE_PORT      — HTTP port 1..65535, or 0 for any free port (default: 19730);
//                                invalid = do not start
//   CLINGLITE_REMOTE_BIND      — Bind address (default: 127.0.0.1; 0.0.0.0 = all interfaces)
//   CLINGLITE_REMOTE_LOG       — Log file path (default: {TMPDIR}/clinglite-remote-{PID}.log)
//   CLING_DIR                  — Cling/LLVM build tree (fallback: compile-time default)

#include <clinglite/clinglite.h>
#include <clinglite/remote/server.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <process.h>
#define CLINGLITE_REMOTE_GETPID() _getpid()
#define CLINGLITE_REMOTE_EXPORT extern "C" __declspec(dllexport)
#else
#include <dlfcn.h>
#include <unistd.h>
#define CLINGLITE_REMOTE_GETPID() getpid()
#define CLINGLITE_REMOTE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

// Process-lifetime objects (the thread, the server, and the worker's environment, interpreter and
// session) are allocated once and never destroyed. Once started, the DLL is pinned and lives
// until the process ends, and running their destructors at process exit is unsafe for two
// reasons. First, static destruction order would destroy the worker's function-local
// interpreter before the global server, and ~Server restores callbacks on that interpreter, which
// is a use-after-free that the debug heap reports. Second, a still-joinable std::thread's
// destructor calls std::terminate, which ends in abort() and LLVM's SIGABRT trap.
static std::thread* g_serverThread = nullptr;
static std::atomic<bool> g_workerRunning{false};  // false once serverWorker has returned
static clinglite::remote::Server* g_server = nullptr;  // the last run's server (worker-owned)
static std::atomic<clinglite::remote::Server*> g_serverPtr{nullptr};  // published for stop()
static std::atomic<int> g_port{0};  // bound port while the server is up, else 0

// ---------------------------------------------------------------------------
// Logging — Win32 HANDLE on Windows, FILE* on POSIX
// ---------------------------------------------------------------------------

#ifdef _WIN32
static HANDLE g_log = INVALID_HANDLE_VALUE;
#else
static FILE* g_log = nullptr;
#endif

/// Read an environment variable from the live process environment. On Windows
/// this DLL has its own static CRT, whose getenv() sees only a snapshot taken
/// when the DLL loaded; a host that sets variables later (then calls
/// clinglite_remote_start) would not be seen.
static bool envVar(const char* name, std::string& out) {
#ifdef _WIN32
    char buf[1024];
    DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    if (n == 0 || n >= sizeof(buf))
        return false;
    out.assign(buf, n);
    return true;
#else
    const char* v = getenv(name);
    if (!v)
        return false;
    out = v;
    return true;
#endif
}

static std::string defaultLogPath() {
    std::string dir;
#ifdef _WIN32
    if (auto* e = getenv("TEMP"))
        dir = e;
    else if (auto* e2 = getenv("TMP"))
        dir = e2;
    else
        dir = ".";
#else
    if (auto* e = getenv("TMPDIR"))
        dir = e;
    else
        dir = "/tmp";
#endif
    char buf[64];
    snprintf(buf, sizeof(buf), "/clinglite-remote-%d.log", CLINGLITE_REMOTE_GETPID());
    return dir + buf;
}

static void openLog() {
    std::string path;
    if (!envVar("CLINGLITE_REMOTE_LOG", path))
        path = defaultLogPath();

#ifdef _WIN32
    if (g_log != INVALID_HANDLE_VALUE)  // re-start: append to the open log
        return;
    g_log = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
#else
    if (g_log)
        return;
    g_log = fopen(path.c_str(), "w");
    if (g_log)
        setvbuf(g_log, nullptr, _IOLBF, 0);
#endif
}

static void logMsg(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;

#ifdef _WIN32
    if (g_log != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(g_log, buf, (DWORD)n, &written, nullptr);
    }
#else
    if (g_log)
        fwrite(buf, 1, n, g_log);
#endif
}

static void closeLog() {
#ifdef _WIN32
    if (g_log != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log);
        g_log = INVALID_HANDLE_VALUE;
    }
#else
    if (g_log) {
        fclose(g_log);
        g_log = nullptr;
    }
#endif
}

// ---------------------------------------------------------------------------
// Server worker (runs on background thread)
// ---------------------------------------------------------------------------

static void serverWorkerImpl();

static void serverWorker() {
    serverWorkerImpl();
    g_serverPtr = nullptr;
    g_port = 0;
    g_workerRunning = false;
}

static void serverWorkerImpl() {
    openLog();
    logMsg("clinglite-remote-server PID %d\n", CLINGLITE_REMOTE_GETPID());

    // Read configuration from environment
    int port = clinglite::remote::DEFAULT_PORT;
    std::string portText;
    if (envVar("CLINGLITE_REMOTE_PORT", portText)) {
        if (portText == "0") {
            port = 0;  // any free port; see clinglite_remote_port()
        } else if (!clinglite::remote::parsePort(portText, &port)) {
            logMsg("Invalid CLINGLITE_REMOTE_PORT '%s' (expected 0..65535); not starting\n",
                   portText.c_str());
            return;
        }
    }

    std::string bindAddr = clinglite::remote::DEFAULT_BIND;
    envVar("CLINGLITE_REMOTE_BIND", bindAddr);

    static std::string clingDirStr;  // backs opts.llvmDir for the static interpreter
    const char* clingDir = nullptr;
    if (envVar("CLING_DIR", clingDirStr))
        clingDir = clingDirStr.c_str();
#ifdef CLINGLITE_DEFAULT_CLING_DIR
    if (!clingDir)
        clingDir = CLINGLITE_DEFAULT_CLING_DIR;
#endif
    if (!clingDir) {
        logMsg("CLING_DIR not set and no compile-time default\n");
        return;
    }

    logMsg("CLING_DIR: %s\n", clingDir);
    logMsg("Initializing interpreter...\n");

    // Process-lifetime objects (see g_serverThread): created once, reused by a restart.
    static clinglite::Environment* env = new clinglite::Environment("clinglite-remote-server");
    (void)env;

    clinglite::Options opts;
    opts.args = {"clinglite-remote-server"};
    opts.llvmDir = clingDir;

    static clinglite::Interpreter* interp = new clinglite::Interpreter(opts);
    if (!interp->isValid()) {
        logMsg("Interpreter init failed\n");
        return;
    }

    logMsg("Interpreter ready\n");

#ifdef _WIN32
    interp->loadLibrary("vcruntime140.dll");
    interp->loadLibrary("ucrtbase.dll");
    interp->loadLibrary("msvcp140.dll");
#endif

    clinglite::PluginSetupOptions pluginOpts;
    clinglite::plugins::setupAll(*interp, pluginOpts);

    auto names = clinglite::plugins::pluginNames();
    logMsg("Plugins (%zu):", names.size());
    for (const auto& n : names)
        logMsg(" %s", n.c_str());
    logMsg("\n");

    static clinglite::Session* session = new clinglite::Session(interp);

    clinglite::remote::ServerOptions srvOpts;
    srvOpts.port = port;
    srvOpts.bind_address = bindAddr;
    g_serverPtr = nullptr;
    delete g_server;  // the previous run's server: its run() has returned
    g_server = new clinglite::remote::Server(session, srvOpts);
    g_serverPtr = g_server;

    if (!g_server->bind()) {
        logMsg("Server failed to start: %s\n", g_server->lastError().c_str());
        return;
    }
    g_port = g_server->port();
    logMsg("Listening on http://%s:%d\n", bindAddr.c_str(), g_server->port());
    if (g_server->run())  // blocks
        logMsg("Server stopped\n");
    else
        logMsg("Server failed: %s\n", g_server->lastError().c_str());
}

// ---------------------------------------------------------------------------
// Exported API
// ---------------------------------------------------------------------------

/// Start the remote server on a background thread.
/// Call after LoadLibrary/dlopen returns. Non-blocking.
/// Returns 0 on success, 1 if already running.
CLINGLITE_REMOTE_EXPORT int clinglite_remote_start() {
    if (g_serverThread != nullptr) {
        if (g_workerRunning)
            return 1;  // already running
        g_serverThread->join();  // previous attempt ended (bad port, bind failure, stop)
        delete g_serverThread;
        g_serverThread = nullptr;
    }
    g_workerRunning = true;
#ifdef _WIN32
    // Pin this DLL for the life of the process (see the header comment).
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&clinglite_remote_start), &self);
#endif
    g_serverThread = new std::thread(serverWorker);
    return 0;
}

/// Bound port of the running server, or 0 if it is not listening (not
/// started yet, failed, or stopped). With CLINGLITE_REMOTE_PORT=0 this is how
/// the host learns the port the OS picked.
CLINGLITE_REMOTE_EXPORT int clinglite_remote_port() {
    return g_port;
}

/// Stop the remote server and join the background thread.
/// Safe to call multiple times.
/// NOTE: This blocks until the server thread exits. Do not call it where only
/// the calling thread runs (e.g. a function call that a debugger injects into
/// a suspended process): join() would deadlock. Use
/// clinglite_remote_shutdown() there.
CLINGLITE_REMOTE_EXPORT void clinglite_remote_stop() {
    if (auto* srv = g_serverPtr.load())
        srv->stop();
    if (g_serverThread != nullptr && g_serverThread->joinable())
        g_serverThread->join();
    logMsg("Unloading\n");
    closeLog();
}

/// Signal the server to stop without waiting for the thread to exit.
/// Non-blocking: safe where only the calling thread runs.
/// The server thread will exit on its own once it processes the stop signal.
CLINGLITE_REMOTE_EXPORT void clinglite_remote_shutdown() {
    if (auto* srv = g_serverPtr.load())
        srv->stop();
    logMsg("Shutdown requested\n");
}

// ---------------------------------------------------------------------------
// Auto-start / auto-stop on DLL load/unload
// ---------------------------------------------------------------------------

#ifdef _WIN32
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        std::string autostart;
        if (!envVar("CLINGLITE_REMOTE_AUTOSTART", autostart) || autostart[0] != '0')
            clinglite_remote_start();
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        // Never join here: we hold the loader lock, and the server thread
        // needs it to exit. FreeLibrary only reaches this point if the server
        // was never started (clinglite_remote_start pins the DLL).
        clinglite_remote_shutdown();
        (void)lpvReserved;
    }
    return TRUE;
}
#else
// Child processes inherit the environment, and Cling itself starts one: on Linux it runs the
// system compiler (popen "c++ -xc++ -E -v /dev/null") to find the include paths. With this
// library still in LD_PRELOAD, that compiler would load it too, start another interpreter, run
// the compiler again, and so on until memory runs out. So remove this library (only this one)
// from LD_PRELOAD / DYLD_INSERT_LIBRARIES before anything can start a child process.
static void removeSelfFromPreload() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(&removeSelfFromPreload), &info) || !info.dli_fname)
        return;
    const std::string self = info.dli_fname;
    const std::string selfName = self.substr(self.find_last_of('/') + 1);
    for (const char* var : {"LD_PRELOAD", "DYLD_INSERT_LIBRARIES"}) {
        const char* value = getenv(var);
        if (!value)
            continue;
        std::string kept, item;
        const std::string list = std::string(value) + ":";
        for (char c : list) {
            if (c != ':' && c != ' ') {  // ld.so accepts both separators
                item += c;
                continue;
            }
            const std::string name = item.substr(item.find_last_of('/') + 1);
            if (!item.empty() && item != self && name != selfName)
                kept += (kept.empty() ? "" : ":") + item;
            item.clear();
        }
        if (kept.empty())
            unsetenv(var);
        else
            setenv(var, kept.c_str(), 1);
    }
}

__attribute__((constructor))
static void clinglite_remote_auto_init() {
    removeSelfFromPreload();
    std::string autostart;
    if (!envVar("CLINGLITE_REMOTE_AUTOSTART", autostart) || autostart[0] != '0')
        clinglite_remote_start();
}

__attribute__((destructor))
static void clinglite_remote_auto_fini() {
    clinglite_remote_stop();
}
#endif
