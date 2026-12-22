/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "gtest/gtest.h"
#include "wasm_runtime_common.h"
#include "bh_platform.h"

/*
 * (module
 *   (import "env" "call_count" (func $call_count (param i32) (result i32)))
 *   (func $count (export "count") (param $n i32) (result i32)
 *     (local $i i32)
 *     (block $done
 *       (loop $top
 *         (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
 *         (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *         (br $top)))
 *     (local.get $i))
 *   (func $fib (export "fib") (param $n i32) (result i64)
 *     (if (result i64) (i32.lt_u (local.get $n) (i32.const 2))
 *       (then (i64.extend_i32_u (local.get $n)))
 *       (else
 *         (i64.add
 *           (call $fib (i32.sub (local.get $n) (i32.const 1)))
 *           (call $fib (i32.sub (local.get $n) (i32.const 2)))))))
 *   (func (export "count_then_trap") (param $n i32) (result i32)
 *     (drop (call $count (local.get $n)))
 *     (unreachable))
 *   (func (export "count_from_native") (param $n i32) (result i32)
 *     (call $call_count (local.get $n))))
 */
static const uint8_t wasm_resume[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0B, 0x02, 0x60,
    0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x01, 0x7E, 0x02, 0x12, 0x01,
    0x03, 0x65, 0x6E, 0x76, 0x0A, 0x63, 0x61, 0x6C, 0x6C, 0x5F, 0x63, 0x6F,
    0x75, 0x6E, 0x74, 0x00, 0x00, 0x03, 0x05, 0x04, 0x00, 0x01, 0x00, 0x00,
    0x07, 0x35, 0x04, 0x05, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x00, 0x01, 0x03,
    0x66, 0x69, 0x62, 0x00, 0x02, 0x0F, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x5F,
    0x74, 0x68, 0x65, 0x6E, 0x5F, 0x74, 0x72, 0x61, 0x70, 0x00, 0x03, 0x11,
    0x63, 0x6F, 0x75, 0x6E, 0x74, 0x5F, 0x66, 0x72, 0x6F, 0x6D, 0x5F, 0x6E,
    0x61, 0x74, 0x69, 0x76, 0x65, 0x00, 0x04, 0x0A, 0x4C, 0x04, 0x1C, 0x01,
    0x01, 0x7F, 0x02, 0x40, 0x03, 0x40, 0x20, 0x01, 0x20, 0x00, 0x4F, 0x0D,
    0x01, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x21, 0x01, 0x0C, 0x00, 0x0B, 0x0B,
    0x20, 0x01, 0x0B, 0x1D, 0x00, 0x20, 0x00, 0x41, 0x02, 0x49, 0x04, 0x7E,
    0x20, 0x00, 0xAD, 0x05, 0x20, 0x00, 0x41, 0x01, 0x6B, 0x10, 0x02, 0x20,
    0x00, 0x41, 0x02, 0x6B, 0x10, 0x02, 0x7C, 0x0B, 0x0B, 0x08, 0x00, 0x20,
    0x00, 0x10, 0x01, 0x1A, 0x00, 0x0B, 0x06, 0x00, 0x20, 0x00, 0x10, 0x00,
    0x0B
};

/*
 * (module
 *   (func (export "count") (param $n i32) (result i32)
 *     (local $i i32)
 *     (block $done
 *       (loop $top
 *         (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
 *         (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *         (br $top)))
 *     (local.get $i)))
 */
static const uint8_t wasm_counter[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x06, 0x01,
    0x60, 0x01, 0x7F, 0x01, 0x7F, 0x03, 0x02, 0x01, 0x00, 0x07, 0x09,
    0x01, 0x05, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x00, 0x00, 0x0A, 0x1E,
    0x01, 0x1C, 0x01, 0x01, 0x7F, 0x02, 0x40, 0x03, 0x40, 0x20, 0x01,
    0x20, 0x00, 0x4F, 0x0D, 0x01, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x21,
    0x01, 0x0C, 0x00, 0x0B, 0x0B, 0x20, 0x01, 0x0B
};

/*
 * (module
 *   (import "counter" "count" (func $count (param i32) (result i32)))
 *   (export "count_reexported" (func $count))
 *   (func (export "count_in_counter") (param $n i32) (result i32)
 *     (call $count (local.get $n))))
 */
static const uint8_t wasm_counter_user[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x06, 0x01, 0x60,
    0x01, 0x7F, 0x01, 0x7F, 0x02, 0x11, 0x01, 0x07, 0x63, 0x6F, 0x75, 0x6E,
    0x74, 0x65, 0x72, 0x05, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x00, 0x00, 0x03,
    0x02, 0x01, 0x00, 0x07, 0x27, 0x02, 0x10, 0x63, 0x6F, 0x75, 0x6E, 0x74,
    0x5F, 0x72, 0x65, 0x65, 0x78, 0x70, 0x6F, 0x72, 0x74, 0x65, 0x64, 0x00,
    0x00, 0x10, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x5F, 0x69, 0x6E, 0x5F, 0x63,
    0x6F, 0x75, 0x6E, 0x74, 0x65, 0x72, 0x00, 0x01, 0x0A, 0x08, 0x01, 0x06,
    0x00, 0x20, 0x00, 0x10, 0x00, 0x0B
};

