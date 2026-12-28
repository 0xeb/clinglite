# clinglite remote

Run C++ in a clinglite interpreter that lives in **another process** (or on
another machine), over plain HTTP + JSON.

The module is generic: it depends only on clinglite, and the client side does
not even depend on that. Anything that embeds clinglite can expose its
interpreter, and anything that can send HTTP can drive it.

| Target | Kind | Links | Use |
|---|---|---|---|
| `clinglite_remote_server_lib` | static | clinglite (+ Cling/LLVM) | `remote::Server`: serve a `clinglite::Session` you own |
| `clinglite_remote_server` | shared | the above | Injectable "server in a box": creates its own interpreter and serves it on load |
| `clinglite_remote_client` | static | httplib + json + sockets only | `remote::RemoteInterpreter`: talk to any server, **no LLVM** |
| `clinglite_remote_cli` | executable | the client | Interactive terminal client |

Enabled with `-DCLINGLITE_BUILD_REMOTE=ON` (the default).

## Server

```cpp
#include <clinglite/clinglite.h>
#include <clinglite/remote/server.h>

clinglite::Environment env("myhost");
clinglite::Options o; o.args = {"myhost"};
clinglite::Interpreter interp(o);
clinglite::Session session(&interp);

clinglite::remote::ServerOptions so;
so.port = 19730;                 // 0 = let the OS pick; read it back with port()
so.bind_address = "127.0.0.1";   // the default; "0.0.0.0" accepts other machines (see Security)
clinglite::remote::Server srv(&session, so);

if (!srv.bind()) { /* srv.lastError() */ }   // optional: bind now, learn srv.port()
srv.run();                                    // serve until stop() or POST /shutdown
```

What the server guarantees:

- **One request at a time.** The interpreter is not thread-safe, so every
  request takes one lock. A request that cannot get it within
  `busy_timeout_ms` (default 5 s) is answered `503 server busy`.
  `GET /info` never waits.
- **The host keeps working.** While the server exists it owns the interpreter's
  output/error callbacks: output produced by a request goes into that request's
  response; any other output goes to the callbacks the host installed before.
  Destroying the server restores them.
- **Host code that touches the interpreter while the server runs** must go
  through `srv.runExclusive([&]{ ... })`, which takes the same lock.
- **Crashes are contained.** Requests run with crash recovery; a segfault fails
  that request and the interpreter keeps its state.
- **Bind failures are reported.** `bind()`/`run()` return false with
  `lastError()` when the address is in use or unavailable. Ports are bound
  exclusively, so two servers never share a port.
- **Stopping is reliable.** `stop()` is never lost, even when it comes before
  or while `run()` starts. A server runs once. A server that was bound but
  never run releases its port when destroyed.

The session and interpreter must outlive the server, and `run()` must have
returned before the server is destroyed.

## Client

```cpp
#include <clinglite/remote/client.h>

clinglite::remote::RemoteInterpreter r("127.0.0.1", 19730);
if (!r.connect()) { puts(r.lastError().c_str()); return 1; }  // also checks the protocol version

r.execSnippet("#include <cstdio>\nint counter = 41;");
auto v = r.execExpr("counter + 1");
// v.success, v.value.as_int == 42, v.value.kind == ValueKind::SignedInteger,
// v.value.printed_type == "(int)", v.value.to_string == "(int) 42"
auto f = r.execFile("script.cpp", contents);   // diagnostics name "script.cpp"
auto c = r.complete("cou", 3);                 // completions + replace range
auto i = r.info();                             // versions, platform, pid, plugins, busy
```

Every call reports failure in its result (`error_message`) and in
`lastError()`, with the server's own reason:

| Situation | Message |
|---|---|
| Compile/run error | the compiler diagnostics (in `error_message`; `stderr` stays empty) |
| Bad request | `server error (HTTP 400): ...` |
| Server busy | `server busy: another request is still executing` |
| Read timeout (`setReadTimeout`, default 300 s) | `no response: timed out after N s ...` (the request may still be running) |
| Nothing listening | `connection error: ...` |
| Protocol mismatch at `connect()` | `server speaks protocol N, this client speaks M` |

The client keeps no state; all state lives in the server's interpreter.

## Injectable server

`clinglite_remote_server.dll` / `.so` serves its own interpreter as soon as it
is loaded into a process (`LoadLibrary`, `CreateRemoteThread`, a debugger's
call into the target, `LD_PRELOAD`, ...).

