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

/*
 * (module
 *   (type $a (array (mut i32)))
 *   (func (export "fill") (param i32 i32 i32) (result i32)
 *     (local $a (ref $a))
 *     (local.set $a (array.new_fixed $a 4
 *       (i32.const 10) (i32.const 11) (i32.const 12) (i32.const 13)))
 *     (array.fill $a (local.get $a) (local.get 0) (local.get 1) (local.get 2))
 *     (array.get $a (local.get $a) (i32.const 3)))
 *   (func (export "copy") (param i32 i32 i32) (result i32)
 *     (local $s (ref $a)) (local $d (ref $a))
 *     (local.set $s (array.new_fixed $a 4
 *       (i32.const 21) (i32.const 22) (i32.const 23) (i32.const 24)))
 *     (local.set $d (array.new_fixed $a 4
 *       (i32.const 10) (i32.const 20) (i32.const 30) (i32.const 40)))
 *     (array.copy $a $a (local.get $d) (local.get 0)
 *                          (local.get $s) (local.get 1) (local.get 2))
 *     (array.get $a (local.get $d) (i32.const 0))))
 */
static const uint8_t array_zero_len_bounds_wasm[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0b, 0x02, 0x5e,
    0x7f, 0x01, 0x60, 0x03, 0x7f, 0x7f, 0x7f, 0x01, 0x7f, 0x03, 0x03, 0x02,
    0x01, 0x01, 0x07, 0x0f, 0x02, 0x04, 0x66, 0x69, 0x6c, 0x6c, 0x00, 0x00,
    0x04, 0x63, 0x6f, 0x70, 0x79, 0x00, 0x01, 0x0a, 0x5e, 0x02, 0x25, 0x01,
    0x01, 0x64, 0x00, 0x41, 0x0a, 0x41, 0x0b, 0x41, 0x0c, 0x41, 0x0d, 0xfb,
    0x08, 0x00, 0x04, 0x21, 0x03, 0x20, 0x03, 0x20, 0x00, 0x20, 0x01, 0x20,
    0x02, 0xfb, 0x10, 0x00, 0x20, 0x03, 0x41, 0x03, 0xfb, 0x0b, 0x00, 0x0b,
    0x36, 0x01, 0x02, 0x64, 0x00, 0x41, 0x15, 0x41, 0x16, 0x41, 0x17, 0x41,
    0x18, 0xfb, 0x08, 0x00, 0x04, 0x21, 0x03, 0x41, 0x0a, 0x41, 0x14, 0x41,
    0x1e, 0x41, 0x28, 0xfb, 0x08, 0x00, 0x04, 0x21, 0x04, 0x20, 0x04, 0x20,
    0x00, 0x20, 0x03, 0x20, 0x01, 0x20, 0x02, 0xfb, 0x11, 0x00, 0x00, 0x20,
    0x04, 0x41, 0x00, 0xfb, 0x0b, 0x00, 0x0b
};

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

    bool call_i32_3(wasm_function_inst_t func, uint32_t a, uint32_t b,
                    uint32_t c, uint32_t *result)
    {
        uint32_t argv[3] = { a, b, c };

        wasm_runtime_clear_exception(module_inst);
        bool ok = wasm_runtime_call_wasm(exec_env, func, 3, argv);
        *result = argv[0];
        return ok;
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
    uint8_t wasm_buf[sizeof(array_zero_len_bounds_wasm)];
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

TEST_F(WasmGCTest, Test_array_fill_copy_zero_len_bounds)
{
    wasm_function_inst_t fill, copy;
    uint32_t result = 0;

    bh_memcpy_s(wasm_buf, sizeof(wasm_buf), array_zero_len_bounds_wasm,
                sizeof(array_zero_len_bounds_wasm));
    module = wasm_runtime_load(wasm_buf, sizeof(wasm_buf), error_buf,
                               sizeof(error_buf));
    ASSERT_NE(module, nullptr) << error_buf;
    module_inst = wasm_runtime_instantiate(module, 8192, 8192, error_buf,
                                           sizeof(error_buf));
    ASSERT_NE(module_inst, nullptr) << error_buf;
    exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(exec_env, nullptr);

    fill = wasm_runtime_lookup_function(module_inst, "fill");
    copy = wasm_runtime_lookup_function(module_inst, "copy");
    ASSERT_NE(fill, nullptr);
    ASSERT_NE(copy, nullptr);

    /* array.fill must check the offset even when len is zero */
    EXPECT_FALSE(call_i32_3(fill, 5, 77, 0, &result));
    EXPECT_NE(strstr(wasm_runtime_get_exception(module_inst),
                     "out of bounds array access"),
              nullptr);
    EXPECT_FALSE(call_i32_3(fill, UINT32_MAX, 77, 0, &result));
    EXPECT_NE(strstr(wasm_runtime_get_exception(module_inst),
                     "out of bounds array access"),
              nullptr);
    /* offset == array length is valid when len is zero */
    EXPECT_TRUE(call_i32_3(fill, 4, 77, 0, &result))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(result, 13u);
    EXPECT_TRUE(call_i32_3(fill, 0, 77, 4, &result))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(result, 77u);

    /* array.copy must check both offsets even when len is zero */
    EXPECT_FALSE(call_i32_3(copy, 5, 0, 0, &result));
    EXPECT_NE(strstr(wasm_runtime_get_exception(module_inst),
                     "out of bounds array access"),
              nullptr);
    EXPECT_FALSE(call_i32_3(copy, 0, 5, 0, &result));
    EXPECT_NE(strstr(wasm_runtime_get_exception(module_inst),
                     "out of bounds array access"),
              nullptr);
    EXPECT_FALSE(call_i32_3(copy, UINT32_MAX, UINT32_MAX, 0, &result));
    EXPECT_NE(strstr(wasm_runtime_get_exception(module_inst),
                     "out of bounds array access"),
              nullptr);
    /* both offsets equal to the array length are valid when len is zero */
    EXPECT_TRUE(call_i32_3(copy, 4, 4, 0, &result))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(result, 10u);
    EXPECT_TRUE(call_i32_3(copy, 0, 0, 4, &result))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(result, 21u);

    wasm_runtime_destroy_exec_env(exec_env);
    wasm_runtime_deinstantiate(module_inst);
}
