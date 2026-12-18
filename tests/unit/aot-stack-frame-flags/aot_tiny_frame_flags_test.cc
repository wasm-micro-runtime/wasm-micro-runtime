/*
 * Copyright (C) 2026 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "gtest/gtest.h"
#include "aot_runtime.h"
#include "test_helper.h"

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

/* This suite builds the runtime with the AOT stack frame enabled but without
   dump-call-stack. The loader must still keep the AOT feature flags,
   otherwise a tiny-frame module is treated as a standard-frame one. */
TEST(AOTTinyFrameFlagsTest, TinyFrameFlagKeptWithoutDumpCallStack)
{
    WAMRRuntimeRAII<512 * 1024> runtime;
    std::ifstream file(get_test_binary_dir() + "/tiny_frame.aot",
                       std::ios::binary);
    std::vector<uint8_t> buf(std::istreambuf_iterator<char>(file), {});
    ASSERT_FALSE(buf.empty());

    char error_buf[128] = { 0 };
    wasm_module_t module = wasm_runtime_load(buf.data(), (uint32)buf.size(),
                                             error_buf, sizeof(error_buf));
    ASSERT_NE(nullptr, module) << error_buf;

    uint32 feature_flags = ((AOTModule *)module)->feature_flags;
    EXPECT_NE(0u, feature_flags & WASM_FEATURE_TINY_STACK_FRAME);
    EXPECT_NE(0u, feature_flags & WASM_FEATURE_FRAME_PER_FUNCTION);

    wasm_module_inst_t module_inst = wasm_runtime_instantiate(
        module, 8 * 1024, 0, error_buf, sizeof(error_buf));
    ASSERT_NE(nullptr, module_inst) << error_buf;

    wasm_function_inst_t func =
        wasm_runtime_lookup_function(module_inst, "add");
    ASSERT_NE(nullptr, func);

    uint32 argv[2] = { 20, 22 };
    EXPECT_TRUE(wasm_runtime_call_wasm(
        wasm_runtime_get_exec_env_singleton(module_inst), func, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(42u, argv[0]);

    wasm_runtime_deinstantiate(module_inst);
    wasm_runtime_unload(module);
}