| Environment variable | Meaning |
|---|---|
| `CLINGLITE_REMOTE_AUTOSTART` | `0` = do not start on load; call `clinglite_remote_start()` |
| `CLINGLITE_REMOTE_PORT` | `1`..`65535`, or `0` for any free port (default 19730); invalid = do not start |
| `CLINGLITE_REMOTE_BIND` | bind address (default `127.0.0.1`; `0.0.0.0` = all interfaces) |
| `CLINGLITE_REMOTE_LOG` | log file (default `{TEMP}/clinglite-remote-{pid}.log`) |
| `CLING_DIR` | Cling/LLVM build tree (default: the one clinglite was built against) |

Variables are read from the live process environment when the server starts.

| Export | Behaviour |
|---|---|
| `int clinglite_remote_start()` | start on a background thread; 0 = started, 1 = already running |
| `int clinglite_remote_port()` | bound port once listening, else 0 |
| `void clinglite_remote_stop()` | stop and join the server thread (blocks) |
| `void clinglite_remote_shutdown()` | signal stop without joining; safe when only the calling thread runs (e.g. a debugger-injected call) |

On Windows the started DLL pins itself in the process: `FreeLibrary` never
unloads it, because joining the server thread under the loader lock would
deadlock.

## Command-line client

```text
clinglite_remote_cli [HOST:PORT] [--host HOST] [--port PORT] [--timeout SEC] [--exec FILE]

[remote:1234]$ int x = 6;
[remote:1234]$ x * 7
(int) 42
[remote:1234]$ x * 7;
[remote:1234]$ int twice(int v) {
[remote:1234]...   return 2 * v;
[remote:1234]... }
[remote:1234]$ .complete twi
twice
```

Input follows Cling's REPL rules: an expression without a trailing `;` prints
its value, one with `;` prints nothing. Lines with unbalanced `{ ( [` (outside
strings and comments) or ending in `\` continue onto the next line. Commands:
`.help`, `.info`, `.complete TEXT`, `.shutdown`, `.q`. Prompts are shown only
when stdin is a terminal, so the CLI can be scripted with a pipe. `--exec FILE`
runs a file and exits with 0 on success, 1 on failure.

## Protocol (version 1)

All bodies are JSON objects. Errors are `{"error": "..."}` with status 400
(bad request), 500 (internal) or 503 (busy).

| Endpoint | Request | Response |
|---|---|---|
| `GET /info` | – | `protocol`, `version` (clinglite), `cling_version`, `platform`, `pid`, `plugins[]`, `busy` |
| `POST /exec/snippet` | `{"code": str, "expr": bool?}` | `status` (`"success"`/`"error"`), `stdout`, `stderr`, `error_message`?, `value`? |
| `POST /exec/file` | `{"filename": str, "content": str}` | same as a snippet, without `value` |
| `POST /complete` | `{"line": str, "cursor": uint}` | `completions[]`, `prefix`, `matchStart`, `matchEnd` |
| `POST /shutdown` | – | `{}`; the server stops |

`value` (only with `"expr": true`, when the expression has a value):
`has_value`, `kind` (`void`, `bool`, `char`, `signed_integer`,
`unsigned_integer`, `enum`, `floating`, `pointer`, `other`), `printed_type`
(e.g. `"(int)"`), `as_int`, `as_uint`, `as_double`, `as_ptr`, `to_string`.

`/exec/file` content is compiled like a snippet under a `#line 1 "filename"`
directive; nothing is written to disk, so the file's relative `#include`s are
not resolved against it.

Example with curl:

```bash
curl -s localhost:19730/info
curl -s -X POST localhost:19730/exec/snippet -d '{"code":"6*7","expr":true}'
```

## Security

The server executes any code it receives, with the host process's rights.
There is **no authentication**. The default bind address is `127.0.0.1`, so
only the same machine can connect. Binding `0.0.0.0` (or another interface)
lets every machine that can reach the port run code in the host process: do
it only on a network you trust, and never expose the port to an untrusted one.

## Limits

- What comes back is the interpreter's own output: value printing (in
  `stdout`) and diagnostics (in `error_message`). `printf`/`std::cout` in
  remote code write to the **server process's** stdout, not to the client.
- No cancellation: a snippet that never returns keeps the interpreter busy
  (other requests get 503) until the process ends.
- Output is returned when the request finishes; it is not streamed.
- One interpreter per server; requests are serialized.
