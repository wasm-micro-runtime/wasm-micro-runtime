/*
 * Copyright (C) 2026 Intel Corporation.  All rights reserved.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include <stdint.h>
#include <string.h>

#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

#include "platform_api_extension.h"
#include "platform_api_vmcore.h"
#include "runtime_fixture.h"
#include "runtime_peers.h"
#include "wasm_fixtures.h"
#include "zephyr_sync_pool.h"
#include "zephyr_thread_pool.h"

#define USER_WORKER_STACK_SIZE 8192U
#define USER_WORKER_PRIORITY 5
#define USER_WORKER_TIMEOUT K_SECONDS(1)
#define SMALL_POOL_SIZE 1024U
#define FIXTURE_ACCESS_TOKEN 0x57414d52U
#define RESTART_CHILD_STACK_SIZE 2048U
#define RESTART_CHILD_TIMEOUT K_MSEC(500)
#define RUNTIME_RESTART_ITERATIONS 4U

struct runtime_restart_result {
    korp_tid child;
    korp_tid child_identity;
    k_tid_t child_native_identity;
    void *return_value;
    int native_join_result;
    int join_result;
    bool child_was_user;
};

struct runtime_user_mode_fixture {
    k_thread_entry_t worker_entry;
    bool worker_was_user;
    bool workflow_succeeded;
    bool negative_observed;
    bool diagnostic_present;
    bool small_pool_initialized;
    bool recovery_succeeded;
    uint32_t result;
    uint32_t run_count;
    uint32_t access_token;
    struct runtime_restart_result restart;
    char diagnostic[WAMR_TEST_ERROR_SIZE];
};

extern struct k_mem_partition z_libc_partition;
extern struct k_mem_partition ztest_mem_partition;

K_APPMEM_PARTITION_DEFINE(wamr_partition);

static struct k_mem_domain wamr_domain;
static struct k_thread runtime_worker;
K_THREAD_STACK_DEFINE(runtime_worker_stack, USER_WORKER_STACK_SIZE);
static k_tid_t runtime_worker_tid;
static struct k_sem worker_command;
static struct k_sem worker_done;
WAMR_ZEPHYR_SYNC_POOL_DEFINE(runtime_sync, 16, 8);
/* A single slot makes every subsequent cycle exercise native storage reuse. */
WAMR_ZEPHYR_THREAD_POOL_DEFINE(runtime_threads, 1, RESTART_CHILD_STACK_SIZE);

K_APP_BMEM(wamr_partition) static struct loaded_runtime user_runtime;
K_APP_BMEM(wamr_partition)
static uint8_t small_pool[SMALL_POOL_SIZE] __aligned(8);
ZTEST_DMEM static struct runtime_user_mode_fixture user_results = { 0 };

static bool
run_add_lifecycle(uint32_t *result)
{
    char error[WAMR_TEST_ERROR_SIZE] = { 0 };

    return wamr_test_run_add_copy(
        &user_runtime.runtime, user_runtime.pool, sizeof(user_runtime.pool),
        wasm_add, sizeof(wasm_add), result, error, sizeof(error));
}

static void
complete_worker(struct runtime_user_mode_fixture *results)
{
    results->worker_was_user = k_is_user_context();
    k_sem_give(&worker_done);
}

static void *
restart_child(void *arg)
{
    struct runtime_restart_result *restart = arg;

    restart->child_was_user = k_is_user_context();
    restart->child_native_identity = k_current_get();
    restart->child_identity = os_self_thread();
    return restart;
}

