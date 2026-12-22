/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "test_helper.h"
#include "gtest/gtest.h"
#include "bh_platform.h"
#include "bh_read_file.h"
#include "wasm_export.h"
#include "wasm_runtime_common.h"

class WasmGCTest : public testing::Test
{
  protected:
    void SetUp()
    {
                CWD = get_test_binary_dir();

        memset(&init_args, 0, sizeof(RuntimeInitArgs));

        init_args.mem_alloc_type = Alloc_With_Pool;
        init_args.mem_alloc_option.pool.heap_buf = global_heap_buf;
        init_args.mem_alloc_option.pool.heap_size = sizeof(global_heap_buf);

        ASSERT_EQ(wasm_runtime_full_init(&init_args), true);

        cleanup = true;
    }

    void TearDown()
    {
        if (cleanup) {
            wasm_runtime_destroy();
        }
    }

  public:
    bool load_wasm_file(const char *wasm_file)
    {
        char *file;
        unsigned char *wasm_file_buf;
        uint32 wasm_file_size;

        file = strdup((CWD + "/" + wasm_file).c_str());

        wasm_file_buf =
            (unsigned char *)bh_read_file_to_buffer(file, &wasm_file_size);
        free(file);

        if (!wasm_file_buf)
            return false;

        module = wasm_runtime_load(wasm_file_buf, wasm_file_size, error_buf,
                                   sizeof(error_buf));
        if (!module)
            return false;

        return true;
    }

  public:
    std::string CWD;
    RuntimeInitArgs init_args;
    wasm_module_t module = NULL;
    wasm_module_inst_t module_inst = NULL;
    wasm_function_inst_t func_inst = NULL;
    wasm_exec_env_t exec_env = NULL;
    char error_buf[128];
    char global_heap_buf[512 * 1024];
    bool cleanup = true;
};

TEST_F(WasmGCTest, Test_app1)
{
    ASSERT_TRUE(load_wasm_file("test1.wasm"));
    ASSERT_TRUE(load_wasm_file("test2.wasm"));
    ASSERT_TRUE(load_wasm_file("test3.wasm"));
    ASSERT_TRUE(load_wasm_file("test4.wasm"));
    ASSERT_TRUE(load_wasm_file("test5.wasm"));
    ASSERT_TRUE(load_wasm_file("test6.wasm"));

    ASSERT_TRUE(load_wasm_file("struct1.wasm"));
    ASSERT_TRUE(load_wasm_file("struct2.wasm"));
    ASSERT_TRUE(load_wasm_file("struct3.wasm"));

    ASSERT_TRUE(load_wasm_file("func1.wasm"));
    ASSERT_TRUE(load_wasm_file("func2.wasm"));
}

TEST_F(WasmGCTest, Test_nested_struct)
{
    //FIXME: Revert the change when anyref support is added
    ASSERT_FALSE(load_wasm_file("nested_struct_field_any.wasm"));
    ASSERT_FALSE(load_wasm_file("nested_array_elem_any.wasm"));
}

TEST_F(WasmGCTest, Test_get_table_func_inst_funcref_table)
{
    ASSERT_TRUE(load_wasm_file("table_funcref.wasm"));
    module_inst = wasm_runtime_instantiate(module, 8192, 8192, error_buf,
                                           sizeof(error_buf));
    ASSERT_NE(module_inst, nullptr) << error_buf;

    EXPECT_NE(wasm_runtime_get_table_func_inst(module_inst, 1), nullptr);
    /* null element and out of range */
    EXPECT_EQ(wasm_runtime_get_table_func_inst(module_inst, 0), nullptr);
    EXPECT_EQ(wasm_runtime_get_table_func_inst(module_inst, 2), nullptr);

    wasm_runtime_deinstantiate(module_inst);
}

TEST_F(WasmGCTest, Test_get_table_func_inst_rejects_non_func_ref)
{
    ASSERT_TRUE(load_wasm_file("table_anyref_i31.wasm"));
    module_inst = wasm_runtime_instantiate(module, 8192, 8192, error_buf,
                                           sizeof(error_buf));
    ASSERT_NE(module_inst, nullptr) << error_buf;

    exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(exec_env, nullptr);
    func_inst = wasm_runtime_lookup_function(module_inst, "init");
    ASSERT_NE(func_inst, nullptr);
    ASSERT_TRUE(wasm_runtime_call_wasm(exec_env, func_inst, 0, NULL));

    /* element 1 is a non-null i31ref, it must not be read as a function
       object */
    EXPECT_EQ(wasm_runtime_get_table_func_inst(module_inst, 1), nullptr);
    EXPECT_EQ(wasm_runtime_get_table_func_inst(module_inst, 0), nullptr);

    wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(module_inst);
}

