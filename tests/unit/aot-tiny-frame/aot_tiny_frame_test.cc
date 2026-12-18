/*
 * Copyright (C) 2026 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "test_helper.h"
#include "aot_runtime.h"
#include "wasm_exec_env.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

/* An AOTTinyFrame is func_index + ip_offset. */
static const uint32 TINY_FRAME_SIZE = 2 * sizeof(uint32);

class AOTTinyFrameTest : public testing::Test
{
  protected:
    WAMRRuntimeRAII<> runtime_;
    std::vector<uint8_t> buffer_;
    std::unique_ptr<WAMRModule> module_;
    std::unique_ptr<WAMRInstance> instance_;
    std::unique_ptr<WAMRExecEnv> exec_env_;
    wasm_function_inst_t func_ = nullptr;

    void load(const char *fixture_name)
    {
        std::ifstream file(get_test_binary_dir() + "/" + fixture_name,
                           std::ios::binary);
        buffer_.assign(std::istreambuf_iterator<char>(file), {});
        ASSERT_FALSE(buffer_.empty()) << "Failed to read " << fixture_name;

        module_.reset(new WAMRModule(buffer_.data(), buffer_.size()));
        ASSERT_NE(nullptr, module_->get()) << "Failed to load " << fixture_name;
        ASSERT_NE(0u, ((AOTModule *)module_->get())->feature_flags
                          & WASM_FEATURE_TINY_STACK_FRAME);

        instance_.reset(new WAMRInstance(*module_));
        ASSERT_NE(nullptr, instance_->get());

        exec_env_.reset(new WAMRExecEnv(*instance_));
        ASSERT_NE(nullptr, exec_env_->get());

        func_ = wasm_runtime_lookup_function(instance_->get(), "maybe_trap");
        ASSERT_NE(nullptr, func_);
    }

    /* Call maybe_trap(arg); return the exception, or "" on success. */
    std::string call(uint32_t arg)
    {
        uint32_t argv[1] = { arg };
        if (!wasm_runtime_call_wasm(exec_env_->get(), func_, 1, argv)) {
            const char *exception = wasm_runtime_get_exception(instance_->get());
            std::string ret = exception ? exception : "";
            wasm_runtime_clear_exception(instance_->get());
            return ret;
        }
        return "";
    }
};

/* The prologue must not push a tiny frame when fewer than TINY_FRAME_SIZE
   bytes of wasm stack are left. */
TEST_F(AOTTinyFrameTest, PrologueRejectsPartialFrame)
{
    ASSERT_NO_FATAL_FAILURE(load("tiny_frame.aot"));

    WASMExecEnv *exec_env = exec_env_->get();
    uint8 *saved_boundary = exec_env->wasm_stack.top_boundary;
    uint32 saved_size = exec_env->wasm_stack_size;

    /* Shrink the stack to 4 bytes (the runtime checks that top_boundary is
       bottom + wasm_stack_size). The real buffer is larger, so a missed
       check does not corrupt memory. */
    ASSERT_EQ(exec_env->wasm_stack.bottom, exec_env->wasm_stack.top);
    exec_env->wasm_stack_size = 4;
    exec_env->wasm_stack.top_boundary = exec_env->wasm_stack.bottom + 4;
    std::string exception = call(0);
    exec_env->wasm_stack.top_boundary = saved_boundary;
    exec_env->wasm_stack_size = saved_size;

    EXPECT_EQ("Exception: wasm operand stack overflow", exception);

    /* With the whole stack available the same call succeeds. */
    EXPECT_EQ("", call(0));
}

/* Committing the trap IP must write only the 4-byte ip_offset field of the
   tiny frame, not 4 more bytes past the wasm stack top. */
TEST_F(AOTTinyFrameTest, TrapIpStaysInsideFrame)
{
    ASSERT_NO_FATAL_FAILURE(load("tiny_frame_trap_ip.aot"));

    WASMExecEnv *exec_env = exec_env_->get();
    /* maybe_trap pushes its frame at the current top; the bytes right after
       that frame are not part of it. */
    uint8 *canary_addr = exec_env->wasm_stack.top + TINY_FRAME_SIZE;
    const uint32 canary = 0xA5A5A5A5;

    memcpy(canary_addr, &canary, sizeof(canary));
    EXPECT_EQ("Exception: unreachable", call(1));

    uint32 after = 0;
    memcpy(&after, canary_addr, sizeof(after));
    EXPECT_EQ(canary, after);
}
