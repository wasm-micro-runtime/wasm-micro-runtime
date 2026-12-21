/*
 * Copyright (C) 2026 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "test_helper.h"
#include "gtest/gtest.h"

#include "bh_atomic.h"

#include <thread>
#include <vector>

#if defined(__clang__) || defined(__GNUC__)

/* Without this, the runtime falls back to operations which are not atomic, and
 * growing a shared memory takes the same lock twice. */
TEST(bh_atomic_test_suite, uses_compiler_builtins)
{
    EXPECT_EQ(1, BH_ATOMIC_64_IS_ATOMIC);
    EXPECT_EQ(1, BH_ATOMIC_32_IS_ATOMIC);
    EXPECT_EQ(1, BH_ATOMIC_16_IS_ATOMIC);
}

TEST(bh_atomic_test_suite, concurrent_fetch_add)
{
    const uint32 thread_count = 4;
    const uint32 iterations = 100000;
    bh_atomic_32_t counter = 0;
    std::vector<std::thread> threads;

    for (uint32 i = 0; i < thread_count; i++) {
        threads.emplace_back([&counter] {
            for (uint32 j = 0; j < iterations; j++) {
                BH_ATOMIC_32_FETCH_ADD(counter, 1);
            }
        });
    }
    for (auto &thread : threads) {
        thread.join();
    }

    EXPECT_EQ(thread_count * iterations, BH_ATOMIC_32_LOAD(counter));
}

#endif
