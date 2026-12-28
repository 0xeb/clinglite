// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// cpp_plugin_setup.h — C++ STL extension plugin for clinglite.
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

/// Preload C++ Standard Library headers into the interpreter.
void cpp_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
