# Copyright (C) 2026 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

# The frames of a suspended call are roots of the garbage collector

set (WAMR_BUILD_INSTRUCTION_METERING 1)
set (WAMR_BUILD_GC 1)

include (../../unit_common.cmake)

foreach (labels_as_values 1 0)
  set (test_target instruction_metering_gc_test_lav${labels_as_values})
  add_executable (${test_target}
    ${CMAKE_CURRENT_SOURCE_DIR}/instruction_metering_gc_test.cc
    ${WAMR_RUNTIME_LIB_SOURCE}
    ${UNCOMMON_SHARED_SOURCE})
  target_compile_definitions (${test_target} PRIVATE
    WASM_ENABLE_LABELS_AS_VALUES=${labels_as_values})
  target_link_libraries (${test_target} gtest_main)
  gtest_discover_tests (${test_target}
    TEST_PREFIX "labels_as_values_${labels_as_values}.")
endforeach ()
