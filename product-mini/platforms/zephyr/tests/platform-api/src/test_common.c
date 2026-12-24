/*
 * Copyright (C) 2026 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <zephyr/kernel.h>

#include "test_common.h"
#include "platform_api_vmcore.h"
#include "zephyr_sync_pool.h"
#include "zephyr_thread_pool.h"

WAMR_ZEPHYR_THREAD_POOL_DEFINE(wamr_test_threads, WAMR_TEST_THREAD_COUNT,
                               WAMR_TEST_THREAD_STACK_SIZE);
WAMR_ZEPHYR_THREAD_POOL_DEFINE(wamr_replacement_threads, 1,
                               WAMR_TEST_THREAD_STACK_SIZE);
WAMR_ZEPHYR_SYNC_POOL_DEFINE(wamr_test_sync, 8, 4);
WAMR_ZEPHYR_SYNC_POOL_DEFINE(wamr_replacement_sync, 1, 1);
static ZTEST_BMEM uint8_t test_pool[TEST_POOL_SIZE] __aligned(8);
static k_tid_t thread_pool_test_owner;

#define SYNC_POOL_PREPARE_THREAD_STACK_SIZE 1024U
#define NATIVE_SELF_THREAD_STACK_SIZE 1024U

static k_tid_t sync_pool_test_owner;

struct concurrent_sync_pool_prepare_context {
    const wamr_zephyr_sync_pool_t *pool;
    int result;
};

static struct concurrent_sync_pool_prepare_context concurrent_prepare_ctx[2];
static struct k_thread concurrent_prepare_threads[2];
static struct k_thread native_self_thread;
K_THREAD_STACK_DEFINE(concurrent_prepare_stack_0,
                      SYNC_POOL_PREPARE_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(concurrent_prepare_stack_1,
                      SYNC_POOL_PREPARE_THREAD_STACK_SIZE);
K_THREAD_STACK_DEFINE(native_self_thread_stack, NATIVE_SELF_THREAD_STACK_SIZE);

static void
record_native_self(void *arg1, void *arg2, void *arg3)
{
    korp_tid *result = arg1;
    korp_tid *repeated = arg2;

    ARG_UNUSED(arg3);
    *result = os_self_thread();
    *repeated = os_self_thread();
}

static void *
unused_worker(void *arg)
{
    return arg;
}

/* Worker management is only available while the runtime is initialized. */
static bool
worker_management_rejected(void)
{
    korp_tid worker = NULL;
    korp_tid self = os_self_thread();

    return os_thread_create(&worker, unused_worker, NULL,
                            WAMR_TEST_THREAD_STACK_SIZE)
               == BHT_ERROR
           && worker == NULL && os_thread_join(self, NULL) == BHT_ERROR
           && os_thread_detach(self) == BHT_ERROR;
}

static int
run_native_self_thread(korp_tid *result, korp_tid *repeated, k_tid_t *native)
{
    k_tid_t tid;

    *result = NULL;
    *repeated = NULL;
    tid = k_thread_create(&native_self_thread, native_self_thread_stack,
                          K_THREAD_STACK_SIZEOF(native_self_thread_stack),
                          record_native_self, result, repeated, NULL, 5, 0,
                          K_NO_WAIT);
    *native = tid;
    if (tid == NULL) {
        return BHT_ERROR;
    }
    return k_thread_join(tid, K_SECONDS(1)) == 0 ? BHT_OK : BHT_ERROR;
}

/* Only the first binding validates native storage. A rejection after that
 * could just mean the descriptor differs from the one already published. */
static void
check_worker_storage(k_tid_t owner)
{
    wamr_zephyr_thread_pool_t pool = wamr_test_threads;

    pool.threads = NULL;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "null thread storage accepted");
    pool = wamr_test_threads;
    pool.stacks = NULL;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "null stack storage accepted");
    pool = wamr_test_threads;
    pool.thread_count = BH_ZEPHYR_THREAD_POOL_MAX_THREADS + 1U;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "oversized pool accepted");
    pool = wamr_test_threads;
    pool.stack_stride = pool.stack_size - 1U;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "short stack stride accepted");

