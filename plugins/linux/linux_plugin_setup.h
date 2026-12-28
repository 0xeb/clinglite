// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// linux_plugin_setup.h — Linux/POSIX extension plugin for clinglite.
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

/// Preload POSIX/Linux system headers into the interpreter.
void linux_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
