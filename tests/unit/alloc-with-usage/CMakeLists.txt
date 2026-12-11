# Copyright (C) 2026 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(alloc-with-usage
  MODES classic-interp fast-interp aot)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

# wamrc compiles for the host target by default, so the AOT variant is limited
# to the targets the other AOT unit suites cover, plus X86_32 which the CI
# unit-test matrix builds.
if(WAMR_BUILD_AOT EQUAL 1
   AND NOT (WAMR_BUILD_TARGET STREQUAL "X86_64"
            OR WAMR_BUILD_TARGET STREQUAL "X86_32"
            OR WAMR_BUILD_TARGET STREQUAL "AARCH64"))
  return()
endif()

set(WAMR_BUILD_ALLOC_WITH_USAGE 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)

include(../unit_common.cmake)

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

add_executable(alloc_with_usage_test ${source_all} ${WAMR_RUNTIME_LIB_SOURCE})
target_link_libraries(alloc_with_usage_test gtest_main)

if(WAMR_BUILD_AOT EQUAL 1)
  target_compile_definitions(alloc_with_usage_test PRIVATE
    ALLOC_WITH_USAGE_FIXTURE_EXT=".aot")
endif()

foreach(_fixture grow initial_below_four_gib initial_four_gib)
  wamr_unit_test_compile_wat_to_wasm(
    TARGET alloc_with_usage_test
    SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/${_fixture}.wat
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_fixture}.wasm
  )
  if(WAMR_BUILD_AOT EQUAL 1)
    # The suite disables the hardware bound check.
    wamr_unit_test_compile_wasm_to_aot(
      TARGET alloc_with_usage_test
      INPUT ${CMAKE_CURRENT_BINARY_DIR}/${_fixture}.wasm
      OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_fixture}.aot
      FLAGS --bounds-checks=1
    )
  endif()
endforeach()
unset(_fixture)

gtest_discover_tests(alloc_with_usage_test)
