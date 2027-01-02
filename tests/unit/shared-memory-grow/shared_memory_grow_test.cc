/*
 * Copyright (C) 2027 WAMR Community.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "gtest/gtest.h"
#include "test_helper.h"
#include "wasm_export.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace {

class SharedMemoryGrowTest : public testing::Test
{
  protected:
    void SetUp() override
    {
        ASSERT_TRUE(wasm_runtime_init());

        std::string path = get_test_binary_dir() + "/shared_memory_grow.wasm";
        std::ifstream ifs(path, std::ios::binary);
        ASSERT_TRUE(ifs.is_open()) << "cannot open " << path;
        wasm_bytes_.assign(std::istreambuf_iterator<char>(ifs),
                           std::istreambuf_iterator<char>());
        ASSERT_FALSE(wasm_bytes_.empty());

        char err[128] = { 0 };
        module_ = wasm_runtime_load(wasm_bytes_.data(),
                                    static_cast<uint32_t>(wasm_bytes_.size()),
                                    err, sizeof(err));
        ASSERT_NE(module_, nullptr) << err;
    }

    void TearDown() override
    {
        if (module_) {
            wasm_runtime_unload(module_);
            module_ = nullptr;
        }
        wasm_runtime_destroy();
    }

    wasm_module_inst_t Instantiate()
    {
        char err[128] = { 0 };
        wasm_module_inst_t inst =
            wasm_runtime_instantiate(module_, 64 * 1024, 0, err, sizeof(err));
        EXPECT_NE(inst, nullptr) << err;
        return inst;
    }

    static int32_t CallExport(wasm_module_inst_t inst, const char *name,
                              uint32_t argc, uint32_t arg)
    {
        wasm_exec_env_t env = wasm_runtime_create_exec_env(inst, 64 * 1024);
        wasm_function_inst_t func = wasm_runtime_lookup_function(inst, name);
        uint32_t args[1] = { arg };
        EXPECT_NE(env, nullptr);
        EXPECT_NE(func, nullptr);
        if (!env || !func)
            return -2;
        bool ok = wasm_runtime_call_wasm(env, func, argc, args);
        EXPECT_TRUE(ok);
        wasm_runtime_destroy_exec_env(env);
        return ok ? static_cast<int32_t>(args[0]) : -2;
    }

    void CheckConcurrentGrow(uint32_t delta, int trials, int32_t expect_min,
                             int32_t expect_max, int32_t expect_size)
    {
        for (int i = 0; i < trials; i++) {
            wasm_module_inst_t inst = Instantiate();
            ASSERT_NE(inst, nullptr);

            std::atomic<int> ready(0);
            int32_t res_a = -2, res_b = -2;

            auto worker = [&](int32_t &out) {
                ASSERT_TRUE(wasm_runtime_init_thread_env());
                ready.fetch_add(1, std::memory_order_acq_rel);
                while (ready.load(std::memory_order_acquire) < 2) {
                }
                out = CallExport(inst, "grow", 1, delta);
                wasm_runtime_destroy_thread_env();
            };

            std::thread ta(worker, std::ref(res_a));
            std::thread tb(worker, std::ref(res_b));
            ta.join();
            tb.join();

            int32_t final_size = CallExport(inst, "size", 0, 0);
            wasm_runtime_deinstantiate(inst);

            ASSERT_EQ(std::min(res_a, res_b), expect_min)
                << "trial " << i << ": results were " << res_a << " and "
                << res_b;
            ASSERT_EQ(std::max(res_a, res_b), expect_max)
                << "trial " << i << ": results were " << res_a << " and "
                << res_b;
            ASSERT_EQ(final_size, expect_size) << "trial " << i;
        }
    }

    std::vector<uint8_t> wasm_bytes_;
    wasm_module_t module_ = nullptr;
};

TEST_F(SharedMemoryGrowTest, ConcurrentGrowReturnsDistinctOldSizes)
{
    CheckConcurrentGrow(1, 500, 1, 2, 3);
}

TEST_F(SharedMemoryGrowTest, ConcurrentGrowAtLimitOneSucceedsOneFails)
{
    CheckConcurrentGrow(2, 200, -1, 1, 3);
}

TEST_F(SharedMemoryGrowTest, GrowByZeroAndFailureBoundaries)
{
    wasm_module_inst_t inst = Instantiate();
    ASSERT_NE(inst, nullptr);

    EXPECT_EQ(CallExport(inst, "grow", 1, 0), 1);
    EXPECT_EQ(CallExport(inst, "size", 0, 0), 1);

    EXPECT_EQ(CallExport(inst, "grow", 1, 2), 1);
    EXPECT_EQ(CallExport(inst, "size", 0, 0), 3);

    EXPECT_EQ(CallExport(inst, "grow", 1, 0), 3);
    EXPECT_EQ(CallExport(inst, "grow", 1, 1), -1);
    EXPECT_EQ(CallExport(inst, "grow", 1, UINT32_MAX), -1);
    EXPECT_EQ(CallExport(inst, "size", 0, 0), 3);

    wasm_runtime_deinstantiate(inst);
}

} // namespace