static void
restart_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    struct runtime_restart_result *restart = &results->restart;
    k_tid_t native_child = &runtime_threads_thread_objects[0];
    bool started;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    memset(restart, 0, sizeof(*restart));
    restart->join_result = BHT_ERROR;
    results->workflow_succeeded = false;
    started = wamr_test_runtime_start_copy(
        &user_runtime.runtime, user_runtime.pool, sizeof(user_runtime.pool),
        wasm_add, sizeof(wasm_add), results->diagnostic,
        sizeof(results->diagnostic));
    if (!started) {
        complete_worker(results);
        return;
    }
    if (wamr_test_runtime_call_add(&user_runtime.runtime, &results->result)
        && os_thread_create_with_prio(&restart->child, restart_child, restart,
                                      RESTART_CHILD_STACK_SIZE,
                                      USER_WORKER_PRIORITY)
               == BHT_OK) {
        restart->native_join_result =
            k_thread_join(native_child, RESTART_CHILD_TIMEOUT);
        if (restart->native_join_result != 0) {
            k_thread_abort(native_child);
        }
        /* os_thread_join() has no timeout. Never enter it until native
         * termination is proven, including after a failed bounded wait.
         */
        if (k_thread_join(native_child, K_NO_WAIT) == 0) {
            restart->join_result =
                os_thread_join(restart->child, &restart->return_value);
        }
        if (restart->join_result != BHT_OK) {
            /* Keep the runtime heap alive while worker metadata owns it. */
            complete_worker(results);
            return;
        }
        results->workflow_succeeded = restart->native_join_result == 0;
    }
    wamr_test_runtime_stop(&user_runtime.runtime);
    complete_worker(results);
}

static void
valid_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    results->workflow_succeeded = run_add_lifecycle(&results->result);
    complete_worker(results);
}

static void
valid_recovery_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    uint32_t result = 0U;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    results->recovery_succeeded = run_add_lifecycle(&result) && result == 42U;
    complete_worker(results);
}

static void
twice_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    uint32_t result = 0U;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    if (run_add_lifecycle(&result) && result == 42U) {
        results->run_count++;
    }
    result = 0U;
    if (run_add_lifecycle(&result) && result == 42U) {
        results->run_count++;
    }
    results->workflow_succeeded = results->run_count == 2U;
    complete_worker(results);
}

static void
fixture_access_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    results->access_token = FIXTURE_ACCESS_TOKEN;
    complete_worker(results);
}

static void
malformed_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    char error[WAMR_TEST_ERROR_SIZE] = { 0 };
    bool started = wamr_test_runtime_start_copy(
        &user_runtime.runtime, user_runtime.pool, sizeof(user_runtime.pool),
        malformed_wasm, sizeof(malformed_wasm), error, sizeof(error));

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    if (started) {
        wamr_test_runtime_stop(&user_runtime.runtime);
    }
    results->negative_observed = !started;
    results->diagnostic_present = error[0] != '\0';
    memcpy(results->diagnostic, error, sizeof(results->diagnostic));
    complete_worker(results);
}

static void
small_pool_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    struct wamr_test_runtime small_runtime = { 0 };
    char error[WAMR_TEST_ERROR_SIZE] = { 0 };
    bool started;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    started = wamr_test_runtime_start_copy(
        &small_runtime, small_pool, sizeof(small_pool), wasm_add,
        sizeof(wasm_add), error, sizeof(error));
    results->negative_observed = !started;
    results->small_pool_initialized = !started && error[0] != '\0';
    if (started) {
        wamr_test_runtime_stop(&small_runtime);
    }
    memcpy(results->diagnostic, error, sizeof(results->diagnostic));
    results->diagnostic_present = error[0] != '\0';
    complete_worker(results);
}

static void
missing_export_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;
    char error[WAMR_TEST_ERROR_SIZE] = { 0 };
    wasm_function_inst_t missing = NULL;
    bool exception_set = false;
    bool started = wamr_test_runtime_start_copy(
        &user_runtime.runtime, user_runtime.pool, sizeof(user_runtime.pool),
        wasm_add, sizeof(wasm_add), error, sizeof(error));

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    if (started) {
        missing = wasm_runtime_lookup_function(user_runtime.runtime.instance,
                                               "missing");
        exception_set =
            wasm_runtime_get_exception(user_runtime.runtime.instance) != NULL;
        wamr_test_runtime_stop(&user_runtime.runtime);
    }
    results->negative_observed = started && missing == NULL && !exception_set;
    memcpy(results->diagnostic, error, sizeof(results->diagnostic));
    results->diagnostic_present = error[0] != '\0';
    complete_worker(results);
}

static void
runtime_user_worker(void *arg1, void *arg2, void *arg3)
{
    struct runtime_user_mode_fixture *results = arg1;

    ARG_UNUSED(arg2);
    ARG_UNUSED(arg3);
    while (true) {
        k_sem_take(&worker_command, K_FOREVER);
        if (results->worker_entry == NULL) {
            return;
        }
        results->worker_entry(results, NULL, NULL);
    }
}