/*
 * A module which exports its own malloc and free functions, the runtime
 * then calls them for wasm_runtime_module_malloc/free():
 *
 * (module
 *   (memory (export "memory") 1)
 *   (global $next (mut i32) (i32.const 1024))
 *   (global $calls (mut i32) (i32.const 0))
 *   (func $malloc (export "malloc") (param $size i32) (result i32)
 *     (local $i i32)
 *     (local $ptr i32)
 *     (global.set $calls (i32.add (global.get $calls) (i32.const 1)))
 *     (block $done
 *       (loop $top
 *         (br_if $done (i32.ge_u (local.get $i) (i32.const 100)))
 *         (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *         (br $top)))
 *     (local.set $ptr (global.get $next))
 *     (global.set $next (i32.add (global.get $next) (local.get $size)))
 *     (local.get $ptr))
 *   (func (export "free") (param $ptr i32)
 *     (global.set $calls (i32.add (global.get $calls) (i32.const 1))))
 *   (func (export "alloc") (param $size i32) (result i32)
 *     (call $malloc (local.get $size)))
 *   (func (export "allocator_calls") (param i32) (result i32)
 *     (global.get $calls)))
 */
static const uint8_t wasm_allocator[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0A, 0x02, 0x60,
    0x01, 0x7F, 0x01, 0x7F, 0x60, 0x01, 0x7F, 0x00, 0x03, 0x05, 0x04, 0x00,
    0x01, 0x00, 0x00, 0x05, 0x03, 0x01, 0x00, 0x01, 0x06, 0x0C, 0x02, 0x7F,
    0x01, 0x41, 0x80, 0x08, 0x0B, 0x7F, 0x01, 0x41, 0x00, 0x0B, 0x07, 0x34,
    0x05, 0x06, 0x6D, 0x65, 0x6D, 0x6F, 0x72, 0x79, 0x02, 0x00, 0x06, 0x6D,
    0x61, 0x6C, 0x6C, 0x6F, 0x63, 0x00, 0x00, 0x04, 0x66, 0x72, 0x65, 0x65,
    0x00, 0x01, 0x05, 0x61, 0x6C, 0x6C, 0x6F, 0x63, 0x00, 0x02, 0x0F, 0x61,
    0x6C, 0x6C, 0x6F, 0x63, 0x61, 0x74, 0x6F, 0x72, 0x5F, 0x63, 0x61, 0x6C,
    0x6C, 0x73, 0x00, 0x03, 0x0A, 0x47, 0x04, 0x2F, 0x01, 0x02, 0x7F, 0x23,
    0x01, 0x41, 0x01, 0x6A, 0x24, 0x01, 0x02, 0x40, 0x03, 0x40, 0x20, 0x01,
    0x41, 0xE4, 0x00, 0x4F, 0x0D, 0x01, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x21,
    0x01, 0x0C, 0x00, 0x0B, 0x0B, 0x23, 0x00, 0x21, 0x02, 0x23, 0x00, 0x20,
    0x00, 0x6A, 0x24, 0x00, 0x20, 0x02, 0x0B, 0x09, 0x00, 0x23, 0x01, 0x41,
    0x01, 0x6A, 0x24, 0x01, 0x0B, 0x06, 0x00, 0x20, 0x00, 0x10, 0x00, 0x0B,
    0x04, 0x00, 0x23, 0x01, 0x0B
};

/*
 * (module
 *   (type $result_i32 (func (result i32)))
 *   (import "env" "park" (func $park (result i32)))
 *   (import "env" "noop" (func $noop))
 *   (table 1 funcref)
 *   (elem (i32.const 0) $park)
 *   (global $result (export "result") (mut i32) (i32.const 0))
 *   (func (export "park_call") (param i32) (result i32)
 *     (global.set $result (call $park))
 *     (i32.add (global.get $result) (i32.const 1)))
 *   (func (export "park_call_indirect") (param i32) (result i32)
 *     (global.set $result (call_indirect (type $result_i32) (i32.const 0)))
 *     (i32.add (global.get $result) (i32.const 1)))
 *   (func $tail (result i32)
 *     (return_call $park))
 *   (func (export "park_return_call") (param i32) (result i32)
 *     (global.set $result (call $tail))
 *     (i32.add (global.get $result) (i32.const 1)))
 *   (func (export "noop_loop") (param $n i32) (result i32)
 *     (local $i i32)
 *     (loop $top
 *       (call $noop)
 *       (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *       (br_if $top (i32.lt_u (local.get $i) (local.get $n))))
 *     (local.get $i)))
 */
