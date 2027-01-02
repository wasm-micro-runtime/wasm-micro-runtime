/*
 * Copyright (C) 2019 Intel Corporation. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <atomic>
#include <chrono>
#include <thread>

#include "thread_test_common.h"
#include "wasm_shared_memory.h"

static const int32 NUM_WAITERS = 3;
static std::atomic<int32> num_waiting;

extern "C" {
int
__real_os_cond_reltimedwait(korp_cond *cond, korp_mutex *mutex,
                            uint64 useconds);

/* memory.atomic.wait32 gets here with the shared memory lock held and its wait
   node in the wait list. Count each waiting thread once, it calls this again
   every second */
int
__wrap_os_cond_reltimedwait(korp_cond *cond, korp_mutex *mutex, uint64 useconds)
{
    static thread_local bool counted = false;

    if (mutex == &g_shared_memory_lock && !counted) {
        counted = true;
        num_waiting++;
    }
    return __real_os_cond_reltimedwait(cond, mutex, useconds);
}
}

class AtomicNotifyTest : public ThreadModuleFixture
{
  protected:
    void SetUp() override
    {
        ThreadModuleFixture::SetUp();
        num_waiting = 0;
        ASSERT_TRUE(Instantiate("atomic_notify"));

        /* Start each waiter after the previous one is in the wait list */
        for (int32 i = 0; i < NUM_WAITERS; i++) {
            ASSERT_GE(CallI32("spawn", { (uint32)i }), 0);
            ASSERT_TRUE(Poll([&] { return num_waiting == i + 1; }));
        }
    }

    /* Poll for up to 5 seconds */
    template<typename Condition>
    bool Poll(Condition condition)
    {
        for (int i = 0; i < 5000 && !condition(); i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return condition();
    }

    /* The wait result of the waiter, -1 if it doesn't wake up */
    int32 WaitResult(int32 waiter)
    {
        int32 result = -1;
        Poll([&] {
            result = CallI32("result", { (uint32)waiter });
            return result != -1;
        });
        return result;
    }

    /* The waiters whose wait has returned */
    std::vector<int32> Woken()
    {
        std::vector<int32> woken;
        for (int32 i = 0; i < NUM_WAITERS; i++) {
            if (CallI32("result", { (uint32)i }) != -1)
                woken.push_back(i);
        }
        return woken;
    }
};

TEST_F(AtomicNotifyTest, WakesLongestWaitingThreadFirst)
{
    std::vector<int32> expected;

    for (int32 i = 0; i < NUM_WAITERS; i++) {
        expected.push_back(i);
        EXPECT_EQ(CallI32("notify", { 1 }), 1);
        Poll([&] { return Woken().size() == expected.size(); });
        EXPECT_EQ(Woken(), expected);
    }
}

TEST_F(AtomicNotifyTest, CountsEachWaitingThreadOnce)
{
    /* Notify in a tight loop, so that woken threads are likely to be still in
       the wait list at the next notify */
    EXPECT_EQ(CallI32("notify_one_by_one", { NUM_WAITERS + 1 }), NUM_WAITERS);
    for (int32 i = 0; i < NUM_WAITERS; i++)
        EXPECT_EQ(WaitResult(i), 0);
}

TEST_F(AtomicNotifyTest, NotifiesUpToCountThreads)
{
    EXPECT_EQ(CallI32("notify", { 0 }), 0);
    EXPECT_EQ(CallI32("notify", { 2 }), 2);
    EXPECT_EQ(CallI32("notify", { UINT32_MAX }), NUM_WAITERS - 2);
    EXPECT_EQ(CallI32("notify", { UINT32_MAX }), 0);
    for (int32 i = 0; i < NUM_WAITERS; i++)
        EXPECT_EQ(WaitResult(i), 0);
}