TEST_F(WasmGCTest, Test_gc_init_expr_default_nonzero_type_idx)
{
    uint32 argv[1] = { 0 };
    auto call_i32 = [&](const char *name) -> uint32 {
        func_inst = wasm_runtime_lookup_function(module_inst, name);
        EXPECT_NE(func_inst, nullptr) << name;
        EXPECT_TRUE(wasm_runtime_call_wasm(exec_env, func_inst, 0, argv))
            << name;
        return argv[0];
    };

    ASSERT_TRUE(load_wasm_file("gc_init_expr_default.wasm"));
    module_inst = wasm_runtime_instantiate(module, 8192, 8192, error_buf,
                                           sizeof(error_buf));
    ASSERT_NE(module_inst, nullptr) << error_buf;

    exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(exec_env, nullptr);

    EXPECT_EQ(call_i32("arr_default_len"), 4u);
    EXPECT_EQ(call_i32("arr_new_elem"), 7u);
    EXPECT_EQ(call_i32("arr_fixed_elem"), 20u);
    EXPECT_EQ(call_i32("list_default_data_is_null"), 1u);
    EXPECT_EQ(call_i32("list_default_len"), 0u);
    EXPECT_EQ(call_i32("node_neighbors_len"), 0u);
    EXPECT_EQ(call_i32("node_id"), 42u);

    wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(module_inst);
    wasm_runtime_unload(module);
}

TEST_F(WasmGCTest, Test_gc_fast_interp_rootset)
{
    ASSERT_TRUE(load_wasm_file("gc_fast_interp_rootset.wasm"));
    /* Use a small heap (4096 bytes) so allocations reliably trigger GC. */
    module_inst = wasm_runtime_instantiate(module, 8192, 4096, error_buf,
                                           sizeof(error_buf));
    ASSERT_NE(module_inst, nullptr) << error_buf;

    exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(exec_env, nullptr);

    auto call_i32_1 = [&](const char *name, int32 arg) -> int32 {
        uint32 argv[1] = { (uint32)arg };
        func_inst = wasm_runtime_lookup_function(module_inst, name);
        EXPECT_NE(func_inst, nullptr) << name;
        EXPECT_TRUE(wasm_runtime_call_wasm(exec_env, func_inst, 1, argv))
            << name << ": " << wasm_runtime_get_exception(module_inst);
        return (int32)argv[0];
    };

    auto call_i32_0 = [&](const char *name) -> int32 {
        uint32 argv[1] = { 0 };
        func_inst = wasm_runtime_lookup_function(module_inst, name);
        EXPECT_NE(func_inst, nullptr) << name;
        EXPECT_TRUE(wasm_runtime_call_wasm(exec_env, func_inst, 0, argv))
            << name << ": " << wasm_runtime_get_exception(module_inst);
        return (int32)argv[0];
    };

    /* sum(0..199) = 19900 */
    const int32 expected_gc_sum = 19900;

    EXPECT_EQ(call_i32_1("br_i32_result_then_gc", 0), expected_gc_sum - 58);

    {
        uint32 argv[2] = { 0, 0 };
        func_inst =
            wasm_runtime_lookup_function(module_inst, "br_i64_result_then_gc");
        ASSERT_NE(func_inst, nullptr);
        ASSERT_TRUE(wasm_runtime_call_wasm(exec_env, func_inst, 2, argv))
            << wasm_runtime_get_exception(module_inst);
        int64 res = 0;
        memcpy(&res, argv, sizeof(res));
        EXPECT_EQ(res, 42);
    }

    EXPECT_EQ(call_i32_1("drop_ref_then_i32_gc", 0), expected_gc_sum - 58);
    EXPECT_EQ(call_i32_1("br_unwind_ref_then_i32_gc", 0), expected_gc_sum - 58);
    EXPECT_EQ(call_i32_0("br_multi_value_const_and_local_gc"), 777 - 58);

    /* br_if (sel=0 -> inner -> +10), br_table (sel=1 -> mid -> +20, sel=2 -> outer) */
    EXPECT_EQ(call_i32_1("br_if_and_br_table_gc", 0), -58 + 10);
    EXPECT_EQ(call_i32_1("br_if_and_br_table_gc", 1), -57 + 20);
    EXPECT_EQ(call_i32_1("br_if_and_br_table_gc", 2), -56);

    EXPECT_EQ(call_i32_1("select_t_i31_and_struct_gc", 1), 4242);
    EXPECT_EQ(call_i32_1("select_t_i31_and_struct_gc", 0), 7);

    EXPECT_EQ(call_i32_0("br_on_cast_fallthrough_gc"), 31337);

    /* sum_{i=0}^{149} (1000 + i) = 150000 + 11175 = 161175 */
    EXPECT_EQ(call_i32_0("array_new_ref_elem_gc"), 161175);

    EXPECT_EQ(call_i32_0("return_i32_reuses_ref_slot_gc"),
              expected_gc_sum - 58);
    EXPECT_EQ(call_i32_1("block_param_ref_unwound_gc", 0),
              expected_gc_sum - 58);

    wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(module_inst);
    wasm_runtime_unload(module);
}