static void
run_user_worker(struct runtime_user_mode_fixture *results,
                k_thread_entry_t entry)
{
    int completion_result;

    results->worker_entry = entry;
    k_sem_give(&worker_command);
    completion_result = k_sem_take(&worker_done, USER_WORKER_TIMEOUT);

    zassert_equal(completion_result, 0,
                  "user worker did not signal completion");
    zassert_true(results->worker_was_user,
                 "runtime worker did not execute in user mode");
}

/* Everything an application grants a user thread it created itself before
 * that thread uses WAMR.
 */
static void
runtime_peer_grant(k_tid_t tid)
{
    zassert_equal(k_mem_domain_add_thread(&wamr_domain, tid), 0,
                  "adding peer to domain failed");
    k_object_access_grant(&runtime_sync_management_lock, tid);
    for (size_t i = 0U; i < ARRAY_SIZE(runtime_sync_mutex_objects); i++) {
        k_object_access_grant(&runtime_sync_mutex_objects[i], tid);
    }
    for (size_t i = 0U; i < ARRAY_SIZE(runtime_sync_condvar_objects); i++) {
        k_object_access_grant(&runtime_sync_condvar_objects[i], tid);
    }
}

static void *
runtime_user_mode_setup(void)
{
    struct k_mem_partition *partitions[] = {
        &wamr_partition,
        &z_libc_partition,
        &ztest_mem_partition,
    };

    zassert_equal(
        k_mem_domain_init(&wamr_domain, ARRAY_SIZE(partitions), partitions), 0,
        "WAMR memory domain initialization failed");
    k_sem_init(&worker_command, 0, 1);
    k_sem_init(&worker_done, 0, 1);
    runtime_worker_tid = k_thread_create(
        &runtime_worker, runtime_worker_stack,
        K_THREAD_STACK_SIZEOF(runtime_worker_stack), runtime_user_worker,
        &user_results, NULL, NULL, USER_WORKER_PRIORITY, K_USER, K_FOREVER);
    zassert_not_null(runtime_worker_tid, "user worker creation failed");
    zassert_equal(k_mem_domain_add_thread(&wamr_domain, runtime_worker_tid), 0,
                  "adding user worker to domain failed");
    zassert_equal(
        wamr_zephyr_sync_pool_prepare(&runtime_sync, runtime_worker_tid), 0,
        "WAMR sync pool preparation failed");
    /* Provision only once; runtime destruction must preserve both pools. */
    zassert_equal(
        wamr_zephyr_thread_pool_prepare(&runtime_threads, runtime_worker_tid),
        BHT_OK, "WAMR thread pool preparation failed");
    k_object_access_grant(&worker_command, runtime_worker_tid);
    k_object_access_grant(&worker_done, runtime_worker_tid);
    k_thread_start(runtime_worker_tid);
    runtime_peers_start(runtime_peer_grant);
    return &user_results;
}

static void
runtime_user_mode_before(void *fixture)
{
    zassume_false(user_runtime.runtime.initialized,
                  "previous worker retained runtime ownership");
    memset(fixture, 0, sizeof(struct runtime_user_mode_fixture));
}

static void
runtime_user_mode_after(void *fixture)
{
    ARG_UNUSED(fixture);
    runtime_peers_cleanup();
}

static void
runtime_user_mode_teardown(void *fixture)
{
    struct runtime_user_mode_fixture *results = fixture;
    int join_result;

    results->worker_entry = NULL;
    k_sem_give(&worker_command);
    join_result = k_thread_join(runtime_worker_tid, USER_WORKER_TIMEOUT);
    if (join_result != 0) {
        k_thread_abort(runtime_worker_tid);
    }
    zassert_equal(join_result, 0, "user worker did not join within the bound");
    runtime_peers_stop();
}

ZTEST_SUITE(runtime_user_mode, NULL, runtime_user_mode_setup,
            runtime_user_mode_before, runtime_user_mode_after,
            runtime_user_mode_teardown);