#if defined(CONFIG_USERSPACE)
    pool = wamr_test_threads;
    pool.thread_count = 1U;
    pool.stack_stride++;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "incorrect registered stack stride accepted");
    if (K_THREAD_STACK_RESERVED != 0U) {
        pool.stack_stride = wamr_test_threads.stack_stride;
        pool.stack_size = pool.stack_stride - K_THREAD_STACK_RESERVED + 1U;
        zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                      "stack capacity exceeded");
    }

    /* Ordinary heap storage is not a registered thread or thread stack. */
    pool = wamr_test_threads;
    pool.thread_count = 1U;
    pool.threads = (struct k_thread *)test_pool;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "unregistered thread accepted");
    pool.threads = wamr_test_threads.threads;
    pool.stacks = (k_thread_stack_t *)test_pool;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&pool, owner), BHT_ERROR,
                  "unregistered stack accepted");

    /* A suspended native thread still owns both its object and its stack. */
    korp_tid first, repeated;
    k_tid_t busy = k_thread_create(
        &native_self_thread, native_self_thread_stack,
        K_THREAD_STACK_SIZEOF(native_self_thread_stack), record_native_self,
        &first, &repeated, NULL, 5, 0, K_FOREVER);
    zassert_not_null(busy);
    pool.threads = busy;
    pool.stacks = wamr_test_threads.stacks;
    int busy_thread = wamr_zephyr_thread_pool_prepare(&pool, owner);
    pool.threads = wamr_test_threads.threads;
    pool.stacks = native_self_thread_stack;
    pool.stack_stride = sizeof(native_self_thread_stack);
    pool.stack_size = K_THREAD_STACK_SIZEOF(native_self_thread_stack);
    int busy_stack = wamr_zephyr_thread_pool_prepare(&pool, owner);
    k_thread_start(busy);
    int joined = k_thread_join(busy, K_SECONDS(1));
    if (joined != 0) {
        k_thread_abort(busy);
    }
    zassert_equal(joined, 0);
    zassert_equal(busy_thread, BHT_ERROR, "live thread object accepted");
    zassert_equal(busy_stack, BHT_ERROR, "live thread stack accepted");
    zassert_equal_ptr(first, (korp_tid)busy);
    zassert_equal_ptr(repeated, first);

    /* Its old k_tid_t is still registered, but no longer a valid root. */
    zassert_equal(wamr_zephyr_thread_pool_prepare(&wamr_test_threads, busy),
                  BHT_ERROR, "exited worker pool owner accepted");
    zassert_equal(wamr_zephyr_sync_pool_prepare(&wamr_test_sync, busy),
                  BHT_ERROR, "exited sync pool owner accepted");
#endif
}

#if defined(CONFIG_USERSPACE)
static void
check_unprepared_sync_pool(void)
{
    korp_mutex mutex = NULL;
    korp_cond cond = NULL;

    /* Platform init can succeed before sync storage is provisioned, but
     * allocating a mutex or condition must fail without publishing a handle. */
    zassert_equal(bh_platform_init(), BHT_OK);
    int mutex_rc = os_mutex_init(&mutex);
    int cond_rc = os_cond_init(&cond);
    bh_platform_destroy();
    zassert_equal(mutex_rc, BHT_ERROR);
    zassert_equal(cond_rc, BHT_ERROR);
    zassert_is_null(mutex);
    zassert_is_null(cond);
}
#endif

int
wamr_test_thread_pool_prepare(void)
{
    return wamr_zephyr_thread_pool_prepare(&wamr_test_threads,
                                           thread_pool_test_owner);
}

void *
wamr_test_thread_pool_setup(void)
{
    /* Suite setup runs on the persistent Ztest runner; individual case threads
     * are recreated and inherit the runner's object permissions.
     */
    if (thread_pool_test_owner == NULL) {
        thread_pool_test_owner = k_current_get();
        check_worker_storage(thread_pool_test_owner);
#if defined(CONFIG_USERSPACE)
        check_unprepared_sync_pool();
#endif
    }
    zassert_equal(thread_pool_test_owner, k_current_get(),
                  "pool owner must stay alive across suites");
#if defined(CONFIG_USERSPACE)
    zassert_equal(wamr_test_sync_pool_prepare(), BHT_OK,
                  "sync pool setup failed before allocator initialization");
#endif
    zassert_equal(wamr_test_thread_pool_prepare(), BHT_OK,
                  "stable-owner thread pool setup failed");
    return NULL;
}

