# Copyright (c) 2026 Elias Bachaalany
# SPDX-License-Identifier: LicenseRef-Human-Origin-Source-1.0
#
# This file is licensed under the Human-Origin Source License v1.0.
# See LICENSE.

"""clinglite -- Python bindings for the clinglite C++ interpreter library."""

from clinglite._core import (
    # Enums
    ExecResult,
    EntrypointArgStyle,
    # Classes
    Environment,
    Value,
    Options,
    CompletionResult,
    Interpreter,
    Session,
    ScriptRunner,
    EntrypointCandidate,
    FileExecOptions,
    ScriptRunnerStatus,
    # Free functions
    standard_main_candidates,
    cpp_string_literal,
    escape_path,
)

__all__ = [
    "ExecResult",
    "EntrypointArgStyle",
    "Environment",
    "Value",
    "Options",
    "CompletionResult",
    "Interpreter",
    "Session",
    "ScriptRunner",
    "EntrypointCandidate",
    "FileExecOptions",
    "ScriptRunnerStatus",
    "standard_main_candidates",
    "cpp_string_literal",
    "escape_path",
]
