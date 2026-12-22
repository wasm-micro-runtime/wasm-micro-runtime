# Copyright (C) 2026 Google LLC.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

wamr_unit_test_suite_run_modes(aot-frame-pointer MODES aot)
if(NOT WAMR_UNIT_TEST_SUITE_ENABLED)
  return()
endif()

# Trap frames are only reported with call-stack dumping.  Without
# WAMR_DISABLE_HW_BOUND_CHECK, native stack overflow is caught by a signal
# handler on sigaltstack, where the frame-pointer walk stops, and
# NativeStackOverflowHasFrames fails.
set(WAMR_BUILD_DUMP_CALL_STACK 1)
set(WAMR_DISABLE_HW_BOUND_CHECK 1)

include(../unit_common.cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB_RECURSE source_all ${CMAKE_CURRENT_SOURCE_DIR}/*.cc)

set(unit_test_sources
  ${source_all}
  ${WAMR_RUNTIME_LIB_SOURCE}
)

add_executable(aot_frame_pointer_test ${unit_test_sources})
target_link_libraries(aot_frame_pointer_test gtest_main)

foreach(_app unreachable host_trap indirect_trap deep_recurse multi_trap)
  wamr_unit_test_compile_wat_to_wasm(
    TARGET aot_frame_pointer_test
    SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/wasm-apps/${_app}.wat
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${_app}.wasm
  )
endforeach()

# Compiles wasm-apps/<input>.wat's .wasm into <name>.aot with the given wamrc
# flags.  With PCMAP, wamrc also writes <name>.aot.pcmap next to it (the
# helper only tracks the .aot).
function(aot_frame_pointer_fixture name input)
  cmake_parse_arguments(ARG "PCMAP" "" "" ${ARGN})
  set(_flags ${ARG_UNPARSED_ARGUMENTS})
  if(ARG_PCMAP)
    list(APPEND _flags
         --emit-pcmap=${CMAKE_CURRENT_BINARY_DIR}/${name}.aot.pcmap)
  endif()
  wamr_unit_test_compile_wasm_to_aot(
    TARGET aot_frame_pointer_test
    INPUT ${CMAKE_CURRENT_BINARY_DIR}/${input}.wasm
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/${name}.aot
    FLAGS ${_flags}
  )
endfunction()

set(_fp --bounds-checks=1 --emit-frame-pointer=non-leaf)
set(_standard_frames
  --bounds-checks=1 --enable-dump-call-stack
  --call-stack-features=bounds-checks,func-idx,ip,trap-ip,values)

aot_frame_pointer_fixture(unreachable_nofp unreachable --bounds-checks=1)
aot_frame_pointer_fixture(unreachable_fp_nopcmap unreachable ${_fp})
aot_frame_pointer_fixture(unreachable_fp unreachable ${_fp} PCMAP)
aot_frame_pointer_fixture(unreachable_fp_all unreachable
  --bounds-checks=1 --emit-frame-pointer=all PCMAP)
aot_frame_pointer_fixture(host_trap_fp host_trap ${_fp} PCMAP)
aot_frame_pointer_fixture(indirect_trap_fp indirect_trap ${_fp} PCMAP)
aot_frame_pointer_fixture(deep_recurse_fp deep_recurse ${_fp} PCMAP)
aot_frame_pointer_fixture(multi_trap_fp multi_trap ${_fp} PCMAP)
aot_frame_pointer_fixture(unreachable_standard_fp unreachable
  ${_standard_frames} --emit-frame-pointer=non-leaf)

gtest_discover_tests(aot_frame_pointer_test)