int
wamr_test_sync_pool_prepare(void)
{
    return wamr_zephyr_sync_pool_prepare(&wamr_test_sync, k_current_get());
}

struct k_mutex *
wamr_test_sync_mutex(void)
{
    return &wamr_test_sync.mutexes[0];
}

struct k_condvar *
wamr_test_sync_condvar(void)
{
    return &wamr_test_sync.condvars[0];
}

static bool
init_test_runtime(void)
{
    RuntimeInitArgs args = { 0 };

    memset(test_pool, 0xA5, sizeof(test_pool));
    args.mem_alloc_type = Alloc_With_Pool;
    args.mem_alloc_option.pool.heap_buf = test_pool;
    args.mem_alloc_option.pool.heap_size = sizeof(test_pool);
    return wasm_runtime_full_init(&args);
}

void
pool_before(void *fixture)
{
    ARG_UNUSED(fixture);
    zassert_equal(wamr_test_thread_pool_prepare(), BHT_OK,
                  "thread pool preparation failed");
    zassert_true(init_test_runtime(), "pool init failed");
}

void
pool_after(void *fixture)
{
    ARG_UNUSED(fixture);
    wasm_runtime_destroy();
}

ZTEST_SUITE(platform_thread_pool, NULL, wamr_test_thread_pool_setup, NULL, NULL,
            NULL);

#if defined(CONFIG_WAMR_TEST_USER_MODE)
struct owner_probe {
    bool sync;
    bool initially_allowed;
    const char *unexpected_match;
    bool allowed_after_rejection;
    int accepted;
    bool allowed_after_success;
};

/* A second provisioner may know the original storage addresses but have
 * different build-time limits. Only an exact match may grant owner access. */
static const char *
check_pool_limits(bool sync, k_tid_t owner)
{
    if (sync) {
        wamr_zephyr_sync_pool_t pool = wamr_test_sync;
        if (wamr_zephyr_sync_pool_prepare(&wamr_replacement_sync, owner)
            != BHT_ERROR) {
            return "sync storage";
        }
        pool.mutex_count--;
        if (wamr_zephyr_sync_pool_prepare(&pool, owner) != BHT_ERROR) {
            return "mutex capacity";
        }
        pool = wamr_test_sync;
        pool.condvar_count--;
        if (wamr_zephyr_sync_pool_prepare(&pool, owner) != BHT_ERROR) {
            return "condition capacity";
        }
        pool.condvars = NULL;
        pool.condvar_count = 0;
        if (wamr_zephyr_sync_pool_prepare(&pool, owner) != BHT_ERROR) {
            return "mutex-only configuration";
        }
    }
    else {
        wamr_zephyr_thread_pool_t pool = wamr_test_threads;
        if (wamr_zephyr_thread_pool_prepare(&wamr_replacement_threads, owner)
            != BHT_ERROR) {
            return "worker storage";
        }
        pool.thread_count--;
        if (wamr_zephyr_thread_pool_prepare(&pool, owner) != BHT_ERROR) {
            return "worker capacity";
        }
        pool = wamr_test_threads;
        pool.stack_size /= 2U;
        if (wamr_zephyr_thread_pool_prepare(&pool, owner) != BHT_ERROR) {
            return "worker stack size";
        }
    }
    return NULL;
}

static void
probe_owner_grants(void *arg, void *unused1, void *unused2)
{
    struct owner_probe *probe = arg;
    k_tid_t owner = thread_pool_test_owner;

    ARG_UNUSED(unused1);
    ARG_UNUSED(unused2);
    /* The owner is a known live thread. Query access from a provisioner
     * created without K_INHERIT_PERMS, not from the privileged test runner. */
    probe->initially_allowed = k_object_is_valid(owner, K_OBJ_THREAD);
    probe->unexpected_match = check_pool_limits(probe->sync, owner);
    probe->allowed_after_rejection = k_object_is_valid(owner, K_OBJ_THREAD);
    probe->accepted =
        probe->sync ? wamr_zephyr_sync_pool_prepare(&wamr_test_sync, owner)
                    : wamr_test_thread_pool_prepare();
    probe->allowed_after_success = k_object_is_valid(owner, K_OBJ_THREAD);
}
#endif

