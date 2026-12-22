/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "gtest/gtest.h"
#include "wasm_runtime_common.h"
#include "gc_export.h"
#include "bh_platform.h"

/*
 * (module
 *   (type $box (struct (field (mut i32))))
 *   (func $count (param $n i32)
 *     (local $i i32)
 *     (loop $top
 *       (local.set $i (i32.add (local.get $i) (i32.const 1)))
 *       (br_if $top (i32.lt_u (local.get $i) (local.get $n)))))
 *   (func (export "count_then_read")
 *     (param $box (ref null $box)) (param $n i32) (result i32)
 *     (call $count (local.get $n))
 *     (struct.get $box 0 (local.get $box))))
 */
static const uint8_t wasm_gc[] = {
    0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x10, 0x03, 0x5F,
    0x01, 0x7F, 0x01, 0x60, 0x01, 0x7F, 0x00, 0x60, 0x02, 0x63, 0x00, 0x7F,
    0x01, 0x7F, 0x03, 0x03, 0x02, 0x01, 0x02, 0x07, 0x13, 0x01, 0x0F, 0x63,
    0x6F, 0x75, 0x6E, 0x74, 0x5F, 0x74, 0x68, 0x65, 0x6E, 0x5F, 0x72, 0x65,
    0x61, 0x64, 0x00, 0x01, 0x0A, 0x24, 0x02, 0x15, 0x01, 0x01, 0x7F, 0x03,
    0x40, 0x20, 0x01, 0x41, 0x01, 0x6A, 0x21, 0x01, 0x20, 0x01, 0x20, 0x00,
    0x49, 0x0D, 0x00, 0x0B, 0x0B, 0x0C, 0x00, 0x20, 0x01, 0x10, 0x00, 0x20,
    0x00, 0xFB, 0x02, 0x00, 0x00, 0x0B
};

static void
count_finalized(const wasm_obj_t obj, void *data)
{
    (*(uint32_t *)data)++;
}

class InstructionMeteringGCTest : public testing::Test
{
  protected:
    static const uint32_t ref_cells = sizeof(uintptr_t) / sizeof(uint32_t);

    virtual void SetUp()
    {
        RuntimeInitArgs init_args;

        finalized = 0;
        memset(&init_args, 0, sizeof(RuntimeInitArgs));
        init_args.mem_alloc_type = Alloc_With_System_Allocator;
        ASSERT_EQ(wasm_runtime_full_init(&init_args), true);

        /* wasm_runtime_load() modifies the buffer, so load a copy. */
        bh_memcpy_s(wasm_buf, sizeof(wasm_buf), wasm_gc, sizeof(wasm_gc));
        module = wasm_runtime_load(wasm_buf, sizeof(wasm_gc), error_buf,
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

    wasm_struct_obj_t new_box(int32_t content)
    {
        return new_box(exec_env, content);
    }

    wasm_struct_obj_t new_box(wasm_exec_env_t env, int32_t content)
    {
        wasm_struct_obj_t box = wasm_struct_obj_new_with_typeidx(env, 0);
        wasm_value_t value;

        if (box) {
            value.i32 = content;
            wasm_struct_obj_set_field(box, 0, &value);
        }
        return box;
    }

    /* Allocate far more than the size of the GC heap, so that it is
       reclaimed several times. */
    void allocate_garbage() { allocate_garbage(exec_env); }

    void allocate_garbage(wasm_exec_env_t env)
    {
        for (int i = 0; i < 100000; i++)
            ASSERT_NE(new_box(env, -1), nullptr);
    }

    /* An object can outlive the test body: its finalizer runs in TearDown
       when the instance is destroyed. Keep the counter in the fixture so
       that the finalizer always writes to a live object. */
    uint32_t finalized = 0;

    uint8_t wasm_buf[sizeof(wasm_gc)];
    char error_buf[256];
    wasm_module_t module = nullptr;
    wasm_module_inst_t module_inst = nullptr;
    wasm_exec_env_t exec_env = nullptr;
};

TEST_F(InstructionMeteringGCTest, suspended_frames_are_gc_roots)
{
    wasm_function_inst_t func;
    wasm_struct_obj_t box;
    uint32_t argv[3] = { 0 };
    uintptr_t ref;

    func = wasm_runtime_lookup_function(module_inst, "count_then_read");
    ASSERT_NE(func, nullptr);
    box = new_box(1234);
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(wasm_obj_set_gc_finalizer(exec_env, (wasm_obj_t)box,
                                          count_finalized, &finalized));

    /* The call stops in the callee, while only the frame of the caller
       refers to the object. */
    ref = (uintptr_t)box;
    memcpy(argv, &ref, sizeof(ref));
    argv[ref_cells] = 1000;
    wasm_runtime_set_instruction_count_limit(exec_env, 100);
    ASSERT_FALSE(wasm_runtime_call_wasm(exec_env, func, ref_cells + 1, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    allocate_garbage();
    EXPECT_EQ(finalized, 0u);

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    ASSERT_TRUE(wasm_runtime_resume_wasm(exec_env, 1, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1234u);

    /* Nothing refers to the object once the call has returned. */
    allocate_garbage();
    EXPECT_EQ(finalized, 1u);
}

TEST_F(InstructionMeteringGCTest,
       frames_suspended_in_an_older_exec_env_are_gc_roots)
{
    wasm_function_inst_t func;
    wasm_struct_obj_t box;
    wasm_exec_env_t newer;
    uint32_t argv[3] = { 0 };
    uintptr_t ref;

    func = wasm_runtime_lookup_function(module_inst, "count_then_read");
    ASSERT_NE(func, nullptr);
    box = new_box(1234);
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(wasm_obj_set_gc_finalizer(exec_env, (wasm_obj_t)box,
                                          count_finalized, &finalized));

    ref = (uintptr_t)box;
    memcpy(argv, &ref, sizeof(ref));
    argv[ref_cells] = 1000;
    wasm_runtime_set_instruction_count_limit(exec_env, 100);
    ASSERT_FALSE(wasm_runtime_call_wasm(exec_env, func, ref_cells + 1, argv));
    ASSERT_TRUE(wasm_runtime_can_resume_wasm(exec_env));

    /* The heap scans the exec env created last, which holds no frame. */
    newer = wasm_runtime_create_exec_env(module_inst, 8192);
    ASSERT_NE(newer, nullptr);
    allocate_garbage(newer);
    EXPECT_EQ(finalized, 0u);

    wasm_runtime_set_instruction_count_limit(exec_env, -1);
    /* EXPECT, not ASSERT: newer must be destroyed if the resume fails. */
    EXPECT_TRUE(wasm_runtime_resume_wasm(exec_env, 1, argv))
        << wasm_runtime_get_exception(module_inst);
    EXPECT_EQ(argv[0], 1234u);
    wasm_runtime_destroy_exec_env(newer);
}
