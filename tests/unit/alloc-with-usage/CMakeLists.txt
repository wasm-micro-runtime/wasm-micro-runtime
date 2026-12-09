# Copyright (C) 2026 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(alloc-with-usage MODES classic-interp fast-interp)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

set(WAMR_BUILD_ALLOC_WITH_USAGE 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)

include(../unit_common.cmake)

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

add_executable(alloc_with_usage_test ${source_all} ${WAMR_RUNTIME_LIB_SOURCE})
target_link_libraries(alloc_with_usage_test gtest_main)
gtest_discover_tests(alloc_with_usage_test)
