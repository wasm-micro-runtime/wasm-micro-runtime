# Standalone test harness for build-scripts/detect_target.cmake
# Run with: cmake -P tests/unit/detect_target_test.cmake
#
# detect_target.cmake sets WAMR_BUILD_TARGET in the directory scope of the
# caller. In `cmake -P` script mode, `include()` runs in the current scope,
# so we drive each case by re-invoking this script with -DCASE=... and
# asserting on the resulting WAMR_BUILD_TARGET.

set (DETECT_MODULE "${CMAKE_CURRENT_LIST_DIR}/../../build-scripts/detect_target.cmake")

if (NOT DEFINED CASE)
    # Driver mode: loop over cases, each in a fresh `cmake -P` subprocess.
    set (_cases
        "override_preserved"
        "arm64"
        "aarch64"
        "armv7"
        "thumbv7"
        "riscv64"
        "riscv32"
        "mips64"
        "xtensa"
        "i686"
        "x86_64"
        "amd64"
        "empty_64"
        "empty_32"
        "host_fallback")
    set (_failed 0)
    foreach (_c IN LISTS _cases)
        execute_process (
            COMMAND "${CMAKE_COMMAND}" -DCASE=${_c} -P "${CMAKE_CURRENT_LIST_FILE}"
            RESULT_VARIABLE _rc
            OUTPUT_VARIABLE _out
            ERROR_VARIABLE _err)
        if (_rc EQUAL 0)
            message (STATUS "PASS [${_c}]")
        else ()
            message (STATUS "FAIL [${_c}]: ${_out}${_err}")
            math (EXPR _failed "${_failed} + 1")
        endif ()
    endforeach ()
    if (_failed GREATER 0)
        message (FATAL_ERROR "${_failed} detect_target case(s) failed.")
    endif ()
    message (STATUS "All detect_target tests passed.")
    return ()
endif ()

# Case mode: configure inputs then include the module and assert.
if (CASE STREQUAL "override_preserved")
    set (WAMR_BUILD_TARGET "RISCV32")
    set (CMAKE_SYSTEM_PROCESSOR "x86_64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "RISCV32")
elseif (CASE STREQUAL "arm64")
    set (CMAKE_SYSTEM_PROCESSOR "arm64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "AARCH64")
elseif (CASE STREQUAL "aarch64")
    set (CMAKE_SYSTEM_PROCESSOR "aarch64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "AARCH64")
elseif (CASE STREQUAL "armv7")
    set (CMAKE_SYSTEM_PROCESSOR "armv7")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "ARMV7")
elseif (CASE STREQUAL "thumbv7")
    set (CMAKE_SYSTEM_PROCESSOR "thumbv7")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "THUMBV7")
elseif (CASE STREQUAL "riscv64")
    set (CMAKE_SYSTEM_PROCESSOR "riscv64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "RISCV64")
elseif (CASE STREQUAL "riscv32")
    set (CMAKE_SYSTEM_PROCESSOR "riscv32")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "RISCV32")
elseif (CASE STREQUAL "mips64")
    set (CMAKE_SYSTEM_PROCESSOR "mips64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "MIPS")
elseif (CASE STREQUAL "xtensa")
    set (CMAKE_SYSTEM_PROCESSOR "xtensa")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "XTENSA")
elseif (CASE STREQUAL "i686")
    set (CMAKE_SYSTEM_PROCESSOR "i686")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "X86_32")
elseif (CASE STREQUAL "x86_64")
    set (CMAKE_SYSTEM_PROCESSOR "x86_64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "X86_64")
elseif (CASE STREQUAL "amd64")
    set (CMAKE_SYSTEM_PROCESSOR "amd64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "AMD_64")
elseif (CASE STREQUAL "empty_64")
    set (CMAKE_SYSTEM_PROCESSOR "")
    set (CMAKE_HOST_SYSTEM_PROCESSOR "")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "X86_64")
elseif (CASE STREQUAL "empty_32")
    set (CMAKE_SYSTEM_PROCESSOR "")
    set (CMAKE_HOST_SYSTEM_PROCESSOR "")
    set (CMAKE_SIZEOF_VOID_P 4)
    set (_expected "X86_32")
elseif (CASE STREQUAL "host_fallback")
    set (CMAKE_SYSTEM_PROCESSOR "")
    set (CMAKE_HOST_SYSTEM_PROCESSOR "aarch64")
    set (CMAKE_SIZEOF_VOID_P 8)
    set (_expected "AARCH64")
endif ()

include ("${DETECT_MODULE}")

if (NOT WAMR_BUILD_TARGET STREQUAL _expected)
    message (FATAL_ERROR "FAIL [${CASE}]: expected '${_expected}', got '${WAMR_BUILD_TARGET}'")
endif ()
message (STATUS "  -> WAMR_BUILD_TARGET=${WAMR_BUILD_TARGET} (expected ${_expected})")