ZTEST(platform_thread_pool, test_only_successful_prepare_grants_owner_access)
{
#if defined(CONFIG_WAMR_TEST_USER_MODE)
    for (int sync = 0; sync <= 1; ++sync) {
        struct owner_probe probe = { .sync = sync };
        k_tid_t tid = k_thread_create(
            &native_self_thread, native_self_thread_stack,
            K_THREAD_STACK_SIZEOF(native_self_thread_stack), probe_owner_grants,
            &probe, NULL, NULL, 5, 0, K_NO_WAIT);
        int joined = k_thread_join(tid, K_SECONDS(1));
        if (joined != 0) {
            k_thread_abort(tid);
        }
        zassert_equal(joined, 0);
        zassert_false(probe.initially_allowed);
        zassert_is_null(probe.unexpected_match, "accepted a change to %s",
                        probe.unexpected_match);
        zassert_false(probe.allowed_after_rejection,
                      "%s replacement granted owner access",
                      sync ? "sync" : "thread");
        zassert_equal(probe.accepted, BHT_OK);
        zassert_true(probe.allowed_after_success);
    }
#else
    ztest_test_skip();
#endif
}

ZTEST(platform_thread_pool, test_prepare_validates_and_preserves_pool)
{
    wamr_zephyr_thread_pool_t malformed = wamr_test_threads;

    zassert_equal(wamr_zephyr_thread_pool_prepare(NULL, k_current_get()),
                  BHT_ERROR, "null pool was accepted");
    zassert_equal(wamr_zephyr_thread_pool_prepare(&wamr_test_threads, NULL),
                  BHT_ERROR, "null target was accepted");

    malformed.thread_count = 0U;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "empty pool was accepted");

    malformed = wamr_test_threads;
    malformed.stack_size = 0U;
    zassert_equal(wamr_zephyr_thread_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "zero-sized stack was accepted");

    zassert_equal(wamr_test_thread_pool_prepare(), BHT_OK,
                  "initial pool preparation failed");
    zassert_equal(wamr_test_thread_pool_prepare(), BHT_OK,
                  "identical pool preparation failed");
    zassert_equal(wamr_zephyr_thread_pool_prepare(&wamr_replacement_threads,
                                                  thread_pool_test_owner),
                  BHT_ERROR, "active pool was replaced");

    zassert_true(init_test_runtime(),
                 "runtime initialization after pool preparation failed");
    wasm_runtime_destroy();
}

/* Native Zephyr callers that WAMR did not create are identified by their own
 * k_tid_t: before initialization, while the runtime is live and after it is
 * destroyed. Such identities are never accepted as WAMR workers.
 */
ZTEST(platform_thread_pool, test_self_thread_identifies_native_callers)
{
    korp_tid self = (korp_tid)k_current_get();
    korp_tid preinit_identity = os_self_thread();
    bool preinit_rejected;
    bool destroyed_rejected;
    korp_tid native_identity = NULL;
    korp_tid native_repeated = NULL;
    korp_tid live_identity = NULL;
    korp_tid destroyed_identity;
    k_tid_t native_tid = NULL;
    int native_result = BHT_ERROR;
    int native_join = BHT_OK;
    int native_detach = BHT_OK;
    int self_join = BHT_OK;
    int self_detach = BHT_OK;
    bool runtime_initialized;

    zassert_equal(wamr_test_thread_pool_prepare(), BHT_OK,
                  "thread pool preparation failed");
    /* A prepared pool alone does not enable worker management. */
    preinit_rejected = worker_management_rejected();
    runtime_initialized = init_test_runtime();
    if (runtime_initialized) {
        live_identity = os_self_thread();
        native_result = run_native_self_thread(&native_identity,
                                               &native_repeated, &native_tid);
        native_join = os_thread_join(native_identity, NULL);
        native_detach = os_thread_detach(native_identity);
        self_join = os_thread_join(live_identity, NULL);
        self_detach = os_thread_detach(live_identity);
        wasm_runtime_destroy();
    }
    destroyed_identity = os_self_thread();
    destroyed_rejected = worker_management_rejected();

    zassert_true(runtime_initialized, "runtime initialization failed");
    zassert_true(preinit_rejected,
                 "worker management was available before runtime init");
    zassert_true(destroyed_rejected,
                 "worker management was available after runtime destroy");
    zassert_equal(native_result, BHT_OK,
                  "native Zephyr thread did not complete");
    zassert_equal_ptr(preinit_identity, self,
                      "pre-init caller is not identified by its k_tid_t");
    zassert_equal_ptr(live_identity, self,
                      "initializer identity changed during runtime use");
    zassert_equal_ptr(destroyed_identity, self,
                      "post-destroy caller is not identified by its k_tid_t");
    zassert_equal_ptr(native_identity, (korp_tid)native_tid,
                      "native caller is not identified by its k_tid_t");
    zassert_equal_ptr(native_repeated, native_identity,
                      "native caller identity is not stable");
    zassert_not_equal(native_identity, self,
                      "distinct native callers share an identity");
    zassert_equal(native_join, BHT_ERROR,
                  "native caller identity was accepted by worker join");
    zassert_equal(native_detach, BHT_ERROR,
                  "native caller identity was accepted by worker detach");
    zassert_equal(self_join, BHT_ERROR,
                  "initializer identity was accepted by worker join");
    zassert_equal(self_detach, BHT_ERROR,
                  "initializer identity was accepted by worker detach");
}

