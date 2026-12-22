# Copyright (C) 2026 Intel Corporation.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(aot-stack-frame-flags MODES aot)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

# The AOT stack frame without dump-call-stack (and without GC, which cannot
# be combined with tiny frames).
set(WAMR_BUILD_AOT_STACK_FRAME 1)

include(../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
)

add_executable(aot_stack_frame_flags_test ${unit_test_sources})
target_link_libraries(aot_stack_frame_flags_test gtest_main)
gtest_discover_tests(aot_stack_frame_flags_test)

wamr_unit_test_compile_wat_to_wasm(
  TARGET aot_stack_frame_flags_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/tiny_frame.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.wasm
)

# Dump-call-stack without GC and without the "values" call stack feature, so
# wamrc selects the tiny frame mode.
wamr_unit_test_compile_wasm_to_aot(
  TARGET aot_stack_frame_flags_test
  INPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.wasm
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.aot
  FLAGS --enable-dump-call-stack --call-stack-features=bounds-checks,ip,func-idx
)
