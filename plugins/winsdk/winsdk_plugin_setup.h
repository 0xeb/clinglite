// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// winsdk_plugin_setup.h — Windows SDK extension plugin for clinglite.
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

/// Preload Windows SDK headers into the interpreter.
void winsdk_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
