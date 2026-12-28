// Copyright (c) 2026 Elias Bachaalany
// SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
//
// This file is licensed under the Human-Origin Source License v1.0.
// See LICENSE.

// template_plugin_setup.h — rename to <plugin_name>_plugin_setup.h
#pragma once

namespace clinglite { class Interpreter; struct PluginSetupOptions; }

void template_plugin_setup(clinglite::Interpreter& interp, clinglite::PluginSetupOptions& opts);
