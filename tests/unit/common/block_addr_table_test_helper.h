/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#ifndef _BLOCK_ADDR_TABLE_TEST_HELPER_H_
#define _BLOCK_ADDR_TABLE_TEST_HELPER_H_

/*
 * The fixture and the helpers that are shared by the tests of the block address
 * table, which the loader builds for every function and which
 * wasm_loader_find_block_addr() looks up.
 */

#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "wasm_runtime_common.h"
#include "bh_platform.h"
#include "wasm_runtime.h"
#include "wasm_loader.h"
#include "wasm_func_builder.h"

#if BLOCK_ADDR_TABLE_ENABLED != 0

namespace wasm_test {

constexpr uint32_t kHeapSize = 32 * 1024 * 1024;

class BlockAddrTableTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        heap.resize(kHeapSize);
        memset(&init_args, 0, sizeof(RuntimeInitArgs));
        init_args.mem_alloc_type = Alloc_With_Pool;
        init_args.mem_alloc_option.pool.heap_buf = heap.data();
        init_args.mem_alloc_option.pool.heap_size = kHeapSize;
        ASSERT_TRUE(wasm_runtime_full_init(&init_args));
        free_size_at_start = free_size();
    }

    void TearDown() override
    {
        if (module) {
            wasm_runtime_unload(module);
            module = nullptr;
        }
        wasm_runtime_destroy();
    }

    uint32_t free_size()
    {
        mem_alloc_info_t info;
        EXPECT_TRUE(wasm_runtime_get_mem_alloc_info(&info));
        return info.total_free_size;
    }

    WASMModule *load(const std::vector<uint8_t> &binary)
    {
        /* the code of the functions points into the binary */
        wasm = binary;
        memset(error_buf, 0, sizeof(error_buf));
        module = wasm_runtime_load(wasm.data(), (uint32_t)wasm.size(),
                                   error_buf, sizeof(error_buf));
        return (WASMModule *)module;
    }

    /*
     * Check that the table of func is sorted, and every expected block is
     * found with the expected else and end.
     */
    void verify(const WASMFunction *func,
                const std::vector<BlockInfo> &expected)
    {
        uint32_t else_slots = 0;

        for (const BlockInfo &b : expected)
            else_slots += b.has_else ? 1 : 0;
        ASSERT_EQ(func->block_table_count, expected.size() + else_slots);

        /* sorted, non-decreasing */
        for (uint32_t i = 1; i < func->block_table_count; i++)
            ASSERT_LE(func->block_table[i - 1].start_off,
                      func->block_table[i].start_off)
                << "slot " << i;

        for (const BlockInfo &b : expected) {
            uint8 *else_addr = (uint8 *)0x1, *end_addr = nullptr;

            ASSERT_TRUE(wasm_loader_find_block_addr(func, func->code + b.start,
                                                    &else_addr, &end_addr))
                << "start " << b.start;
            ASSERT_EQ(end_addr, func->code + b.end) << "start " << b.start;
            if (b.has_else)
                ASSERT_EQ(else_addr, func->code + b.else_off)
                    << "start " << b.start;
            else
                ASSERT_EQ(else_addr, nullptr) << "start " << b.start;

            /* the else address is optional */
            end_addr = nullptr;
            ASSERT_TRUE(wasm_loader_find_block_addr(func, func->code + b.start,
                                                    nullptr, &end_addr));
            ASSERT_EQ(end_addr, func->code + b.end) << "start " << b.start;
        }
    }

    std::vector<char> heap;
    std::vector<char> small_heap;
    RuntimeInitArgs init_args;
    char error_buf[256];
    std::vector<uint8_t> wasm;
    wasm_module_t module = nullptr;
    uint32_t free_size_at_start = 0;
};

/* a function that returns 0 with the given control flow */
inline FuncDef
make_func(FuncBody &body, const char *name = "f")
{
    body.i32_const(0);
    FuncDef def;
    def.type_idx = 0;
    def.body = body.finish();
    def.name = name;
    return def;
}

/* run an exported function (i32) -> i32, or () -> i32 without argument */
inline bool
call(wasm_module_t module, const char *name, bool has_arg, int32_t arg,
     int32_t &result, char *error_buf, uint32_t error_buf_size)
{
    wasm_module_inst_t inst = wasm_runtime_instantiate(
        module, 1024 * 1024, 64 * 1024, error_buf, error_buf_size);
    if (!inst)
        return false;

    bool ok = false;
    wasm_exec_env_t exec_env = wasm_runtime_create_exec_env(inst, 1024 * 1024);
    wasm_function_inst_t func = wasm_runtime_lookup_function(inst, name);
    if (exec_env && func) {
        uint32_t argv[2] = { (uint32_t)arg, 0 };
        if (wasm_runtime_call_wasm(exec_env, func, has_arg ? 1 : 0, argv)) {
            result = (int32_t)argv[0];
            ok = true;
        }
        else {
            snprintf(error_buf, error_buf_size, "%s",
                     wasm_runtime_get_exception(inst));
        }
    }
    if (exec_env)
        wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(inst);
    return ok;
}

} /* namespace wasm_test */

#endif /* end of BLOCK_ADDR_TABLE_ENABLED != 0 */

#endif /* end of _BLOCK_ADDR_TABLE_TEST_HELPER_H_ */
