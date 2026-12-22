# Copyright (C) 2026 Intel Corporation.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(aot-tiny-frame MODES aot)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

set(WAMR_BUILD_DUMP_CALL_STACK 1)

include(../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
)

add_executable(aot_tiny_frame_test ${unit_test_sources})
target_link_libraries(aot_tiny_frame_test gtest_main)
gtest_discover_tests(aot_tiny_frame_test)

wamr_unit_test_compile_wat_to_wasm(
  TARGET aot_tiny_frame_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/tiny_frame.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.wasm
)

# Without GC and without the "values" call stack feature, wamrc selects the
# tiny frame mode.  tiny_frame.aot checks the wasm stack bounds in the function
# prologue.  tiny_frame_trap_ip.aot has no prologue check, so the trap in the
# function body commits its IP to the frame.
wamr_unit_test_compile_wasm_to_aot(
  TARGET aot_tiny_frame_test
  INPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.wasm
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.aot
  FLAGS --enable-dump-call-stack --call-stack-features=bounds-checks,ip,func-idx
)

wamr_unit_test_compile_wasm_to_aot(
  TARGET aot_tiny_frame_test
  INPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame.wasm
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/tiny_frame_trap_ip.aot
  FLAGS --enable-dump-call-stack --call-stack-features=ip,trap-ip,func-idx
)