static const uint8_t wasm_park[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0D, 0x03, 0x60,
    0x00, 0x01, 0x7F, 0x60, 0x00, 0x00, 0x60, 0x01, 0x7F, 0x01, 0x7F, 0x02,
    0x17, 0x02, 0x03, 0x65, 0x6E, 0x76, 0x04, 0x70, 0x61, 0x72, 0x6B, 0x00,
    0x00, 0x03, 0x65, 0x6E, 0x76, 0x04, 0x6E, 0x6F, 0x6F, 0x70, 0x00, 0x01,
    0x03, 0x06, 0x05, 0x02, 0x02, 0x00, 0x02, 0x02, 0x04, 0x04, 0x01, 0x70,
    0x00, 0x01, 0x06, 0x06, 0x01, 0x7F, 0x01, 0x41, 0x00, 0x0B, 0x07, 0x4A,
    0x05, 0x06, 0x72, 0x65, 0x73, 0x75, 0x6C, 0x74, 0x03, 0x00, 0x09, 0x70,
    0x61, 0x72, 0x6B, 0x5F, 0x63, 0x61, 0x6C, 0x6C, 0x00, 0x02, 0x12, 0x70,
    0x61, 0x72, 0x6B, 0x5F, 0x63, 0x61, 0x6C, 0x6C, 0x5F, 0x69, 0x6E, 0x64,
    0x69, 0x72, 0x65, 0x63, 0x74, 0x00, 0x03, 0x10, 0x70, 0x61, 0x72, 0x6B,
    0x5F, 0x72, 0x65, 0x74, 0x75, 0x72, 0x6E, 0x5F, 0x63, 0x61, 0x6C, 0x6C,
    0x00, 0x05, 0x09, 0x6E, 0x6F, 0x6F, 0x70, 0x5F, 0x6C, 0x6F, 0x6F, 0x70,
    0x00, 0x06, 0x09, 0x07, 0x01, 0x00, 0x41, 0x00, 0x0B, 0x01, 0x00, 0x0A,
    0x47, 0x05, 0x0B, 0x00, 0x10, 0x00, 0x24, 0x00, 0x23, 0x00, 0x41, 0x01,
    0x6A, 0x0B, 0x0E, 0x00, 0x41, 0x00, 0x11, 0x00, 0x00, 0x24, 0x00, 0x23,
    0x00, 0x41, 0x01, 0x6A, 0x0B, 0x04, 0x00, 0x12, 0x00, 0x0B, 0x0B, 0x00,
    0x10, 0x04, 0x24, 0x00, 0x23, 0x00, 0x41, 0x01, 0x6A, 0x0B, 0x19, 0x01,
    0x01, 0x7F, 0x03, 0x40, 0x10, 0x01, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x21,
    0x01, 0x20, 0x01, 0x20, 0x00, 0x49, 0x0D, 0x00, 0x0B, 0x20, 0x01, 0x0B
};

/*
 * (module
 *   (func (export "count_then_echo")
 *     (param $ref externref) (param $n i32) (result externref)
 *     (local $i i32)
 *     (loop $top
 *       (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *       (br_if $top (i32.lt_u (local.get $i) (local.get $n))))
 *     (local.get $ref)))
 */
static const uint8_t wasm_externref[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x07, 0x01, 0x60,
    0x02, 0x6F, 0x7F, 0x01, 0x6F, 0x03, 0x02, 0x01, 0x00, 0x07, 0x13, 0x01,
    0x0F, 0x63, 0x6F, 0x75, 0x6E, 0x74, 0x5F, 0x74, 0x68, 0x65, 0x6E, 0x5F,
    0x65, 0x63, 0x68, 0x6F, 0x00, 0x00, 0x0A, 0x19, 0x01, 0x17, 0x01, 0x01,
    0x7F, 0x03, 0x40, 0x20, 0x02, 0x41, 0x01, 0x6A, 0x21, 0x02, 0x20, 0x02,
    0x20, 0x01, 0x49, 0x0D, 0x00, 0x0B, 0x20, 0x00, 0x0B
};

/* The calls made to the native functions of wasm_park. */
static uint32_t park_calls, noop_calls;

/* An import which has nothing to give to the guest yet: it stops the call
   and returns a value which the guest uses once it is resumed. */
static int32_t
park_wrapper(wasm_exec_env_t exec_env)
{
    park_calls++;
    wasm_runtime_set_instruction_count_limit(exec_env, 0);
    return 44;
}

static void
noop_wrapper(wasm_exec_env_t exec_env)
{
    noop_calls++;
}

/* Call the wasm function "count" from a native function. */
static int32_t
call_count_wrapper(wasm_exec_env_t exec_env, int32_t n)
{
    wasm_module_inst_t module_inst = wasm_runtime_get_module_inst(exec_env);
    wasm_function_inst_t func =
        wasm_runtime_lookup_function(module_inst, "count");
    uint32_t argv[1] = { (uint32_t)n };

    if (!wasm_runtime_call_wasm(exec_env, func, 1, argv))
        return -1;
    return (int32_t)argv[0];
}

static NativeSymbol native_symbols[] = {
    { "call_count", (void *)call_count_wrapper, "(i)i", NULL },
    { "park", (void *)park_wrapper, "()i", NULL },
    { "noop", (void *)noop_wrapper, "()", NULL },
};

