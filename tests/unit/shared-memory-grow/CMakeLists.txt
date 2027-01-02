# Copyright (C) 2027 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(shared-memory-grow
  MODES classic-interp fast-interp)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

set(WAMR_BUILD_SHARED_MEMORY 1)

include(../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
)

add_executable(shared_memory_grow_test ${unit_test_sources})
target_link_libraries(shared_memory_grow_test gtest_main)

wamr_unit_test_compile_wat_to_wasm(
  TARGET shared_memory_grow_test
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/shared_memory_grow.wat
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/shared_memory_grow.wasm
)

gtest_discover_tests(shared_memory_grow_test)
