// crt_plugin_setup.h — C runtime extension plugin for clinglite.
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

/// Preload C runtime headers (C++ wrappers) into the interpreter.
void crt_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
