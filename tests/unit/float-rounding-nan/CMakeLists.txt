# Copyright (C) 2026 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(float-rounding-nan
  MODES classic-interp fast-interp)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

include(../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
)

add_executable(float_rounding_nan_test ${unit_test_sources})
target_link_libraries(float_rounding_nan_test gtest_main)

wamr_unit_test_compile_wat_to_wasm(
  TARGET float_rounding_nan_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/rounding_snan.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/rounding_snan.wasm
)

gtest_discover_tests(float_rounding_nan_test)