class InstructionMeteringResumeTest : public testing::Test
{
  protected:
    virtual void SetUp()
    {
        memset(&init_args, 0, sizeof(RuntimeInitArgs));
        init_args.mem_alloc_type = get_mem_alloc_type();
        if (init_args.mem_alloc_type == Alloc_With_Pool) {
            init_args.mem_alloc_option.pool.heap_buf = global_heap_buf;
            init_args.mem_alloc_option.pool.heap_size = sizeof(global_heap_buf);
        }
        ASSERT_EQ(wasm_runtime_full_init(&init_args), true);
        ASSERT_TRUE(wasm_runtime_register_natives(
            "env", native_symbols,
            sizeof(native_symbols) / sizeof(native_symbols[0])));

        /* wasm_runtime_load() modifies the buffer, so load a copy. */
        const uint8_t *wasm_file = get_wasm_file(&wasm_size);
        ASSERT_LE(wasm_size, sizeof(wasm_buf));
        bh_memcpy_s(wasm_buf, sizeof(wasm_buf), wasm_file, wasm_size);
        module = wasm_runtime_load(wasm_buf, wasm_size, error_buf,
                                   sizeof(error_buf));
        ASSERT_NE(module, nullptr) << error_buf;
        module_inst = wasm_runtime_instantiate(module, 8192, 0, error_buf,
                                               sizeof(error_buf));
        ASSERT_NE(module_inst, nullptr) << error_buf;
        exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
        ASSERT_NE(exec_env, nullptr);
    }

    virtual void TearDown()
    {
        if (exec_env)
            wasm_runtime_destroy_exec_env(exec_env);
        if (module_inst)
            wasm_runtime_deinstantiate(module_inst);
        if (module)
            wasm_runtime_unload(module);
        wasm_runtime_destroy();
    }

    virtual mem_alloc_type_t get_mem_alloc_type() { return Alloc_With_Pool; }

    /* The module which is loaded for the tests. */
    virtual const uint8_t *get_wasm_file(uint32_t *size)
    {
        *size = sizeof(wasm_resume);
        return wasm_resume;
    }

    /* Call a function with the given limit, return false on a trap. */
    bool call(const char *name, uint32_t arg, int limit, uint32_t *argv)
    {
        wasm_function_inst_t func =
            wasm_runtime_lookup_function(module_inst, name);

        EXPECT_NE(func, nullptr) << name;
        argv[0] = arg;
        wasm_runtime_clear_exception(module_inst);
        wasm_runtime_set_instruction_count_limit(exec_env, limit);
        return wasm_runtime_call_wasm(exec_env, func, 1, argv);
    }

    /*
     * Call a function with the given limit, and resume it with the same
     * limit until it isn't suspended any more. Return false on a trap,
     * and the number of times the function was run in runs.
     */
    bool call_and_resume(const char *name, uint32_t arg, int limit,
                         uint32_t *argv, uint32_t *runs)
    {
        bool ok = call(name, arg, limit, argv);

        *runs = 1;
        while (!ok && wasm_runtime_can_resume_wasm(exec_env)) {
            EXPECT_TRUE(limit_exceeded());
            ok = wasm_runtime_resume_wasm(exec_env, 2, argv);
            (*runs)++;
        }
        return ok;
    }

    bool has_exception(const char *expected)
    {
        const char *exception = wasm_runtime_get_exception(module_inst);
        return exception && strstr(exception, expected);
    }

    bool limit_exceeded()
    {
        return has_exception("instruction limit exceeded");
    }

    static uint64_t to_u64(const uint32_t *argv)
    {
        uint64_t value;
        memcpy(&value, argv, sizeof(value));
        return value;
    }

  public:
    char global_heap_buf[512 * 1024];
    RuntimeInitArgs init_args;
    char error_buf[256];
    uint8_t wasm_buf[512];
    uint32_t wasm_size = 0;
    wasm_module_t module = nullptr;
    wasm_module_inst_t module_inst = nullptr;
    wasm_exec_env_t exec_env = nullptr;
};

TEST_F(InstructionMeteringResumeTest, completed_call_cannot_be_resumed)
{
    uint32_t argv[2] = { 0 };

    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    ASSERT_TRUE(call("count", 10, -1, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 10u);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
    EXPECT_TRUE(has_exception("no suspended call to resume"));
}

TEST_F(InstructionMeteringResumeTest, resume_runs_each_instruction_once)
{
    uint32_t argv[2] = { 0 }, cost, runs;

    /* With a budget of one instruction, each run executes one of them. */
    ASSERT_TRUE(call_and_resume("count", 100, 1, argv, &cost))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 100u);
    EXPECT_GT(cost, 100u);

    for (uint32_t limit : { 2u, 7u, 100u, cost - 1, cost, cost + 1 }) {
        argv[0] = 0;
        ASSERT_TRUE(call_and_resume("count", 100, (int)limit, argv, &runs))
            << wasm_runtime_get_exception(module_inst);
        EXPECT_EQ(argv[0], 100u) << "limit " << limit;
        EXPECT_EQ(runs, (cost + limit - 1) / limit) << "limit " << limit;
        EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
    }
}