static void
concurrent_sync_pool_prepare(void *arg1, void *arg2, void *arg3)
{
    struct concurrent_sync_pool_prepare_context *context = arg1;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    context->result =
        wamr_zephyr_sync_pool_prepare(context->pool, sync_pool_test_owner);
}

static void
run_concurrent_sync_pool_prepare(const wamr_zephyr_sync_pool_t *pool)
{
    k_tid_t first;
    k_tid_t second;

    memset(concurrent_prepare_ctx, 0, sizeof(concurrent_prepare_ctx));
    concurrent_prepare_ctx[0].pool = pool;
    concurrent_prepare_ctx[1].pool = pool;
    first = k_thread_create(
        &concurrent_prepare_threads[0], concurrent_prepare_stack_0,
        K_THREAD_STACK_SIZEOF(concurrent_prepare_stack_0),
        concurrent_sync_pool_prepare, &concurrent_prepare_ctx[0], NULL, NULL, 5,
        0, K_FOREVER);
    second = k_thread_create(
        &concurrent_prepare_threads[1], concurrent_prepare_stack_1,
        K_THREAD_STACK_SIZEOF(concurrent_prepare_stack_1),
        concurrent_sync_pool_prepare, &concurrent_prepare_ctx[1], NULL, NULL, 5,
        0, K_FOREVER);
    zassert_not_null(first, "first concurrent prepare thread creation failed");
    zassert_not_null(second,
                     "second concurrent prepare thread creation failed");
    k_thread_start(first);
    k_thread_start(second);
    zassert_equal(k_thread_join(first, K_SECONDS(1)), 0,
                  "first concurrent prepare thread did not join");
    zassert_equal(k_thread_join(second, K_SECONDS(1)), 0,
                  "second concurrent prepare thread did not join");
}

static void *
sync_pool_setup(void)
{
    /* Prepare on the persistent runner, including when concurrent cases run
     * before the descriptor-validation case.
     */
    sync_pool_test_owner = k_current_get();
#if defined(CONFIG_USERSPACE)
    return wamr_test_thread_pool_setup();
#else
    zassert_equal(wamr_test_sync_pool_prepare(), BHT_OK,
                  "sync pool setup failed");
    return NULL;
#endif
}

ZTEST_SUITE(platform_sync_pool, NULL, sync_pool_setup, NULL, NULL, NULL);

