/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <string.h>
#include <string>
#include "gtest/gtest.h"
#include "bh_platform.h"
#include "bh_read_file.h"
#include "wasm_export.h"

/* A native function returns at most one result. */
static int32_t
native_seven(wasm_exec_env_t exec_env)
{
    (void)exec_env;
    return 7;
}

/* The signature "()i" describes one i32 result. */
static NativeSymbol signed_symbols[] = {
    { "one", (void *)native_seven, "()i", NULL },
    { "three", (void *)native_seven, "()i", NULL },
    { "two", (void *)native_seven, "()i", NULL },
};

/* A symbol without signature is not checked at link time. */
static NativeSymbol bare_symbols[] = {
    { "three", (void *)native_seven, NULL, NULL },
    { "two", (void *)native_seven, NULL, NULL },
};

class NativeImportResultsTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        memset(&init_args, 0, sizeof(RuntimeInitArgs));
        init_args.mem_alloc_type = Alloc_With_Pool;
        init_args.mem_alloc_option.pool.heap_buf = global_heap_buf;
        init_args.mem_alloc_option.pool.heap_size = sizeof(global_heap_buf);

        ASSERT_TRUE(wasm_runtime_full_init(&init_args));
        ASSERT_TRUE(wasm_runtime_register_natives("host", signed_symbols,
                                                  sizeof(signed_symbols)
                                                      / sizeof(NativeSymbol)));
        ASSERT_TRUE(wasm_runtime_register_natives("host_bare", bare_symbols,
                                                  sizeof(bare_symbols)
                                                      / sizeof(NativeSymbol)));
    }

    void TearDown() override { wasm_runtime_destroy(); }

    /* Load the fixture and call its export "run". Loading and instantiation
       may fail when the runtime refuses the import. In that case the call is
       not made and *p_called is false. */
    void run_fixture(const char *file_name, bool *p_called, bool *p_ok,
                     uint32_t *p_result, std::string *p_exception)
    {
        uint32_t size = 0;
        char error_buf[128] = { 0 };
        uint8_t *buffer = (uint8_t *)bh_read_file_to_buffer(file_name, &size);
        ASSERT_NE(nullptr, buffer);

        *p_called = false;
        *p_ok = false;
        wasm_module_t module =
            wasm_runtime_load(buffer, size, error_buf, sizeof(error_buf));
        if (module) {
            wasm_module_inst_t instance = wasm_runtime_instantiate(
                module, 16 * 1024, 0, error_buf, sizeof(error_buf));
            if (instance) {
                wasm_exec_env_t exec_env =
                    wasm_runtime_create_exec_env(instance, 16 * 1024);
                ASSERT_NE(nullptr, exec_env);
                wasm_function_inst_t function =
                    wasm_runtime_lookup_function(instance, "run");
                ASSERT_NE(nullptr, function);
                uint32_t argv[1] = { 0 };

                *p_called = true;
                *p_ok = wasm_runtime_call_wasm(exec_env, function, 0, argv);
                *p_result = argv[0];
                const char *exception = wasm_runtime_get_exception(instance);
                *p_exception = exception ? exception : "";
                wasm_runtime_destroy_exec_env(exec_env);
                wasm_runtime_deinstantiate(instance);
            }
            wasm_runtime_unload(module);
        }
        wasm_runtime_free(buffer);
    }

    /* The runtime has to refuse the import, or the call has to fail with an
       exception. It must never return a result. */
    void expect_import_refused(const char *file_name)
    {
        bool called, ok;
        uint32_t result = 0;
        std::string exception;

        run_fixture(file_name, &called, &ok, &result, &exception);
        if (called) {
            EXPECT_FALSE(ok) << "the call returned " << result;
            EXPECT_FALSE(exception.empty());
        }
    }

  public:
    char global_heap_buf[512 * 1024];
    RuntimeInitArgs init_args;
};

TEST_F(NativeImportResultsTest, one_result_matches_the_signature)
{
    bool called, ok;
    uint32_t result = 0;
    std::string exception;

    run_fixture("one_result.wasm", &called, &ok, &result, &exception);
    ASSERT_TRUE(called);
    EXPECT_TRUE(ok) << exception;
    EXPECT_EQ(7u, result);
}

TEST_F(NativeImportResultsTest, two_results_against_one_result_signature)
{
    expect_import_refused("two_results.wasm");
}

TEST_F(NativeImportResultsTest, three_results_against_one_result_signature)
{
    expect_import_refused("three_results.wasm");
}

TEST_F(NativeImportResultsTest, two_results_without_signature)
{
    expect_import_refused("bare_two_results.wasm");
}

TEST_F(NativeImportResultsTest, three_results_without_signature)
{
    expect_import_refused("bare_three_results.wasm");
}
