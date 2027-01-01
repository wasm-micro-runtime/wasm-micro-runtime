#!/bin/bash
#
# Copyright (C) 2027 WAMR Community.  All rights reserved.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

if [[ ( -n $1 && $1 != --classic-interp ) ||
      $2 == --sgx || $3 == X86_32 ]]; then
    exit 0
fi

# The standalone harness uses exit status 2 for a failed case.
cd "$(dirname "$0")" || exit 2
platform=$(uname -s | tr '[:upper:]' '[:lower:]')
cmake -S "../../../product-mini/platforms/$platform" -B build \
    ${3:+-DWAMR_BUILD_TARGET="$3"} \
    -DWAMR_BUILD_FAST_INTERP=0 -DWAMR_BUILD_AOT=0 -DWAMR_BUILD_SIMD=0 \
    -DWAMR_BUILD_SHARED_MEMORY=1 -DWAMR_BUILD_MULTI_MEMORY=1 || exit 2
cmake --build build --target iwasm --parallel || exit 2
IWASM="$PWD/build/iwasm" python3 test_atomic_load.py || exit 2