TEST_F(InstructionMeteringResumeTest, resume_across_function_calls)
{
    uint32_t argv[2] = { 0 }, cost, runs;

    /* fib(15) keeps calling itself and returning, with an i64 result. */
    ASSERT_TRUE(call_and_resume("fib", 15, 1, argv, &cost))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(to_u64(argv), 610u);

    for (uint32_t limit : { 3u, 10u, 1000u }) {
        argv[0] = argv[1] = 0;
        ASSERT_TRUE(call_and_resume("fib", 15, (int)limit, argv, &runs))
            << wasm_runtime_get_exception(module_inst);
        EXPECT_EQ(to_u64(argv), 610u) << "limit " << limit;
        EXPECT_EQ(runs, (cost + limit - 1) / limit) << "limit " << limit;
    }
}

TEST_F(InstructionMeteringResumeTest, limit_can_be_changed_before_resuming)
{
    uint32_t argv[2] = { 0 };

    EXPECT_FALSE(call("count", 1000, 50, argv));
    EXPECT_TRUE(limit_exceeded());
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    /* Nothing is executed without any budget. */
    wasm_runtime_set_instruction_count_limit(exec_env, 0);
    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
    EXPECT_TRUE(limit_exceeded());
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1000u);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
}

TEST_F(InstructionMeteringResumeTest, failed_resume_ends_the_call)
{
    uint32_t argv[2] = { 0 }, runs;

    EXPECT_FALSE(call("fib", 15, 50, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    /* The i64 result of fib takes two cells. A resume which fails for
       another reason than the limit doesn't leave a call to resume, so
       that a loop on wasm_runtime_can_resume_wasm() ends. */
    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 1, argv));
    EXPECT_TRUE(has_exception("invalid argument count"));
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    /* The exec env can still be used. */
    ASSERT_TRUE(call_and_resume("fib", 15, 50, argv, &runs))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(to_u64(argv), 610u);
}