ZTEST(platform_sync_pool, test_prepare_validates_and_preserves_sync_pool)
{
    wamr_zephyr_sync_pool_t malformed = wamr_test_sync;
    bool runtime_initialized;

    zassert_equal(wamr_zephyr_sync_pool_prepare(NULL, k_current_get()),
                  BHT_ERROR, "null sync pool was accepted");
    zassert_equal(wamr_zephyr_sync_pool_prepare(&wamr_test_sync, NULL),
                  BHT_ERROR, "null sync pool owner was accepted");

    malformed.management_lock = NULL;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "null management lock was accepted");

    malformed = wamr_test_sync;
    malformed.mutexes = NULL;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "null mutex array was accepted");

    malformed = wamr_test_sync;
    malformed.condvars = NULL;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "null condvar array was accepted");

    malformed = wamr_test_sync;
    malformed.mutex_count = 0U;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "zero-sized mutex pool was accepted");

    malformed = wamr_test_sync;
    malformed.condvar_count = 0U;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "condition storage with zero count was accepted");

    malformed = wamr_test_sync;
    malformed.mutex_count = BH_ZEPHYR_MUTEX_POOL_COUNT + 1U;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "oversized mutex pool was accepted");

    malformed = wamr_test_sync;
    malformed.condvar_count = BH_ZEPHYR_COND_POOL_COUNT + 1U;
    zassert_equal(wamr_zephyr_sync_pool_prepare(&malformed, k_current_get()),
                  BHT_ERROR, "oversized condvar pool was accepted");

    malformed = wamr_test_sync;
    malformed.management_lock = &wamr_test_sync.mutexes[1];
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "management lock aliased the mutex array");

    malformed = wamr_test_sync;
    malformed.management_lock = (struct k_mutex *)&wamr_test_sync.condvars[1];
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "management lock aliased the condition array");

    malformed = wamr_test_sync;
    malformed.mutex_count = 1U;
    malformed.condvars = (struct k_condvar *)wamr_test_sync.mutexes;
    malformed.condvar_count = 1U;
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "overlapping mutex and condition arrays were accepted");

    malformed = wamr_test_sync;
    malformed.management_lock =
        (struct k_mutex *)(UINTPTR_MAX - sizeof(struct k_mutex) + 2U);
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "overflowing management-lock range was accepted");

    malformed = wamr_test_sync;
    malformed.mutexes =
        (struct k_mutex *)(UINTPTR_MAX - sizeof(struct k_mutex) + 2U);
    malformed.mutex_count = 1U;
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "overflowing mutex range was accepted");

    malformed = wamr_test_sync;
    malformed.condvars =
        (struct k_condvar *)(UINTPTR_MAX - sizeof(struct k_condvar) + 2U);
    malformed.condvar_count = 1U;
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&malformed, sync_pool_test_owner),
        BHT_ERROR, "overflowing condition range was accepted");

    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&wamr_test_sync, sync_pool_test_owner),
        BHT_OK, "initial sync pool preparation failed");
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&wamr_test_sync, sync_pool_test_owner),
        BHT_OK, "identical sync pool preparation failed");
    zassert_equal(wamr_zephyr_sync_pool_prepare(&wamr_replacement_sync,
                                                sync_pool_test_owner),
                  BHT_ERROR, "active sync pool was replaced");

    runtime_initialized = init_test_runtime();
    if (runtime_initialized) {
        wasm_runtime_destroy();
    }
    zassert_true(runtime_initialized,
                 "runtime initialization after sync pool preparation failed");
}

ZTEST(platform_sync_pool,
      test_concurrent_prepare_is_idempotent_and_rejects_replacement)
{
    run_concurrent_sync_pool_prepare(&wamr_test_sync);
    zassert_equal(concurrent_prepare_ctx[0].result, BHT_OK,
                  "first concurrent identical prepare failed");
    zassert_equal(concurrent_prepare_ctx[1].result, BHT_OK,
                  "second concurrent identical prepare failed");

    run_concurrent_sync_pool_prepare(&wamr_replacement_sync);
    zassert_equal(concurrent_prepare_ctx[0].result, BHT_ERROR,
                  "first concurrent replacement was accepted");
    zassert_equal(concurrent_prepare_ctx[1].result, BHT_ERROR,
                  "second concurrent replacement was accepted");
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&wamr_test_sync, sync_pool_test_owner),
        BHT_OK, "rejected replacement changed the prepared pool");
}

WAMR_CONTEXT_TEST(platform_sync_pool, test_prepare_rejects_user_context)
{
#if defined(CONFIG_WAMR_TEST_USER_MODE)
    zassert_equal(wamr_test_sync_pool_prepare(), BHT_ERROR,
                  "user context prepared the sync pool");
#else
    ztest_test_skip();
#endif
}
