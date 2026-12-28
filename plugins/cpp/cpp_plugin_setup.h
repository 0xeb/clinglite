// cpp_plugin_setup.h — C++ STL extension plugin for clinglite.
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

/// Preload C++ Standard Library headers into the interpreter.
void cpp_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