TEST_F(InstructionMeteringResumeTest, resume_does_not_hide_another_exception)
{
    uint32_t argv[2] = { 0 };

    EXPECT_FALSE(call("count", 1000, 50, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    /* e.g. the instance was terminated while the call was suspended */
    wasm_runtime_set_exception(module_inst, "terminated by user");
    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
    EXPECT_TRUE(has_exception("terminated by user"));
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
}

TEST_F(InstructionMeteringResumeTest, exception_can_be_cleared_before_resuming)
{
    uint32_t argv[2] = { 0 };

    EXPECT_FALSE(call("count", 1000, 50, argv));
    wasm_runtime_clear_exception(module_inst);
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1000u);
}

TEST_F(InstructionMeteringResumeTest, new_call_discards_suspended_call)
{
    uint32_t argv[2] = { 0 };

    /* The frames of the suspended calls would overflow the wasm stack if
       they weren't freed by the next call. */
    for (int i = 0; i < 10000; i++) {
        ASSERT_FALSE(call("fib", 15, 50, argv));
        ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    }

    ASSERT_TRUE(call("count", 10, -1, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 10u);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
    EXPECT_TRUE(has_exception("no suspended call to resume"));
}

TEST_F(InstructionMeteringResumeTest, trap_after_resume_ends_the_call)
{
    uint32_t argv[2] = { 0 }, runs;

    EXPECT_FALSE(call_and_resume("count_then_trap", 100, 30, argv, &runs));
    EXPECT_GT(runs, 1u);
    EXPECT_TRUE(has_exception("unreachable"));
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    /* The exec env can still be used. */
    ASSERT_TRUE(call_and_resume("fib", 15, 30, argv, &runs))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(to_u64(argv), 610u);
}

TEST_F(InstructionMeteringResumeTest, call_from_native_cannot_be_resumed)
{
    uint32_t argv[2] = { 0 };

    /* The native function which called "count" has returned when the
       limit is reported, there is nothing to resume. */
    EXPECT_FALSE(call("count_from_native", 1000, 50, argv));
    EXPECT_TRUE(limit_exceeded());
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    ASSERT_TRUE(call("count_from_native", 1000, -1, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1000u);
}

TEST_F(InstructionMeteringResumeTest, call_in_another_module_cannot_be_resumed)
{
    static uint8_t counter_buf[sizeof(wasm_counter)];
    static uint8_t user_buf[sizeof(wasm_counter_user)];
    wasm_module_t counter, user;
    wasm_module_inst_t user_inst;
    wasm_exec_env_t user_exec_env;
    wasm_function_inst_t func;
    uint32_t argv[2] = { 0 };

    bh_memcpy_s(counter_buf, sizeof(counter_buf), wasm_counter,
                sizeof(wasm_counter));
    counter = wasm_runtime_load(counter_buf, sizeof(counter_buf), error_buf,
                                sizeof(error_buf));
    ASSERT_NE(counter, nullptr) << error_buf;
    /* The registered module is unloaded when the runtime is destroyed. */
    ASSERT_TRUE(wasm_runtime_register_module("counter", counter, error_buf,
                                             sizeof(error_buf)))
        << error_buf;

    bh_memcpy_s(user_buf, sizeof(user_buf), wasm_counter_user,
                sizeof(wasm_counter_user));
    user = wasm_runtime_load(user_buf, sizeof(user_buf), error_buf,
                             sizeof(error_buf));
    ASSERT_NE(user, nullptr) << error_buf;
    user_inst =
        wasm_runtime_instantiate(user, 8192, 0, error_buf, sizeof(error_buf));
    ASSERT_NE(user_inst, nullptr) << error_buf;
    user_exec_env = wasm_runtime_create_exec_env(user_inst, 8192);
    ASSERT_NE(user_exec_env, nullptr);

    /* The function of the other module instance is run by another
       invocation of the interpreter, whether it is called by the host or
       by a wasm function: its frames can't be resumed in this instance. */
    for (const char *name : { "count_reexported", "count_in_counter" }) {
        func = wasm_runtime_lookup_function(user_inst, name);
        ASSERT_NE(func, nullptr) << name;

        argv[0] = 1000;
        wasm_runtime_clear_exception(user_inst);
        wasm_runtime_set_instruction_count_limit(user_exec_env, 50);
        /* Whether the limit is reached or not, there is no call to
           resume. */
        if (!wasm_runtime_call_wasm(user_exec_env, func, 1, argv)) {
            EXPECT_NE(strstr(wasm_runtime_get_exception(user_inst),
                             "instruction limit exceeded"),
                      nullptr)
                << name;
        }
        EXPECT_FALSE(wasm_runtime_can_resume_wasm(user_exec_env)) << name;
        EXPECT_FALSE(wasm_runtime_resume_wasm(user_exec_env, 2, argv)) << name;
    }

    wasm_runtime_destroy_exec_env(user_exec_env);
    wasm_runtime_deinstantiate(user_inst);
    wasm_runtime_unload(user);
}

TEST_F(InstructionMeteringResumeTest, resume_needs_the_instance_of_the_call)
{
    wasm_module_inst_t other_inst;
    wasm_function_inst_t func;
    uint32_t argv[2] = { 0 };

    other_inst =
        wasm_runtime_instantiate(module, 8192, 0, error_buf, sizeof(error_buf));
    ASSERT_NE(other_inst, nullptr) << error_buf;

    EXPECT_FALSE(call("count", 1000, 50, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    wasm_runtime_set_instruction_count_limit(exec_env, -1);

    /* The frames of the call refer to the first instance. */
    wasm_runtime_set_module_inst(exec_env, other_inst);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
    EXPECT_NE(strstr(wasm_runtime_get_exception(other_inst),
                     "no suspended call to resume"),
              nullptr);

    /* The call is kept for its instance. */
    wasm_runtime_set_module_inst(exec_env, module_inst);
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    EXPECT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1000u);

    /* A call made with another instance drops it. */
    EXPECT_FALSE(call("count", 1000, 50, argv));
    wasm_runtime_set_module_inst(exec_env, other_inst);
    wasm_runtime_clear_exception(other_inst);
    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    func = wasm_runtime_lookup_function(other_inst, "count");
    ASSERT_NE(func, nullptr);
    argv[0] = 10;
    EXPECT_TRUE(wasm_runtime_call_wasm(exec_env, func, 1, argv))
        << wasm_runtime_get_exception(other_inst);
    EXPECT_EQ(argv[0], 10u);
    wasm_runtime_set_module_inst(exec_env, module_inst);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    wasm_runtime_deinstantiate(other_inst);
}

class InstructionMeteringAllocatorTest : public InstructionMeteringResumeTest
{
  protected:
    const uint8_t *get_wasm_file(uint32_t *size) override
    {
        *size = sizeof(wasm_allocator);
        return wasm_allocator;
    }

    /* How many times the malloc and free functions of the module ran. */
    uint32_t allocator_calls()
    {
        uint32_t argv[2] = { 0 };

        EXPECT_TRUE(call("allocator_calls", 0, -1, argv))
            << wasm_runtime_get_exception(module_inst);
        return argv[0];
    }
};

TEST_F(InstructionMeteringAllocatorTest, module_allocator_is_not_reentered)
{
    uint32_t argv[2] = { 0 };
    uint64_t ptr;

    /* The call is suspended inside the malloc function of the module. */
    EXPECT_FALSE(call("alloc", 16, 20, argv));
    EXPECT_TRUE(limit_exceeded());
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    /* The runtime doesn't run malloc nor free again in the meantime, and
       the call can still be resumed. */
    EXPECT_EQ(wasm_runtime_module_malloc(module_inst, 16, nullptr), 0u);
    wasm_runtime_module_free(module_inst, 1024);
    EXPECT_TRUE(limit_exceeded());
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    ASSERT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1024u);

    /* They are called again once the call has completed. */
    ptr = wasm_runtime_module_malloc(module_inst, 16, nullptr);
    EXPECT_EQ(ptr, 1040u);
    wasm_runtime_module_free(module_inst, ptr);
    EXPECT_EQ(allocator_calls(), 3u);
}

TEST_F(InstructionMeteringAllocatorTest, module_allocator_after_discarded_call)
{
    wasm_exec_env_t other_exec_env;
    wasm_function_inst_t func;
    uint32_t argv[2] = { 16, 0 };

    /* Another call drops the suspended one. */
    EXPECT_FALSE(call("alloc", 16, 20, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    EXPECT_EQ(allocator_calls(), 1u);
    EXPECT_NE(wasm_runtime_module_malloc(module_inst, 16, nullptr), 0u);

    /* So does destroying the exec env of the suspended call. */
    other_exec_env = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(other_exec_env, nullptr);
    func = wasm_runtime_lookup_function(module_inst, "alloc");
    ASSERT_NE(func, nullptr);
    argv[0] = 16;
    wasm_runtime_set_instruction_count_limit(other_exec_env, 20);
    EXPECT_FALSE(wasm_runtime_call_wasm(other_exec_env, func, 1, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(other_exec_env));
    EXPECT_EQ(wasm_runtime_module_malloc(module_inst, 16, nullptr), 0u);
    wasm_runtime_destroy_exec_env(other_exec_env);

    wasm_runtime_clear_exception(module_inst);
    EXPECT_NE(wasm_runtime_module_malloc(module_inst, 16, nullptr), 0u);
}

TEST_F(InstructionMeteringAllocatorTest, call_made_by_runtime_is_not_suspended)
{
    /* The limit is reached in the malloc function while the runtime calls
       it: there is no call which the host could resume. */
    wasm_runtime_set_instruction_count_limit(exec_env, 20);
    EXPECT_EQ(
        wasm_runtime_module_malloc_internal(module_inst, exec_env, 16, nullptr),
        0u);
    EXPECT_TRUE(limit_exceeded());
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));

    wasm_runtime_clear_exception(module_inst);
    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_NE(
        wasm_runtime_module_malloc_internal(module_inst, exec_env, 16, nullptr),
        0u);
}

/* The system allocator lets the sanitizers see the use of the memory of a
   destroyed instance or exec env. */
class InstructionMeteringDestroyTest : public InstructionMeteringResumeTest
{
  protected:
    mem_alloc_type_t get_mem_alloc_type() override
    {
        return Alloc_With_System_Allocator;
    }

    /* Leave a call of the instance suspended in the exec env. */
    void suspend(wasm_exec_env_t env)
    {
        wasm_function_inst_t func =
            wasm_runtime_lookup_function(module_inst, "fib");
        uint32_t argv[2] = { 15, 0 };

        ASSERT_NE(func, nullptr);
        wasm_runtime_clear_exception(module_inst);
        wasm_runtime_set_instruction_count_limit(env, 50);
        ASSERT_FALSE(wasm_runtime_call_wasm(env, func, 1, argv));
        ASSERT_TRUE(wasm_runtime_can_resume_wasm(env));
    }

    void deinstantiate()
    {
        wasm_runtime_deinstantiate(module_inst);
        module_inst = nullptr;
    }

    void destroy_exec_env()
    {
        wasm_runtime_destroy_exec_env(exec_env);
        exec_env = nullptr;
    }
};

TEST_F(InstructionMeteringDestroyTest, exec_env_destroyed_before_instance)
{
    suspend(exec_env);
    destroy_exec_env();
    deinstantiate();
}

TEST_F(InstructionMeteringDestroyTest, instance_destroyed_before_exec_env)
{
    suspend(exec_env);
    deinstantiate();
    destroy_exec_env();
}

TEST_F(InstructionMeteringDestroyTest, instance_destroyed_before_exec_envs)
{
    wasm_exec_env_t other_exec_envs[2];

    suspend(exec_env);
    for (wasm_exec_env_t &env : other_exec_envs) {
        env = wasm_runtime_create_exec_env(module_inst, 8192);
        ASSERT_NE(env, nullptr);
        suspend(env);
    }

    /* Remove the one in the middle of the list first. */
    wasm_runtime_destroy_exec_env(other_exec_envs[0]);
    deinstantiate();
    wasm_runtime_destroy_exec_env(other_exec_envs[1]);
    destroy_exec_env();
}

TEST_F(InstructionMeteringDestroyTest, exec_env_outlives_its_instance)
{
    wasm_module_inst_t other_inst;
    wasm_function_inst_t func;
    uint32_t argv[2] = { 10, 0 };

    suspend(exec_env);
    deinstantiate();

    /* It can be used again with another instance. */
    other_inst =
        wasm_runtime_instantiate(module, 8192, 0, error_buf, sizeof(error_buf));
    ASSERT_NE(other_inst, nullptr) << error_buf;
    wasm_runtime_set_module_inst(exec_env, other_inst);
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
    /* With the thread manager, this also clears the termination flag which
       the exception left in the exec env. */
    wasm_runtime_clear_exception(other_inst);

    func = wasm_runtime_lookup_function(other_inst, "count");
    ASSERT_NE(func, nullptr);
    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_TRUE(wasm_runtime_call_wasm(exec_env, func, 1, argv))
        << wasm_runtime_get_exception(other_inst);
    EXPECT_EQ(argv[0], 10u);

    destroy_exec_env();
    wasm_runtime_deinstantiate(other_inst);
}

TEST_F(InstructionMeteringDestroyTest, singleton_exec_env_with_suspended_call)
{
    wasm_exec_env_t singleton =
        wasm_runtime_get_exec_env_singleton(module_inst);

    ASSERT_NE(singleton, nullptr);
    suspend(singleton);
    suspend(exec_env);
    /* The runtime destroys the singleton with the instance. */
    deinstantiate();
    destroy_exec_env();
}

class InstructionMeteringImportTest : public InstructionMeteringResumeTest
{
  protected:
    virtual void SetUp() override
    {
        park_calls = noop_calls = 0;
        InstructionMeteringResumeTest::SetUp();
    }

    const uint8_t *get_wasm_file(uint32_t *size) override
    {
        *size = sizeof(wasm_park);
        return wasm_park;
    }

    /* The global which the guest sets with the result of the import, as
       its first instruction after it. */
    int32_t guest_result()
    {
        wasm_global_inst_t global;

        if (!wasm_runtime_get_export_global_inst(module_inst, "result",
                                                 &global)) {
            ADD_FAILURE() << "no result global";
            return -1;
        }
        return *(int32_t *)global.global_data;
    }

    /* The import of the function sets the limit to 0. */
    void check_stop_after_import(const char *name)
    {
        uint32_t argv[2] = { 0 };

        EXPECT_FALSE(call(name, 0, -1, argv));
        EXPECT_TRUE(limit_exceeded());
        ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
        EXPECT_EQ(park_calls, 1u);
        EXPECT_EQ(guest_result(), 0);

        /* The limit set by the import still applies. */
        EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, 2, argv));
        EXPECT_TRUE(limit_exceeded());
        ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
        EXPECT_EQ(guest_result(), 0);

        wasm_runtime_set_instruction_count_limit(exec_env, 1000);
        ASSERT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
            << wasm_runtime_get_exception(module_inst);
        EXPECT_EQ(argv[0], 45u);
        EXPECT_EQ(guest_result(), 44);
        EXPECT_EQ(park_calls, 1u);
    }
};

TEST_F(InstructionMeteringImportTest, stop_after_import_with_call)
{
    check_stop_after_import("park_call");
}

TEST_F(InstructionMeteringImportTest, stop_after_import_with_call_indirect)
{
    check_stop_after_import("park_call_indirect");
}

TEST_F(InstructionMeteringImportTest, stop_after_import_with_return_call)
{
    check_stop_after_import("park_return_call");
}

TEST_F(InstructionMeteringImportTest, import_keeps_the_budget_left)
{
    uint32_t argv[2] = { 0 };

    /* The loop is much longer than the budget, which an import which
       doesn't set the limit mustn't refill. */
    EXPECT_FALSE(call("noop_loop", 100000, 1000, argv));
    EXPECT_TRUE(limit_exceeded());
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    EXPECT_GT(noop_calls, 0u);
    EXPECT_LT(noop_calls, 1000u);

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    ASSERT_TRUE(wasm_runtime_resume_wasm(exec_env, 2, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 100000u);
    EXPECT_EQ(noop_calls, 100000u);
}

/* The result conversion allocates a buffer, which the leak sanitizer only
   sees with the system allocator. */
class InstructionMeteringExternrefTest : public InstructionMeteringResumeTest
{
  protected:
    static const uint32_t ref_cells = sizeof(uintptr_t) / sizeof(uint32_t);

    mem_alloc_type_t get_mem_alloc_type() override
    {
        return Alloc_With_System_Allocator;
    }

    const uint8_t *get_wasm_file(uint32_t *size) override
    {
        *size = sizeof(wasm_externref);
        return wasm_externref;
    }

    /* Call count_then_echo(ref, 100) and let it reach the limit. */
    void suspend(void *ref, uint32_t *argv)
    {
        wasm_function_inst_t func =
            wasm_runtime_lookup_function(module_inst, "count_then_echo");
        uintptr_t value = (uintptr_t)ref;

        ASSERT_NE(func, nullptr);
        memcpy(argv, &value, sizeof(value));
        argv[ref_cells] = 100;
        wasm_runtime_clear_exception(module_inst);
        wasm_runtime_set_instruction_count_limit(exec_env, 20);
        ASSERT_FALSE(
            wasm_runtime_call_wasm(exec_env, func, ref_cells + 1, argv));
        ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));
    }
};

TEST_F(InstructionMeteringExternrefTest, resume_converts_externref_result)
{
    static int object;
    uint32_t argv[3] = { 0 }, runs = 0;
    uintptr_t result = 0;
    bool ok = false;

    suspend(&object, argv);
    /* The buffer of the resume doesn't have to hold the arguments. */
    memset(argv, 0, sizeof(argv));
    while (!ok && wasm_runtime_can_resume_wasm(exec_env)) {
        ok = wasm_runtime_resume_wasm(exec_env, ref_cells, argv);
        runs++;
    }
    ASSERT_TRUE(ok) << wasm_runtime_get_exception(module_inst);
    EXPECT_GT(runs, 1u);
    memcpy(&result, argv, sizeof(result));
    EXPECT_EQ(result, (uintptr_t)&object);
}

TEST_F(InstructionMeteringExternrefTest, too_small_buffer_for_externref_result)
{
    static int object;
    uint32_t argv[3] = { 0 };

    suspend(&object, argv);
    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    EXPECT_FALSE(wasm_runtime_resume_wasm(exec_env, ref_cells - 1, argv));
    EXPECT_TRUE(has_exception("invalid argument count"));
    EXPECT_FALSE(wasm_runtime_can_resume_wasm(exec_env));
}
