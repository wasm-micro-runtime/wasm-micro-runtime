/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "gtest/gtest.h"
#include "wasm_export.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

struct AllocatorState {
    size_t linear_malloc_calls = 0;
    size_t linear_realloc_calls = 0;
    bool linear_zero_size_seen = false;
};

AllocatorState g_allocator;

void *
usage_malloc(mem_alloc_usage_t usage, unsigned int size)
{
    if (usage == Alloc_For_LinearMemory) {
        g_allocator.linear_malloc_calls++;
        if (size == 0)
            g_allocator.linear_zero_size_seen = true;
    }
    return calloc(1, size == 0 ? 1u : static_cast<size_t>(size));
}

void *
usage_realloc(mem_alloc_usage_t usage, bool full_size_mmaped, void *ptr,
              unsigned int size)
{
    (void)full_size_mmaped;
    if (usage == Alloc_For_LinearMemory) {
        g_allocator.linear_realloc_calls++;
        if (size == 0)
            g_allocator.linear_zero_size_seen = true;
    }
    return realloc(ptr, size == 0 ? 1u : static_cast<size_t>(size));
}

void
usage_free(mem_alloc_usage_t usage, void *ptr)
{
    (void)usage;
    free(ptr);
}

/*
 * (module
 *   (memory (export "memory") 65536 65536)
 *   (func (export "store32") (param i32 i32)
 *     (i32.store (local.get 0) (local.get 1))))
 */
static const std::vector<uint8_t> four_gib_init_module = {
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x06, 0x01,
    0x60, 0x02, 0x7f, 0x7f, 0x00, 0x03, 0x02, 0x01, 0x00, 0x05, 0x08,
    0x01, 0x01, 0x80, 0x80, 0x04, 0x80, 0x80, 0x04, 0x07, 0x14, 0x02,
    0x06, 0x6d, 0x65, 0x6d, 0x6f, 0x72, 0x79, 0x02, 0x00, 0x07, 0x73,
    0x74, 0x6f, 0x72, 0x65, 0x33, 0x32, 0x00, 0x00, 0x0a, 0x0b, 0x01,
    0x09, 0x00, 0x20, 0x00, 0x20, 0x01, 0x36, 0x02, 0x00, 0x0b
};

/*
 * (module
 *   (memory (export "memory") 1 65536)
 *   (func (export "grow") (param i32) (result i32) (memory.grow (local.get 0)))
 *   (func (export "load32") (param i32) (result i32) (i32.load (local.get 0)))
 *   (func (export "store32") (param i32 i32)
 *     (i32.store (local.get 0) (local.get 1))))
 */
static const std::vector<uint8_t> grow_to_four_gib_module = {
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, 0x01, 0x0b, 0x02, 0x60,
    0x01, 0x7f, 0x01, 0x7f, 0x60, 0x02, 0x7f, 0x7f, 0x00, 0x03, 0x04, 0x03,
    0x00, 0x00, 0x01, 0x05, 0x06, 0x01, 0x01, 0x01, 0x80, 0x80, 0x04, 0x07,
    0x24, 0x04, 0x06, 0x6d, 0x65, 0x6d, 0x6f, 0x72, 0x79, 0x02, 0x00, 0x04,
    0x67, 0x72, 0x6f, 0x77, 0x00, 0x00, 0x06, 0x6c, 0x6f, 0x61, 0x64, 0x33,
    0x32, 0x00, 0x01, 0x07, 0x73, 0x74, 0x6f, 0x72, 0x65, 0x33, 0x32, 0x00,
    0x02, 0x0a, 0x1a, 0x03, 0x06, 0x00, 0x20, 0x00, 0x40, 0x00, 0x0b, 0x07,
    0x00, 0x20, 0x00, 0x28, 0x02, 0x00, 0x0b, 0x09, 0x00, 0x20, 0x00, 0x20,
    0x01, 0x36, 0x02, 0x00, 0x0b
};

struct Guest {
    explicit Guest(const std::vector<uint8_t> &bytes)
      : binary(bytes)
    {
        module = wasm_runtime_load(binary.data(),
                                   static_cast<uint32_t>(binary.size()), error,
                                   sizeof(error));
    }

    ~Guest()
    {
        if (environment)
            wasm_runtime_destroy_exec_env(environment);
        if (instance)
            wasm_runtime_deinstantiate(instance);
        if (module)
            wasm_runtime_unload(module);
    }

    bool instantiate()
    {
        if (!module)
            return false;
        instance =
            wasm_runtime_instantiate(module, 8192, 0, error, sizeof(error));
        if (!instance)
            return false;
        environment = wasm_runtime_create_exec_env(instance, 8192);
        return environment != nullptr;
    }

    bool call(const char *name, std::initializer_list<uint32_t> inputs,
              uint32_t *result = nullptr)
    {
        auto function = wasm_runtime_lookup_function(instance, name);
        if (!function)
            return false;

        uint32_t arguments[4] = {};
        uint32_t count = static_cast<uint32_t>(inputs.size());
        std::copy(inputs.begin(), inputs.end(), arguments);
        if (!wasm_runtime_call_wasm(environment, function, count, arguments))
            return false;
        if (result)
            *result = arguments[0];
        return true;
    }

    std::vector<uint8_t> binary;
    char error[128] = {};
    wasm_module_t module = nullptr;
    wasm_module_inst_t instance = nullptr;
    wasm_exec_env_t environment = nullptr;
};

class AllocWithUsageSizeTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        g_allocator = AllocatorState();

        RuntimeInitArgs init_args = {};
        init_args.mem_alloc_type = Alloc_With_Allocator;
        init_args.mem_alloc_option.allocator.malloc_func =
            reinterpret_cast<void *>(usage_malloc);
        init_args.mem_alloc_option.allocator.realloc_func =
            reinterpret_cast<void *>(usage_realloc);
        init_args.mem_alloc_option.allocator.free_func =
            reinterpret_cast<void *>(usage_free);

        ASSERT_TRUE(wasm_runtime_full_init(&init_args));
    }

    void TearDown() override { wasm_runtime_destroy(); }
};

TEST_F(AllocWithUsageSizeTest, rejects_initial_four_gib_without_allocating)
{
    Guest guest(four_gib_init_module);
    ASSERT_NE(guest.module, nullptr) << guest.error;
    EXPECT_FALSE(guest.instantiate());
    EXPECT_EQ(g_allocator.linear_malloc_calls, 0u);
    EXPECT_FALSE(g_allocator.linear_zero_size_seen);
}

TEST_F(AllocWithUsageSizeTest, rejects_growth_to_four_gib_without_reallocating)
{
    Guest guest(grow_to_four_gib_module);
    ASSERT_TRUE(guest.instantiate()) << guest.error;
    EXPECT_EQ(g_allocator.linear_malloc_calls, 1u);

    ASSERT_TRUE(guest.call("store32", { 0, 0x12345678u }));

    uint32_t result = 0;
    ASSERT_TRUE(guest.call("grow", { 65535 }, &result));
    EXPECT_EQ(result, UINT32_MAX);
    EXPECT_EQ(g_allocator.linear_realloc_calls, 0u);
    EXPECT_FALSE(g_allocator.linear_zero_size_seen);

    ASSERT_TRUE(guest.call("load32", { 0 }, &result));
    EXPECT_EQ(result, 0x12345678u);
}

} // namespace
