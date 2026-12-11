/*
 * Copyright (C) 2026 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "test_helper.h"
#include "gtest/gtest.h"
#include "wasm_export.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

/* CMakeLists.txt selects ".aot" for the aot mode. */
#ifndef ALLOC_WITH_USAGE_FIXTURE_EXT
#define ALLOC_WITH_USAGE_FIXTURE_EXT ".wasm"
#endif

namespace {

constexpr uint32_t page_size = 64 * 1024;
/* The largest page-aligned size that the callbacks can receive. */
constexpr uint32_t below_four_gib_size = 65535u * page_size;

/* The allocator does not back a linear memory above this size: it records the
   requested size and returns a small block. The cases do not access such a
   memory beyond its first block. */
constexpr unsigned int largest_backed_size = 16 * 1024 * 1024;
constexpr unsigned int placeholder_size = 64;

struct AllocatorState {
    uint32_t linear_malloc_calls = 0;
    uint32_t linear_realloc_calls = 0;
    unsigned int linear_size = 0;
};

AllocatorState g_allocator;

void *
usage_malloc(mem_alloc_usage_t usage, unsigned int size)
{
    if (usage == Alloc_For_LinearMemory) {
        g_allocator.linear_malloc_calls++;
        g_allocator.linear_size = size;
        if (size > largest_backed_size)
            size = placeholder_size;
    }
    return calloc(1, size == 0 ? 1 : size);
}

void *
usage_realloc(mem_alloc_usage_t usage, bool full_size_mmaped, void *ptr,
              unsigned int size)
{
    (void)full_size_mmaped;
    if (usage == Alloc_For_LinearMemory) {
        g_allocator.linear_realloc_calls++;
        g_allocator.linear_size = size;
        if (size > largest_backed_size)
            return ptr;
    }
    return realloc(ptr, size == 0 ? 1 : size);
}

void
usage_free(mem_alloc_usage_t usage, void *ptr)
{
    (void)usage;
    free(ptr);
}

struct Guest {
    explicit Guest(const std::string &name)
    {
        std::ifstream file(get_test_binary_dir() + "/" + name
                               + ALLOC_WITH_USAGE_FIXTURE_EXT,
                           std::ios::binary);
        binary.assign(std::istreambuf_iterator<char>(file),
                      std::istreambuf_iterator<char>());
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

TEST_F(AllocWithUsageSizeTest, instantiates_and_grows_a_small_memory)
{
    Guest guest("grow");
    ASSERT_TRUE(guest.instantiate()) << guest.error;
    EXPECT_EQ(g_allocator.linear_malloc_calls, 1u);
    EXPECT_EQ(g_allocator.linear_size, page_size);

    ASSERT_TRUE(guest.call("store32", { 0, 0x12345678u }));

    uint32_t result = 0;
    ASSERT_TRUE(guest.call("grow", { 1 }, &result));
    EXPECT_EQ(result, 1u);
    EXPECT_EQ(g_allocator.linear_realloc_calls, 1u);
    EXPECT_EQ(g_allocator.linear_size, 2 * page_size);

    ASSERT_TRUE(guest.call("store32", { page_size, 0x9abcdef0u }));
    ASSERT_TRUE(guest.call("load32", { page_size }, &result));
    EXPECT_EQ(result, 0x9abcdef0u);
    ASSERT_TRUE(guest.call("load32", { 0 }, &result));
    EXPECT_EQ(result, 0x12345678u);
}

TEST_F(AllocWithUsageSizeTest, accepts_initial_size_below_four_gib)
{
    Guest guest("initial_below_four_gib");
    ASSERT_TRUE(guest.instantiate()) << guest.error;
    EXPECT_EQ(g_allocator.linear_malloc_calls, 1u);
    EXPECT_EQ(g_allocator.linear_size, below_four_gib_size);
}

TEST_F(AllocWithUsageSizeTest, accepts_growth_to_below_four_gib)
{
    Guest guest("grow");
    ASSERT_TRUE(guest.instantiate()) << guest.error;

    uint32_t result = 0;
    ASSERT_TRUE(guest.call("grow", { 65534 }, &result));
    EXPECT_EQ(result, 1u);
    EXPECT_EQ(g_allocator.linear_realloc_calls, 1u);
    EXPECT_EQ(g_allocator.linear_size, below_four_gib_size);
}

TEST_F(AllocWithUsageSizeTest, rejects_initial_four_gib_without_allocating)
{
    Guest guest("initial_four_gib");
    ASSERT_NE(guest.module, nullptr) << guest.error;
    EXPECT_FALSE(guest.instantiate());
    EXPECT_NE(std::string(guest.error).find("allocate linear memory failed"),
              std::string::npos)
        << guest.error;
    EXPECT_EQ(g_allocator.linear_malloc_calls, 0u);
}

TEST_F(AllocWithUsageSizeTest, rejects_growth_to_four_gib_without_reallocating)
{
    Guest guest("grow");
    ASSERT_TRUE(guest.instantiate()) << guest.error;

    ASSERT_TRUE(guest.call("store32", { 0, 0x12345678u }));

    uint32_t result = 0;
    ASSERT_TRUE(guest.call("grow", { 65535 }, &result));
    EXPECT_EQ(result, UINT32_MAX);
    EXPECT_EQ(g_allocator.linear_realloc_calls, 0u);

    ASSERT_TRUE(guest.call("load32", { 0 }, &result));
    EXPECT_EQ(result, 0x12345678u);
}

} // namespace
