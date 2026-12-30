/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <limits.h>
#include <vector>
#include "gtest/gtest.h"
#include "wasm_runtime_common.h"
#include "bh_platform.h"

// To use a test fixture, derive a class from testing::Test.
class InterpreterTest : public testing::Test
{
  protected:
    // You should make the members protected s.t. they can be
    // accessed from sub-classes.

    // virtual void SetUp() will be called before each test is run.  You
    // should define it if you need to initialize the variables.
    // Otherwise, this can be skipped.
    virtual void SetUp()
    {
        memset(&init_args, 0, sizeof(RuntimeInitArgs));

        init_args.mem_alloc_type = Alloc_With_Pool;
        init_args.mem_alloc_option.pool.heap_buf = global_heap_buf;
        init_args.mem_alloc_option.pool.heap_size = sizeof(global_heap_buf);

        ASSERT_EQ(wasm_runtime_full_init(&init_args), true);
    }

    // virtual void TearDown() will be called after each test is run.
    // You should define it if there is cleanup work to do.  Otherwise,
    // you don't have to provide it.
    //
    virtual void TearDown() { wasm_runtime_destroy(); }

  public:
    char global_heap_buf[512 * 1024];
    RuntimeInitArgs init_args;
};

TEST_F(InterpreterTest, wasm_runtime_is_built_in_module)
{
    bool ret = wasm_runtime_is_built_in_module("env");
    ASSERT_TRUE(ret);

    ret = wasm_runtime_is_built_in_module("env1");
    ASSERT_FALSE(ret);
}

using Bytes = std::vector<uint8_t>;

static void
append(Bytes &bytes, const Bytes &other)
{
    bytes.insert(bytes.end(), other.begin(), other.end());
}

// A module with one page of memory, a passive data segment of four bytes 0x05
// and one exported function "f" with the given body and an i32 result. The
// sizes must be smaller than 128.
static Bytes
module_with_body(const Bytes &body)
{
    Bytes module = { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
                     // types: () -> i32
                     0x01, 0x05, 0x01, 0x60, 0x00, 0x01, 0x7f,
                     // functions
                     0x03, 0x02, 0x01, 0x00,
                     // memory: one page
                     0x05, 0x03, 0x01, 0x00, 0x01,
                     // exports: "f"
                     0x07, 0x05, 0x01, 0x01, 0x66, 0x00, 0x00,
                     // data count
                     0x0c, 0x01, 0x01 };
    append(module, { 0x0a, (uint8_t)(body.size() + 4), 0x01,
                     (uint8_t)(body.size() + 2), 0x00 });
    append(module, body);
    append(module, { 0x0b,
                     // data: one passive segment
                     0x0b, 0x07, 0x01, 0x01, 0x04, 0x05, 0x05, 0x05, 0x05 });
    return module;
}

static void
expect_result(Bytes module_bytes, uint32_t expected)
{
    char error[128] = { 0 };
    wasm_module_t module =
        wasm_runtime_load(module_bytes.data(), (uint32_t)module_bytes.size(),
                          error, sizeof(error));
    ASSERT_NE(module, nullptr) << error;
    wasm_module_inst_t instance =
        wasm_runtime_instantiate(module, 8192, 0, error, sizeof(error));
    ASSERT_NE(instance, nullptr) << error;
    wasm_exec_env_t exec_env = wasm_runtime_create_exec_env(instance, 8192);
    ASSERT_NE(exec_env, nullptr);

    uint32_t result[1] = { 0 };
    EXPECT_TRUE(wasm_runtime_call_wasm(
        exec_env, wasm_runtime_lookup_function(instance, "f"), 0, result))
        << wasm_runtime_get_exception(instance);
    EXPECT_EQ(result[0], expected);

    wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(instance);
    wasm_runtime_unload(module);
}

// The loader accepts each LEB128 encoding of memory index 0.
static const std::vector<Bytes> memory_indexes = { { 0x00 },
                                                   { 0x80, 0x00 },
                                                   { 0x80, 0x80, 0x80, 0x80,
                                                     0x00 } };

TEST_F(InterpreterTest, memory_fill_reads_the_complete_memory_index)
{
    for (const Bytes &index : memory_indexes) {
        // memory.fill(0, 7, 4)
        Bytes body = { 0x41, 0x00, 0x41, 0x07, 0x41, 0x04, 0xfc, 0x0b };
        append(body, index);
        // i32.load(0)
        append(body, { 0x41, 0x00, 0x28, 0x02, 0x00 });
        SCOPED_TRACE(index.size());
        expect_result(module_with_body(body), 0x07070707);
    }
}

TEST_F(InterpreterTest, memory_init_and_copy_read_the_complete_memory_index)
{
    for (const Bytes &index : memory_indexes) {
        // memory.init(8, 0, 4) from segment 0
        Bytes body = { 0x41, 0x08, 0x41, 0x00, 0x41, 0x04, 0xfc, 0x08, 0x00 };
        append(body, index);
        // memory.copy(16, 8, 4)
        append(body, { 0x41, 0x10, 0x41, 0x08, 0x41, 0x04, 0xfc, 0x0a });
        append(body, index);
        append(body, index);
        // i32.load(16)
        append(body, { 0x41, 0x10, 0x28, 0x02, 0x00 });
        SCOPED_TRACE(index.size());
        expect_result(module_with_body(body), 0x05050505);
    }
}
