#
# Copyright (C) 2023 Intel Corporation.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#

# Centralized auto-detection of `WAMR_BUILD_TARGET` based on the CPU
# architecture. This module is meant to be `include()`-ed from the various
# platform / sample CMake entry points that previously each carried their own
# (slightly divergent) copy of the detection logic.
#
# Behaviour:
#   1. Only runs when `WAMR_BUILD_TARGET` is not already defined, so an
#      explicit `-DWAMR_BUILD_TARGET=...` override is always preserved.
#   2. Inspects `CMAKE_SYSTEM_PROCESSOR` and, when that is empty (e.g. some
#      native builds), falls back to `CMAKE_HOST_SYSTEM_PROCESSOR`.
#   3. Recognizes every target currently referenced across the project and
#      normalizes the processor name via `string(TOUPPER ...)`.
#   4. Falls back to `CMAKE_SIZEOF_VOID_P` (64-bit -> X86_64, 32-bit ->
#      X86_32) when the processor name is not recognized.
#   5. Emits a fatal error on genuinely unknown architectures.
#   6. Leaves per-target extras (such as `WAMR_BUILD_SIMD`) to the caller,
#      which can inspect the resulting `WAMR_BUILD_TARGET` after the include.

if (NOT DEFINED WAMR_BUILD_TARGET)
    set (_WAMR_DETECT_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
    if (_WAMR_DETECT_PROCESSOR STREQUAL "")
        set (_WAMR_DETECT_PROCESSOR "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif ()
    string (TOUPPER "${_WAMR_DETECT_PROCESSOR}" _WAMR_DETECT_PROCESSOR)

    if (_WAMR_DETECT_PROCESSOR MATCHES "^(ARM64|AARCH64)")
        set (WAMR_BUILD_TARGET "AARCH64")
    elseif (_WAMR_DETECT_PROCESSOR MATCHES "^(ARM|THUMB)")
        # Preserve ARM/THUMB sub-architectures (e.g. ARMV7, THUMBV7) as-is,
        # consistent with the historical `ARM.*` / `THUMB.*` handling.
        set (WAMR_BUILD_TARGET "${_WAMR_DETECT_PROCESSOR}")
    elseif (_WAMR_DETECT_PROCESSOR STREQUAL "RISCV64")
        set (WAMR_BUILD_TARGET "RISCV64")
    elseif (_WAMR_DETECT_PROCESSOR STREQUAL "RISCV32")
        set (WAMR_BUILD_TARGET "RISCV32")
    elseif (_WAMR_DETECT_PROCESSOR MATCHES "^MIPS")
        set (WAMR_BUILD_TARGET "MIPS")
    elseif (_WAMR_DETECT_PROCESSOR MATCHES "^XTENSA")
        set (WAMR_BUILD_TARGET "XTENSA")
    elseif (_WAMR_DETECT_PROCESSOR STREQUAL "X86_64")
        set (WAMR_BUILD_TARGET "X86_64")
    elseif (_WAMR_DETECT_PROCESSOR STREQUAL "AMD64")
        set (WAMR_BUILD_TARGET "AMD_64")
    elseif (_WAMR_DETECT_PROCESSOR MATCHES "^(I686|I386|X86$)")
        set (WAMR_BUILD_TARGET "X86_32")
    elseif (CMAKE_SIZEOF_VOID_P EQUAL 8)
        # Build as X86_64 by default in 64-bit platform
        set (WAMR_BUILD_TARGET "X86_64")
    elseif (CMAKE_SIZEOF_VOID_P EQUAL 4)
        # Build as X86_32 by default in 32-bit platform
        set (WAMR_BUILD_TARGET "X86_32")
    else ()
        message (FATAL_ERROR "Unsupported build target platform!")
    endif ()

    unset (_WAMR_DETECT_PROCESSOR)
endif ()

message (STATUS "WAMR_BUILD_TARGET: ${WAMR_BUILD_TARGET}")