ZTEST_F(runtime_user_mode, test_valid_module_workflow)
{
    run_user_worker(fixture, valid_worker);
    zassert_true(fixture->workflow_succeeded,
                 "valid user-mode workflow failed");
    zassert_equal(fixture->result, 42U, "valid user-mode workflow returned %u",
                  fixture->result);
}

ZTEST_F(runtime_user_mode, test_workflow_runs_twice)
{
    run_user_worker(fixture, twice_worker);
    zassert_true(fixture->workflow_succeeded,
                 "repeated user-mode workflow failed");
    zassert_equal(fixture->run_count, 2U,
                  "user-mode workflow completed %u times", fixture->run_count);
}

ZTEST_F(runtime_user_mode, test_runtime_restart_reuses_registered_pools)
{
    korp_tid previous_child = NULL;

    /* More cycles than the pool's capacity catches leaked worker slots as
     * well as grants or pool bindings lost by full runtime destruction.
     */
    for (uint32_t i = 0U; i < RUNTIME_RESTART_ITERATIONS; i++) {
        struct runtime_restart_result *restart = &fixture->restart;

        run_user_worker(fixture, restart_worker);
        zassert_true(fixture->workflow_succeeded,
                     "cycle %u failed: native join %d, WAMR join %d: %s", i,
                     restart->native_join_result, restart->join_result,
                     fixture->diagnostic);
        zassert_equal(fixture->result, 42U, "cycle %u Wasm result", i);
        zassert_true(restart->child_was_user, "cycle %u child was not K_USER",
                     i);
        zassert_equal_ptr(restart->child_identity, restart->child,
                          "cycle %u child has the wrong WAMR identity", i);
        zassert_not_equal(restart->child_identity,
                          (korp_tid)restart->child_native_identity,
                          "cycle %u child has a native caller identity", i);
        zassert_not_equal(restart->child_identity, previous_child,
                          "cycle %u reused a stale worker identity", i);
        zassert_equal_ptr(restart->return_value, restart,
                          "cycle %u lost the child return value", i);
        zassert_false(user_runtime.runtime.initialized,
                      "cycle %u retained runtime ownership", i);
        previous_child = restart->child_identity;
    }
}

ZTEST_F(runtime_user_mode, test_fixture_memory_is_accessible)
{
    run_user_worker(fixture, fixture_access_worker);
    zassert_equal(fixture->access_token, FIXTURE_ACCESS_TOKEN,
                  "user worker could not update shared fixture memory");
}

ZTEST_F(runtime_user_mode, test_malformed_module_is_rejected)
{
    run_user_worker(fixture, malformed_worker);
    run_user_worker(fixture, valid_recovery_worker);
    zassert_true(fixture->negative_observed,
                 "malformed module was accepted in user mode");
    zassert_true(fixture->diagnostic_present,
                 "malformed module had no diagnostic");
    zassert_true(fixture->recovery_succeeded,
                 "valid workflow failed after malformed module");
}

ZTEST_F(runtime_user_mode, test_small_pool_fails_cleanly)
{
    run_user_worker(fixture, small_pool_worker);
    run_user_worker(fixture, valid_recovery_worker);
    zassert_true(fixture->small_pool_initialized,
                 "small pool initialization failed early");
    zassert_true(fixture->negative_observed,
                 "small pool unexpectedly instantiated module");
    zassert_true(fixture->recovery_succeeded,
                 "valid workflow failed after small pool rejection");
}

ZTEST_F(runtime_user_mode, test_missing_export_then_valid_workflow)
{
    run_user_worker(fixture, missing_export_worker);
    run_user_worker(fixture, valid_recovery_worker);
    zassert_true(fixture->negative_observed,
                 "missing export lookup did not fail cleanly");
    zassert_true(fixture->recovery_succeeded,
                 "valid workflow failed after missing export lookup");
}

ZTEST_F(runtime_user_mode, test_user_threads_run_wasm_with_own_identity)
{
    ARG_UNUSED(fixture);
    runtime_peers_check_wasm_identities();
}

ZTEST_F(runtime_user_mode, test_c_api_stores_are_tracked_per_user_thread)
{
    ARG_UNUSED(fixture);
    runtime_peers_check_c_api_stores();
}
