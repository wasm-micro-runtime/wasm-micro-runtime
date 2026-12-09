# Copyright (C) 2026 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(native-import-results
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
  ${UNCOMMON_SHARED_SOURCE}
)

add_executable(native_import_results_test ${unit_test_sources})
target_link_libraries(native_import_results_test gtest_main)

set(_generated_wasm_fixtures
  one_result two_results three_results bare_two_results bare_three_results)
foreach(_fixture IN LISTS _generated_wasm_fixtures)
  wamr_unit_test_compile_wat_to_wasm(
    TARGET native_import_results_test
    SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/${_fixture}.wat
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_fixture}.wasm
  )
endforeach()
unset(_generated_wasm_fixtures)
unset(_fixture)

gtest_discover_tests(native_import_results_test)
