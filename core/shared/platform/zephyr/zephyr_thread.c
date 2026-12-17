/*
 * Copyright (C) 2019 Intel Corporation.  All rights reserved.
 * SPDX-FileCopyrightText: 2024 Siemens AG (For Zephyr usermode changes)
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

#include "platform_api_vmcore.h"
#include "platform_api_extension.h"
#include "zephyr_sync_pool.h"
#include "zephyr_thread_pool.h"

#if defined(CONFIG_USERSPACE)
/* The public object-validity API does not expose registered stack capacity.
 * Confine this internal metadata dependency to supervisor pool preparation;
 * it mirrors the native create verifier, not a user-callable syscall handler.
 */
#include <zephyr/internal/syscall_handler.h>
#endif

/* clang-format off */
#define bh_assert(v) do {                                   \
    if (!(v)) {                                             \
        printf("\nASSERTION FAILED: %s, at %s, line %d\n",  \
               #v, __FILE__, __LINE__);                     \
        abort();                                            \
    }                                                       \
} while (0)
/* clang-format on */

typedef enum {
    WAMR_THREAD_FREE,
    WAMR_THREAD_RESERVED,
    WAMR_THREAD_RUNNING,
    WAMR_THREAD_EXITED,
    WAMR_THREAD_DETACHED_RUNNING,
    WAMR_THREAD_JOINED,
} wamr_thread_state_t;

typedef enum {
    WAMR_SYNC_POOL_UNPREPARED,
    WAMR_SYNC_POOL_PREPARING,
    WAMR_SYNC_POOL_PREPARED,
    WAMR_SYNC_POOL_FAILED,
} wamr_sync_pool_prepare_state_t;

#if defined(CONFIG_USERSPACE)
typedef enum {
    WAMR_SYNC_SLOT_FREE,
    WAMR_SYNC_SLOT_RESERVED,
    WAMR_SYNC_SLOT_ACTIVE,
    WAMR_SYNC_SLOT_DESTROYING,
} wamr_sync_slot_state_t;

typedef struct {
    wamr_sync_slot_state_t state;
    korp_mutex handle;
    struct k_mutex *native;
    uint32 active_operations;
    k_tid_t owner;
    uint32 recursion;
} wamr_mutex_slot_t;

typedef struct {
    wamr_sync_slot_state_t state;
    korp_cond handle;
    struct k_condvar *native;
    uint32 active_operations;
    uint32 active_waiters;
} wamr_cond_slot_t;
#endif

static wamr_zephyr_thread_pool_t wamr_thread_pool;
/* Native root granted access to the prepared worker objects. Retained across
 * runtime restarts so repeated preparation cannot rebind the pool to another
 * root; it need not be the caller that initializes a runtime generation.
 */
static k_tid_t wamr_thread_pool_owner;
/* Slot occupancy is separate from each generation's detailed lifecycle. */
static bool wamr_thread_pool_occupied[BH_ZEPHYR_THREAD_POOL_MAX_THREADS];
static wamr_zephyr_sync_pool_t wamr_sync_pool;
static k_tid_t wamr_sync_pool_owner;
static atomic_t wamr_sync_pool_prepare_state;
static zmutex_t thread_pool_lock;
#if defined(CONFIG_USERSPACE)
static wamr_mutex_slot_t wamr_mutex_slots[BH_ZEPHYR_MUTEX_POOL_COUNT];
static wamr_cond_slot_t wamr_cond_slots[BH_ZEPHYR_COND_POOL_COUNT];
static uintptr_t next_mutex_handle;
static uintptr_t next_cond_handle;
static atomic_t thread_sys_destroy_pending;
#endif

static bool
sync_pool_object_range(const void *objects, size_t object_count,
                       size_t object_size, uintptr_t *range_start,
                       uintptr_t *range_end)
{
    uintptr_t start = (uintptr_t)objects;
    uintptr_t size;

    if (object_count > UINTPTR_MAX / object_size) {
        return false;
    }

    size = object_count * object_size;
    if (start > UINTPTR_MAX - size) {
        return false;
    }

    *range_start = start;
    *range_end = start + size;
    return true;
}

static bool
sync_pool_ranges_overlap(uintptr_t first_start, uintptr_t first_end,
                         uintptr_t second_start, uintptr_t second_end)
{
    return first_start < second_end && second_start < first_end;
}

static bool
pool_owner_valid(k_tid_t owner)
{
#if defined(CONFIG_USERSPACE)
    /* The supervisor provisioning the pool need not have created the owner.
     * Zephyr 3.7's k_object_is_valid() checks the caller's access, not the
     * requested type or initialization state. Inspect the same registry as
     * thread_pool_storage_valid() without changing permissions on failure. */
    const struct k_object *object = k_object_find(owner);

    return object != NULL && object->type == K_OBJ_THREAD
           && (object->flags & K_OBJ_FLAG_INITIALIZED) != 0;
#else
    ARG_UNUSED(owner);
    return true;
#endif
}

static bool
sync_pool_matches(const wamr_zephyr_sync_pool_t *pool, k_tid_t wamr_user_thread)
{
    return wamr_sync_pool_owner == wamr_user_thread
           && wamr_sync_pool.management_lock == pool->management_lock
           && wamr_sync_pool.mutexes == pool->mutexes
           && wamr_sync_pool.mutex_count == pool->mutex_count
           && wamr_sync_pool.condvars == pool->condvars
           && wamr_sync_pool.condvar_count == pool->condvar_count;
}

int
wamr_zephyr_sync_pool_prepare(const wamr_zephyr_sync_pool_t *pool,
                              k_tid_t wamr_user_thread)
{
    atomic_val_t prepare_state;
    uintptr_t management_start;
    uintptr_t management_end;
    uintptr_t mutexes_start;
    uintptr_t mutexes_end;
    uintptr_t condvars_start;
    uintptr_t condvars_end;
    size_t i;

    if (k_is_user_context() || pool == NULL || wamr_user_thread == NULL
        || pool->management_lock == NULL || pool->mutexes == NULL
        || pool->mutex_count == 0U
        || pool->mutex_count > BH_ZEPHYR_MUTEX_POOL_COUNT
        || (pool->condvars == NULL) != (pool->condvar_count == 0U)
        || pool->condvar_count > BH_ZEPHYR_COND_POOL_COUNT) {
        return BHT_ERROR;
    }

    /* A (NULL, 0) condition pool has an empty [0, 0) object range. */
    if (!sync_pool_object_range(pool->management_lock, 1U,
                                sizeof(*pool->management_lock),
                                &management_start, &management_end)
        || !sync_pool_object_range(pool->mutexes, pool->mutex_count,
                                   sizeof(*pool->mutexes), &mutexes_start,
                                   &mutexes_end)
        || !sync_pool_object_range(pool->condvars, pool->condvar_count,
                                   sizeof(*pool->condvars), &condvars_start,
                                   &condvars_end)
        || sync_pool_ranges_overlap(management_start, management_end,
                                    mutexes_start, mutexes_end)
        || sync_pool_ranges_overlap(management_start, management_end,
                                    condvars_start, condvars_end)
        || sync_pool_ranges_overlap(mutexes_start, mutexes_end, condvars_start,
                                    condvars_end)) {
        return BHT_ERROR;
    }

    if (!pool_owner_valid(wamr_user_thread)) {
        return BHT_ERROR;
    }

    prepare_state = atomic_get(&wamr_sync_pool_prepare_state);
    if (prepare_state == WAMR_SYNC_POOL_PREPARED) {
        if (!sync_pool_matches(pool, wamr_user_thread)) {
            return BHT_ERROR;
        }
        k_object_access_grant(wamr_user_thread, k_current_get());
        return BHT_OK;
    }
    if (prepare_state != WAMR_SYNC_POOL_UNPREPARED
        || !atomic_cas(&wamr_sync_pool_prepare_state, WAMR_SYNC_POOL_UNPREPARED,
                       WAMR_SYNC_POOL_PREPARING)) {
        return BHT_ERROR;
    }

    if (k_mutex_init(pool->management_lock) != 0
        || k_mutex_lock(pool->management_lock, K_FOREVER) != 0) {
        atomic_set(&wamr_sync_pool_prepare_state, WAMR_SYNC_POOL_FAILED);
        return BHT_ERROR;
    }

#if defined(CONFIG_USERSPACE)
    memset(wamr_mutex_slots, 0, sizeof(wamr_mutex_slots));
    memset(wamr_cond_slots, 0, sizeof(wamr_cond_slots));
#endif
    k_object_access_grant(pool->management_lock, wamr_user_thread);

    for (i = 0; i < pool->mutex_count; i++) {
        if (k_mutex_init(&pool->mutexes[i]) != 0) {
            k_mutex_unlock(pool->management_lock);
            atomic_set(&wamr_sync_pool_prepare_state, WAMR_SYNC_POOL_FAILED);
            return BHT_ERROR;
        }
#if defined(CONFIG_USERSPACE)
        wamr_mutex_slots[i].native = &pool->mutexes[i];
#endif
        k_object_access_grant(&pool->mutexes[i], wamr_user_thread);
    }

    for (i = 0; i < pool->condvar_count; i++) {
        if (k_condvar_init(&pool->condvars[i]) != 0) {
            k_mutex_unlock(pool->management_lock);
            atomic_set(&wamr_sync_pool_prepare_state, WAMR_SYNC_POOL_FAILED);
            return BHT_ERROR;
        }
#if defined(CONFIG_USERSPACE)
        wamr_cond_slots[i].native = &pool->condvars[i];
#endif
        k_object_access_grant(&pool->condvars[i], wamr_user_thread);
    }

    k_object_access_grant(wamr_user_thread, k_current_get());
    wamr_sync_pool = *pool;
    wamr_sync_pool_owner = wamr_user_thread;
    k_mutex_unlock(pool->management_lock);
    atomic_set(&wamr_sync_pool_prepare_state, WAMR_SYNC_POOL_PREPARED);
    return BHT_OK;
}

#if defined(CONFIG_USERSPACE)
static bool
thread_pool_storage_valid(const wamr_zephyr_thread_pool_t *pool)
{
    uintptr_t thread_start = (uintptr_t)pool->threads;
    uintptr_t stack_start = (uintptr_t)pool->stacks;
    size_t total_size;
    size_t i;

    if (pool->stack_size > SIZE_MAX - K_THREAD_STACK_RESERVED
        || pool->thread_count > SIZE_MAX / pool->stack_stride
        || thread_start
               > UINTPTR_MAX - pool->thread_count * sizeof(struct k_thread)
        || stack_start
               > UINTPTR_MAX - pool->thread_count * pool->stack_stride) {
        return false;
    }
    total_size = pool->stack_size + K_THREAD_STACK_RESERVED;

    for (i = 0; i < pool->thread_count; i++) {
        struct k_object *thread_object =
            k_object_find((void *)(thread_start + i * sizeof(struct k_thread)));
        struct k_object *stack_object =
            k_object_find((void *)(stack_start + i * pool->stack_stride));
        size_t stack_object_size;

        if (thread_object == NULL || thread_object->type != K_OBJ_THREAD
            || (thread_object->flags & K_OBJ_FLAG_INITIALIZED) != 0
            || stack_object == NULL
            || stack_object->type != K_OBJ_THREAD_STACK_ELEMENT
            || (stack_object->flags & K_OBJ_FLAG_INITIALIZED) != 0) {
            return false;
        }
#if defined(CONFIG_GEN_PRIV_STACKS)
        stack_object_size = stack_object->data.stack_data->size;
#else
        stack_object_size = stack_object->data.stack_size;
#endif
        if (pool->stack_stride != stack_object_size
            || total_size > stack_object_size) {
            return false;
        }
    }
    return true;
}
#endif

int
wamr_zephyr_thread_pool_prepare(const wamr_zephyr_thread_pool_t *pool,
                                k_tid_t root_tid)
{
    size_t i;

    if (k_is_user_context() || pool == NULL || root_tid == NULL
        || pool->threads == NULL || pool->stacks == NULL
        || pool->thread_count == 0U
        || pool->thread_count > BH_ZEPHYR_THREAD_POOL_MAX_THREADS
        || pool->stack_size == 0U || pool->stack_stride < pool->stack_size) {
        os_printf("WAMR Zephyr thread pool prepare failed: supervisor context "
                  "and a valid descriptor/root are required\n");
        return BHT_ERROR;
    }

#if defined(CONFIG_USERSPACE)
    /* Validate the entire unused pool before granting or publishing any slot.
     * Identical re-preparation must not reject objects now used by workers.
     */
    if (wamr_thread_pool.threads == NULL && !thread_pool_storage_valid(pool)) {
        os_printf("WAMR Zephyr thread pool prepare failed: invalid native "
                  "thread/stack storage\n");
        return BHT_ERROR;
    }
#endif

    if (!pool_owner_valid(root_tid)) {
        os_printf(
            "WAMR Zephyr thread pool prepare failed: invalid root object\n");
        return BHT_ERROR;
    }

    if (wamr_thread_pool.threads != NULL) {
        bool matches = wamr_thread_pool_owner == root_tid
                       && wamr_thread_pool.threads == pool->threads
                       && wamr_thread_pool.stacks == pool->stacks
                       && wamr_thread_pool.thread_count == pool->thread_count
                       && wamr_thread_pool.stack_size == pool->stack_size
                       && wamr_thread_pool.stack_stride == pool->stack_stride;

        if (!matches) {
            os_printf("WAMR Zephyr thread pool prepare failed: pool is already "
                      "bound to different storage or root\n");
            return BHT_ERROR;
        }
        k_object_access_grant(root_tid, k_current_get());
        return BHT_OK;
    }

    for (i = 0; i < pool->thread_count; i++) {
        k_object_access_grant(&pool->threads[i], root_tid);
        k_object_access_grant((uint8 *)pool->stacks + i * pool->stack_stride,
                              root_tid);
    }

    k_object_access_grant(root_tid, k_current_get());
    wamr_thread_pool = *pool;
    wamr_thread_pool_owner = root_tid;
    return BHT_OK;
}

/*
 * Thread model (see "Thread model" in product-mini/platforms/zephyr/README.md):
 *
 * - WAMR workers are created by os_thread_create*() from the application's
 *   prepared thread pool. Only they have os_thread_data metadata, and only
 *   they can be joined or detached through os_thread_join()/os_thread_detach().
 * - Application threads (main, k_thread_create(), K_THREAD_DEFINE()) have no
 *   metadata. os_self_thread() identifies them by their own k_tid_t; the
 *   application manages them with k_thread_*.
 * - Worker management requires the runtime to be initialized
 *   (os_thread_sys_init() ran from bh_platform_init()).
 */
typedef struct os_thread_data {
    struct os_thread_data *next;
    korp_tid handle;
    k_tid_t tid;
    void *return_value;
    wamr_thread_state_t state;
    bool join_claimed;
    size_t pool_index;
} os_thread_data;

static bool is_thread_sys_inited = false;

/* Thread data list */
static os_thread_data *thread_data_list = NULL;

/* Detached threads awaiting Zephyr termination before resource reuse. */
static os_thread_data *detached_thread_data_list = NULL;

/* Worker generation counter. Zephyr thread objects are reusable pool storage,
 * so worker identities come from this counter instead of k_tid_t.
 */
static uintptr_t next_thread_handle;

/* os_self_thread() returns two kinds of korp_tid: a worker generation handle
 * from thread_handle_alloc_locked(), which is always odd, or an application
 * thread's k_tid_t, which is the address of its struct k_thread. Bit 0 of
 * that address is always clear, so the two kinds can never be equal.
 *
 * Why the address is even: struct k_thread is a non-packed Zephyr type made
 * of pointers, list links and atomics, so its alignment is at least pointer
 * alignment (4 bytes on 32-bit targets, 8 on 64-bit). The compiler or
 * allocator honors that alignment for every k_tid_t WAMR can observe:
 * WAMR_ZEPHYR_THREAD_POOL_DEFINE() slots, K_THREAD_DEFINE(), static
 * struct k_thread objects and k_object_alloc(). A misaligned k_thread (for
 * example embedded in a __packed struct) is undefined behavior that breaks
 * the Zephyr scheduler itself before such a thread could call into WAMR.
 *
 * The check below therefore cannot fail on any architecture Zephyr supports
 * today and costs nothing at run time. It turns a hypothetical future port
 * with 1-byte struct alignment into a build error instead of silently
 * letting a worker handle alias an application thread's identity.
 */
BUILD_ASSERT(__alignof__(struct k_thread) >= 2,
             "worker handle tagging requires aligned struct k_thread");

#if defined(CONFIG_ZTEST)
enum {
    WAMR_JOIN_TEST_BEFORE_CLAIM,
    WAMR_JOIN_TEST_UNPROTECTED_LOOKUP,
    WAMR_JOIN_TEST_PROTECTED_LOOKUP,
    WAMR_JOIN_TEST_CLAIMED,
    WAMR_JOIN_TEST_BEFORE_REMOVE,
    WAMR_JOIN_TEST_ENTERED,
};

enum {
    WAMR_DETACH_TEST_EXITED_CLAIMED,
    WAMR_DETACH_TEST_COMPLETION_ENQUEUED,
};

__weak void
wamr_zephyr_thread_join_test_hook(int phase)
{
    (void)phase;
}

__weak void
wamr_zephyr_thread_detach_test_hook(int phase)
{
    (void)phase;
}

#define WAMR_JOIN_TEST_HOOK(phase) wamr_zephyr_thread_join_test_hook(phase)
#define WAMR_DETACH_TEST_HOOK(phase) wamr_zephyr_thread_detach_test_hook(phase)
#else
#define WAMR_JOIN_TEST_HOOK(phase) \
    do {                           \
    } while (false)
#define WAMR_DETACH_TEST_HOOK(phase) \
    do {                             \
    } while (false)
#endif

static void
thread_data_list_add_locked(os_thread_data *thread_data)
{
    thread_data->next = thread_data_list;
    thread_data_list = thread_data;
}

static void
thread_data_list_remove_locked(os_thread_data *thread_data)
{
    if (thread_data_list) {
        if (thread_data_list == thread_data)
            thread_data_list = thread_data_list->next;
        else {
            /* Search and remove it from list */
            os_thread_data *p = thread_data_list;
            while (p && p->next != thread_data)
                p = p->next;
            if (p && p->next == thread_data)
                p->next = p->next->next;
        }
    }
}

static void
detached_thread_data_list_add_locked(os_thread_data *thread_data)
{
    thread_data->next = detached_thread_data_list;
    detached_thread_data_list = thread_data;
}

static void
thread_generation_release_locked(os_thread_data *thread_data)
{
    /* The caller owns cleanup and has confirmed native termination (or native
     * creation failed). Metadata is freed next; only the slot is reusable.
     */
    wamr_thread_pool_occupied[thread_data->pool_index] = false;
}

static void
detached_thread_data_release(os_thread_data *thread_data)
{
    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_generation_release_locked(thread_data);
    zmutex_unlock(&thread_pool_lock);

    BH_FREE(thread_data);
}

static os_thread_data *
thread_data_list_lookup_tid_locked(k_tid_t tid)
{
    if (thread_data_list) {
        os_thread_data *p = thread_data_list;
        while (p) {
            if (p->tid == tid)
                return p;
            p = p->next;
        }
    }
    return NULL;
}

static os_thread_data *
thread_data_list_lookup_worker_locked(korp_tid handle)
{
    os_thread_data *thread_data = thread_data_list;

    while (thread_data != NULL) {
        if (thread_data->handle == handle) {
            return thread_data;
        }
        thread_data = thread_data->next;
    }
    return NULL;
}

static korp_tid
thread_handle_alloc_locked(void)
{
    next_thread_handle++;
    /* Always odd and non-NULL, even after the counter wraps. */
    return (korp_tid)((next_thread_handle << 1) | 1U);
}

static void
detached_thread_data_reap(void)
{
    os_thread_data *thread_data;
    os_thread_data *previous;

    while (true) {
        zmutex_lock(&thread_pool_lock, K_FOREVER);
        previous = NULL;
        thread_data = detached_thread_data_list;
        while (thread_data != NULL
               && k_thread_join(thread_data->tid, K_NO_WAIT) != 0) {
            previous = thread_data;
            thread_data = thread_data->next;
        }
        if (thread_data == NULL) {
            zmutex_unlock(&thread_pool_lock);
            return;
        }

        if (previous == NULL) {
            detached_thread_data_list = thread_data->next;
        }
        else {
            previous->next = thread_data->next;
        }
        zmutex_unlock(&thread_pool_lock);

        detached_thread_data_release(thread_data);
    }
}

#if defined(CONFIG_ZTEST)
/* Native caller identities no longer reveal whether the thread subsystem is
 * live, so tests observe deferred/refused shutdown directly.
 */
bool
wamr_zephyr_thread_test_sys_inited(void)
{
    return is_thread_sys_inited;
}

int
wamr_zephyr_thread_test_wait(korp_tid handle, k_timeout_t timeout)
{
    os_thread_data *thread_data;
    k_tid_t tid = NULL;

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data = thread_data_list_lookup_worker_locked(handle);
    if (thread_data == NULL) {
        thread_data = detached_thread_data_list;
        while (thread_data != NULL && thread_data->handle != handle) {
            thread_data = thread_data->next;
        }
    }
    if (thread_data != NULL) {
        tid = thread_data->tid;
    }
    zmutex_unlock(&thread_pool_lock);

    return tid != NULL ? k_thread_join(tid, timeout) : BHT_ERROR;
}

#endif

static os_thread_data *
thread_data_list_claim_join(korp_tid handle)
{
    os_thread_data *thread_data;
    os_thread_data *claimed = NULL;

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data = thread_data_list_lookup_worker_locked(handle);
    if (thread_data != NULL) {
        WAMR_JOIN_TEST_HOOK(WAMR_JOIN_TEST_PROTECTED_LOOKUP);
        if (!thread_data->join_claimed
            && (thread_data->state == WAMR_THREAD_RUNNING
                || thread_data->state == WAMR_THREAD_EXITED)) {
            thread_data->join_claimed = true;
            claimed = thread_data;
        }
    }
    zmutex_unlock(&thread_pool_lock);
    return claimed;
}

static bool
thread_pool_has_active_slots_locked(void)
{
    size_t i;

    if (thread_data_list != NULL || detached_thread_data_list != NULL) {
        return true;
    }

    for (i = 0; i < BH_ZEPHYR_THREAD_POOL_MAX_THREADS; i++) {
        if (wamr_thread_pool_occupied[i]) {
            return true;
        }
    }

    return false;
}

#if defined(CONFIG_USERSPACE)
static bool
sync_pool_has_active_slots_locked(void)
{
    size_t i;

    for (i = 0; i < wamr_sync_pool.mutex_count; i++) {
        if (wamr_mutex_slots[i].state != WAMR_SYNC_SLOT_FREE) {
            return true;
        }
    }

    for (i = 0; i < wamr_sync_pool.condvar_count; i++) {
        if (wamr_cond_slots[i].state != WAMR_SYNC_SLOT_FREE) {
            return true;
        }
    }

    return false;
}

#endif

int
os_thread_sys_init()
{
    if (is_thread_sys_inited)
        return BHT_OK;

#if defined(CONFIG_USERSPACE)
    atomic_set(&thread_sys_destroy_pending, 0);
#endif
    zmutex_init(&thread_pool_lock);
    memset(wamr_thread_pool_occupied, 0, sizeof(wamr_thread_pool_occupied));
    /* Only WAMR-created workers have metadata. Native callers, including the
     * initializer, are identified by their k_tid_t in os_self_thread().
     */
    thread_data_list = NULL;

    is_thread_sys_inited = true;
    return BHT_OK;
}

void
os_thread_sys_destroy(void)
{
    bool thread_slots_active;
#if defined(CONFIG_USERSPACE)
    bool sync_audit_locked = false;
    bool sync_audit_failed = false;
    bool sync_slots_active;
#endif

    if (!is_thread_sys_inited) {
        return;
    }

    /* Full runtime teardown requires quiescent workers. An early return
     * preserves bookkeeping only, not the common runtime's heap.
     */
    detached_thread_data_reap();
    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_slots_active = thread_pool_has_active_slots_locked();
#if defined(CONFIG_USERSPACE)
    sync_slots_active = false;
    if (atomic_get(&wamr_sync_pool_prepare_state) == WAMR_SYNC_POOL_PREPARED) {
        if (wamr_sync_pool.management_lock == NULL
            || k_mutex_lock(wamr_sync_pool.management_lock, K_FOREVER) != 0) {
            sync_audit_failed = true;
        }
        else {
            sync_audit_locked = true;
            sync_slots_active = sync_pool_has_active_slots_locked();
        }
    }
#endif
    if (thread_slots_active) {
#if defined(CONFIG_USERSPACE)
        atomic_set(&thread_sys_destroy_pending, 0);
        if (sync_audit_locked) {
            (void)k_mutex_unlock(wamr_sync_pool.management_lock);
        }
#endif
        zmutex_unlock(&thread_pool_lock);
#if defined(CONFIG_USERSPACE)
        if (sync_audit_failed) {
            os_printf("WAMR Zephyr thread shutdown failed: synchronization "
                      "pool audit failed\n");
        }
#endif
        os_printf("WAMR Zephyr thread shutdown rejected: workers must be "
                  "joined or detached and terminated before runtime destroy\n");
        return;
    }
#if defined(CONFIG_USERSPACE)
    if (sync_audit_failed || sync_slots_active) {
        atomic_set(&thread_sys_destroy_pending,
                   sync_slots_active && sync_audit_locked ? 1 : 0);
        if (sync_audit_locked) {
            (void)k_mutex_unlock(wamr_sync_pool.management_lock);
        }
        zmutex_unlock(&thread_pool_lock);
        if (sync_audit_failed) {
            os_printf("WAMR Zephyr thread shutdown failed: synchronization "
                      "pool audit failed\n");
        }
        return;
    }
    atomic_set(&thread_sys_destroy_pending, 0);
#endif

    thread_data_list = NULL;
    detached_thread_data_list = NULL;
    /* Provisioning belongs to the application lifetime, not this runtime
     * generation. Keep the live owner, native storage and grants for restart.
     */
    memset(wamr_thread_pool_occupied, 0, sizeof(wamr_thread_pool_occupied));
    is_thread_sys_inited = false;
#if defined(CONFIG_USERSPACE)
    if (sync_audit_locked) {
        (void)k_mutex_unlock(wamr_sync_pool.management_lock);
    }
#endif
    zmutex_unlock(&thread_pool_lock);
}

static void
os_thread_complete(void *return_value)
{
    os_thread_data *thread_data;

    if (!is_thread_sys_inited) {
        return;
    }

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data = thread_data_list_lookup_tid_locked(k_current_get());
    if (thread_data == NULL) {
        /* Native caller of os_thread_exit(): no worker generation to finish. */
        zmutex_unlock(&thread_pool_lock);
        return;
    }
    thread_data->return_value = return_value;
    if (thread_data->state == WAMR_THREAD_RUNNING) {
        thread_data->state = WAMR_THREAD_EXITED;
    }
    else if (thread_data->state == WAMR_THREAD_DETACHED_RUNNING) {
        thread_data_list_remove_locked(thread_data);
        detached_thread_data_list_add_locked(thread_data);
        zmutex_unlock(&thread_pool_lock);

        WAMR_DETACH_TEST_HOOK(WAMR_DETACH_TEST_COMPLETION_ENQUEUED);
        return;
    }
    zmutex_unlock(&thread_pool_lock);
}

static void
os_thread_wrapper(void *start, void *arg, void *thread_data)
{
    void *return_value;

    bh_assert(((os_thread_data *)thread_data)->tid == k_current_get());
    return_value = ((thread_start_routine_t)start)(arg);
    os_thread_complete(return_value);
}

int
os_thread_create(korp_tid *p_tid, thread_start_routine_t start, void *arg,
                 unsigned int stack_size)
{
    return os_thread_create_with_prio(p_tid, start, arg, stack_size,
                                      BH_THREAD_DEFAULT_PRIORITY);
}

int
os_thread_create_with_prio(korp_tid *p_tid, thread_start_routine_t start,
                           void *arg, unsigned int stack_size, int prio)
{
    os_thread_data *thread_data = NULL;
    k_tid_t tid = NULL;
    k_thread_stack_t *stack;
    bool user_context = k_is_user_context();
    size_t pool_index = 0U;
    size_t i;

    if (!p_tid || !start || !stack_size) {
        os_printf("WAMR Zephyr thread create failed: invalid arguments\n");
        return BHT_ERROR;
    }

    if (!is_thread_sys_inited) {
        os_printf("WAMR Zephyr thread create failed: runtime is not "
                  "initialized\n");
        return BHT_ERROR;
    }

    if (wamr_thread_pool.threads == NULL) {
        os_printf("WAMR Zephyr thread create failed: pool is not prepared\n");
        return BHT_ERROR;
    }

    if (stack_size > wamr_thread_pool.stack_size) {
        os_printf("WAMR Zephyr thread stack request %u exceeds pool capacity "
                  "%zu bytes\n",
                  stack_size, wamr_thread_pool.stack_size);
        return BHT_ERROR;
    }

    if (user_context
        && (prio < K_HIGHEST_APPLICATION_THREAD_PRIO
            || prio > K_LOWEST_APPLICATION_THREAD_PRIO
            || prio < k_thread_priority_get(k_current_get()))) {
        os_printf("WAMR Zephyr thread create failed: priority %d is not "
                  "permitted for the user caller\n",
                  prio);
        return BHT_ERROR;
    }

    detached_thread_data_reap();

    /* Create and initialize thread data */
    if (!(thread_data = BH_MALLOC(sizeof(os_thread_data)))) {
        os_printf("WAMR Zephyr thread create failed: metadata allocation "
                  "(%zu bytes)\n",
                  sizeof(os_thread_data));
        return BHT_ERROR;
    }

    memset(thread_data, 0, sizeof(*thread_data));
    thread_data->state = WAMR_THREAD_RESERVED;

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    for (i = 0; i < wamr_thread_pool.thread_count; i++) {
        if (!wamr_thread_pool_occupied[i]) {
            pool_index = i;
            break;
        }
    }
    if (i == wamr_thread_pool.thread_count) {
        zmutex_unlock(&thread_pool_lock);
        os_printf("WAMR Zephyr thread create failed: worker pool exhausted "
                  "(%zu slots)\n",
                  wamr_thread_pool.thread_count);
        goto free_metadata;
    }

    wamr_thread_pool_occupied[pool_index] = true;
    tid = &wamr_thread_pool.threads[pool_index];
    stack = (k_thread_stack_t *)((char *)wamr_thread_pool.stacks
                                 + pool_index * wamr_thread_pool.stack_stride);
    thread_data->pool_index = pool_index;
    thread_data->handle = thread_handle_alloc_locked();
    thread_data->tid = tid;
    thread_data_list_add_locked(thread_data);
    zmutex_unlock(&thread_pool_lock);

    /* Accepted requests use the whole preallocated stack slot. */
    if (!k_thread_create(tid, stack, wamr_thread_pool.stack_size,
                         os_thread_wrapper, start, arg, thread_data, prio,
                         user_context ? K_USER | K_INHERIT_PERMS : 0,
                         K_FOREVER)) {
        os_printf("WAMR Zephyr thread create failed: native creation failed\n");
        goto release_slot;
    }

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data->state = WAMR_THREAD_RUNNING;
    zmutex_unlock(&thread_pool_lock);
    k_thread_name_set(tid, "wasm-zephyr");
    *p_tid = thread_data->handle;
    k_thread_start(tid);
    return BHT_OK;

release_slot:
    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data_list_remove_locked(thread_data);
    thread_generation_release_locked(thread_data);
    zmutex_unlock(&thread_pool_lock);
free_metadata:
    BH_FREE(thread_data);
    return BHT_ERROR;
}

korp_tid
os_self_thread()
{
    os_thread_data *thread_data;
    k_tid_t self = k_current_get();
    /* Native callers (application threads, the initializer) are identified
     * by their own k_tid_t, which stays stable across runtime restarts.
     */
    korp_tid handle = (korp_tid)self;

    if (!is_thread_sys_inited
        || zmutex_lock(&thread_pool_lock, K_FOREVER) != 0) {
        return handle;
    }

    /* WAMR-created workers use their generation handle instead, because
     * their pooled k_thread objects are reused by later workers.
     */
    thread_data = thread_data_list_lookup_tid_locked(self);
    if (thread_data != NULL) {
        handle = thread_data->handle;
    }
    zmutex_unlock(&thread_pool_lock);
    return handle;
}

int
os_thread_join(korp_tid thread, void **value_ptr)
{
    os_thread_data *thread_data;
    int result;

    WAMR_JOIN_TEST_HOOK(WAMR_JOIN_TEST_ENTERED);
    /* Workers exist only while the runtime is initialized; an application
     * thread's k_tid_t identity never matches a worker handle.
     */
    if (!is_thread_sys_inited) {
        os_printf("WAMR Zephyr thread join rejected: runtime is not "
                  "initialized\n");
        return BHT_ERROR;
    }
    WAMR_JOIN_TEST_HOOK(WAMR_JOIN_TEST_BEFORE_CLAIM);
    thread_data = thread_data_list_claim_join(thread);
    if (thread_data == NULL) {
        /* Exited joinable workers retain metadata; invalid, detached or
         * already-claimed handles must not report a successful join.
         */
        os_printf("WAMR Zephyr thread join rejected: handle %p is invalid, "
                  "detached or already claimed\n",
                  (void *)thread);
        return BHT_ERROR;
    }
    WAMR_JOIN_TEST_HOOK(WAMR_JOIN_TEST_CLAIMED);

    result = k_thread_join(thread_data->tid, K_FOREVER);
    if (result != 0) {
        zmutex_lock(&thread_pool_lock, K_FOREVER);
        thread_data->join_claimed = false;
        zmutex_unlock(&thread_pool_lock);
        os_printf(
            "WAMR Zephyr thread join failed: handle %p, native error %d\n",
            (void *)thread, result);
        return BHT_ERROR;
    }

    WAMR_JOIN_TEST_HOOK(WAMR_JOIN_TEST_BEFORE_REMOVE);
    zmutex_lock(&thread_pool_lock, K_FOREVER);
    if (value_ptr != NULL) {
        *value_ptr = thread_data->return_value;
    }
    thread_data->state = WAMR_THREAD_JOINED;
    thread_data_list_remove_locked(thread_data);
    thread_generation_release_locked(thread_data);
    zmutex_unlock(&thread_pool_lock);

    BH_FREE(thread_data);
    return BHT_OK;
}

#if defined(CONFIG_USERSPACE)
#if defined(CONFIG_ZTEST)
enum {
    WAMR_SYNC_TEST_MUTEX_OPERATION_CLAIMED = 1,
};

__weak void
wamr_zephyr_sync_test_hook(int phase, uintptr_t handle)
{
    (void)phase;
    (void)handle;
}
#define WAMR_SYNC_TEST_HOOK(phase, handle) \
    wamr_zephyr_sync_test_hook(phase, (uintptr_t)(handle))
#else
#define WAMR_SYNC_TEST_HOOK(phase, handle) \
    do {                                   \
    } while (false)
#endif

static bool
sync_metadata_lock(void)
{
    return atomic_get(&wamr_sync_pool_prepare_state) == WAMR_SYNC_POOL_PREPARED
           && wamr_sync_pool.management_lock != NULL
           && k_mutex_lock(wamr_sync_pool.management_lock, K_FOREVER) == 0;
}

static void
sync_metadata_unlock(void)
{
    (void)k_mutex_unlock(wamr_sync_pool.management_lock);
}

static korp_mutex
mutex_handle_alloc_locked(void)
{
    next_mutex_handle++;
    if (next_mutex_handle == 0U) {
        next_mutex_handle++;
    }
    return (korp_mutex)next_mutex_handle;
}

static korp_cond
cond_handle_alloc_locked(void)
{
    next_cond_handle++;
    if (next_cond_handle == 0U) {
        next_cond_handle++;
    }
    return (korp_cond)next_cond_handle;
}

static wamr_mutex_slot_t *
mutex_slot_lookup_locked(korp_mutex handle)
{
    size_t i;

    for (i = 0; i < wamr_sync_pool.mutex_count; i++) {
        if (wamr_mutex_slots[i].state == WAMR_SYNC_SLOT_ACTIVE
            && wamr_mutex_slots[i].handle == handle) {
            return &wamr_mutex_slots[i];
        }
    }
    return NULL;
}

static wamr_cond_slot_t *
cond_slot_lookup_locked(korp_cond handle)
{
    size_t i;

    for (i = 0; i < wamr_sync_pool.condvar_count; i++) {
        if (wamr_cond_slots[i].state == WAMR_SYNC_SLOT_ACTIVE
            && wamr_cond_slots[i].handle == handle) {
            return &wamr_cond_slots[i];
        }
    }
    return NULL;
}

#if defined(CONFIG_ZTEST)
static wamr_cond_slot_t *
cond_slot_lookup_native_locked(struct k_condvar *native)
{
    size_t i;

    for (i = 0; i < wamr_sync_pool.condvar_count; i++) {
        if (wamr_cond_slots[i].native == native) {
            return &wamr_cond_slots[i];
        }
    }
    return NULL;
}

struct k_mutex *
wamr_zephyr_sync_test_native_mutex(korp_mutex handle)
{
    struct k_mutex *native = NULL;
    wamr_mutex_slot_t *slot;

    if (handle == NULL || !sync_metadata_lock()) {
        return NULL;
    }

    slot = mutex_slot_lookup_locked(handle);
    if (slot != NULL) {
        native = slot->native;
    }
    sync_metadata_unlock();
    return native;
}

struct k_condvar *
wamr_zephyr_sync_test_native_condvar(korp_cond handle)
{
    struct k_condvar *native = NULL;
    wamr_cond_slot_t *slot;

    if (handle == NULL || !sync_metadata_lock()) {
        return NULL;
    }

    slot = cond_slot_lookup_locked(handle);
    if (slot != NULL) {
        native = slot->native;
    }
    sync_metadata_unlock();
    return native;
}

int
wamr_zephyr_sync_test_restore_waiting_cond(korp_cond handle,
                                           struct k_condvar *native)
{
    wamr_cond_slot_t *slot;

    if (handle == NULL || native == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    slot = cond_slot_lookup_native_locked(native);
    if (slot == NULL || slot->state != WAMR_SYNC_SLOT_FREE
        || slot->handle != NULL || slot->active_operations != 0U
        || slot->active_waiters != 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    slot->state = WAMR_SYNC_SLOT_ACTIVE;
    slot->handle = handle;
    slot->active_operations = 1U;
    slot->active_waiters = 1U;
    sync_metadata_unlock();
    return BHT_OK;
}
#endif

#endif

int
os_mutex_init(korp_mutex *mutex)
{
#if defined(CONFIG_USERSPACE)
    size_t i;
    wamr_mutex_slot_t *slot = NULL;

    if (mutex == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    for (i = 0; i < wamr_sync_pool.mutex_count; i++) {
        if (wamr_mutex_slots[i].state == WAMR_SYNC_SLOT_FREE) {
            slot = &wamr_mutex_slots[i];
            break;
        }
    }
    if (slot == NULL) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    slot->state = WAMR_SYNC_SLOT_RESERVED;
    slot->handle = mutex_handle_alloc_locked();
    slot->active_operations = 0U;
    slot->owner = NULL;
    slot->recursion = 0U;
    slot->state = WAMR_SYNC_SLOT_ACTIVE;
    *mutex = slot->handle;
    sync_metadata_unlock();
    return BHT_OK;
#else
    zmutex_init(mutex);
    return BHT_OK;
#endif
}

int
os_recursive_mutex_init(korp_mutex *mutex)
{
    return os_mutex_init(mutex);
}

int
os_mutex_destroy(korp_mutex *mutex)
{
#if defined(CONFIG_USERSPACE)
    wamr_mutex_slot_t *slot;
    bool finish_thread_shutdown;

    if (mutex == NULL || *mutex == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    slot = mutex_slot_lookup_locked(*mutex);
    if (slot == NULL || slot->active_operations != 0U || slot->owner != NULL
        || slot->recursion != 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    slot->state = WAMR_SYNC_SLOT_DESTROYING;
    slot->handle = NULL;
    slot->active_operations = 0U;
    slot->owner = NULL;
    slot->recursion = 0U;
    *mutex = NULL;
    slot->state = WAMR_SYNC_SLOT_FREE;
    finish_thread_shutdown = atomic_get(&thread_sys_destroy_pending) != 0
                             && !sync_pool_has_active_slots_locked();
    sync_metadata_unlock();
    if (finish_thread_shutdown) {
        os_thread_sys_destroy();
    }
    return BHT_OK;
#else
    (void)mutex;
    return BHT_OK;
#endif
}

int
os_mutex_lock(korp_mutex *mutex)
{
#if defined(CONFIG_USERSPACE)
    wamr_mutex_slot_t *slot;
    struct k_mutex *native;
    korp_mutex handle;
    k_tid_t current;
    int result;

    if (mutex == NULL || *mutex == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    handle = *mutex;
    slot = mutex_slot_lookup_locked(handle);
    if (slot == NULL) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }
    slot->active_operations++;
    native = slot->native;
    sync_metadata_unlock();

    WAMR_SYNC_TEST_HOOK(WAMR_SYNC_TEST_MUTEX_OPERATION_CLAIMED, handle);
    result = k_mutex_lock(native, K_FOREVER);
    if (!sync_metadata_lock()) {
        if (result == 0) {
            (void)k_mutex_unlock(native);
        }
        return BHT_ERROR;
    }

    slot = mutex_slot_lookup_locked(handle);
    if (slot == NULL || slot->active_operations == 0U) {
        sync_metadata_unlock();
        if (result == 0) {
            (void)k_mutex_unlock(native);
        }
        return BHT_ERROR;
    }
    if (result == 0) {
        current = k_current_get();
        if (slot->owner == current) {
            slot->recursion++;
        }
        else {
            slot->owner = current;
            slot->recursion = 1U;
        }
    }
    slot->active_operations--;
    sync_metadata_unlock();
    return result == 0 ? BHT_OK : BHT_ERROR;
#else
    return zmutex_lock(mutex, K_FOREVER);
#endif
}

int
os_mutex_unlock(korp_mutex *mutex)
{
#if defined(CONFIG_USERSPACE)
    wamr_mutex_slot_t *slot;
    struct k_mutex *native;
    korp_mutex handle;
    uint32 previous_recursion;
    int result;

    if (mutex == NULL || *mutex == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    handle = *mutex;
    slot = mutex_slot_lookup_locked(handle);
    if (slot == NULL || slot->owner != k_current_get()
        || slot->recursion == 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }
    slot->active_operations++;
    previous_recursion = slot->recursion;
    slot->recursion--;
    if (slot->recursion == 0U) {
        slot->owner = NULL;
    }
    native = slot->native;
    sync_metadata_unlock();

    result = k_mutex_unlock(native);
    if (!sync_metadata_lock()) {
        return BHT_ERROR;
    }

    slot = mutex_slot_lookup_locked(handle);
    if (slot == NULL || slot->active_operations == 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }
    if (result != 0) {
        slot->owner = k_current_get();
        slot->recursion = previous_recursion;
    }
    slot->active_operations--;
    sync_metadata_unlock();
    return result == 0 ? BHT_OK : BHT_ERROR;
#else
#if KERNEL_VERSION_NUMBER >= 0x020200 /* version 2.2.0 */
    return zmutex_unlock(mutex);
#else
    zmutex_unlock(mutex);
    return 0;
#endif
#endif
}

int
os_cond_init(korp_cond *cond)
{
#if defined(CONFIG_USERSPACE)
    size_t i;
    wamr_cond_slot_t *slot = NULL;

    if (cond == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    for (i = 0; i < wamr_sync_pool.condvar_count; i++) {
        if (wamr_cond_slots[i].state == WAMR_SYNC_SLOT_FREE) {
            slot = &wamr_cond_slots[i];
            break;
        }
    }
    if (slot == NULL) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    slot->state = WAMR_SYNC_SLOT_RESERVED;
    slot->handle = cond_handle_alloc_locked();
    slot->active_operations = 0U;
    slot->active_waiters = 0U;
    slot->state = WAMR_SYNC_SLOT_ACTIVE;
    *cond = slot->handle;
    sync_metadata_unlock();
    return BHT_OK;
#else
    return k_condvar_init(cond) == 0 ? BHT_OK : BHT_ERROR;
#endif
}

int
os_cond_destroy(korp_cond *cond)
{
#if defined(CONFIG_USERSPACE)
    wamr_cond_slot_t *slot;
    bool finish_thread_shutdown;

    if (cond == NULL || *cond == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    slot = cond_slot_lookup_locked(*cond);
    if (slot == NULL || slot->active_operations != 0U
        || slot->active_waiters != 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    slot->state = WAMR_SYNC_SLOT_DESTROYING;
    slot->handle = NULL;
    slot->active_operations = 0U;
    slot->active_waiters = 0U;
    *cond = NULL;
    slot->state = WAMR_SYNC_SLOT_FREE;
    finish_thread_shutdown = atomic_get(&thread_sys_destroy_pending) != 0
                             && !sync_pool_has_active_slots_locked();
    sync_metadata_unlock();
    if (finish_thread_shutdown) {
        os_thread_sys_destroy();
    }
    return BHT_OK;
#else
    (void)cond;
    return BHT_OK;
#endif
}

static int
relock_condvar_timeout_mutex_if_needed(struct k_mutex *mutex, int wait_result)
{
#if KERNEL_VERSION_NUMBER >= ZEPHYR_VERSION(4, 4, 0)    \
    && KERNEL_VERSION_NUMBER <= ZEPHYR_VERSION(4, 4, 2) \
    && !defined(CONFIG_WAMR_CONDVAR_TIMEOUT_FIX_BACKPORTED)
    /*
     * Zephyr v4.4.0 through v4.4.2 return -EAGAIN without reacquiring
     * the mutex. Backport 2c0d3658f193 restores the documented behavior
     * without changing the version number: do not lock a second time there.
     */
    if (wait_result == -EAGAIN) {
        return k_mutex_lock(mutex, K_FOREVER);
    }
#else
    ARG_UNUSED(mutex);
    ARG_UNUSED(wait_result);
#endif

    return 0;
}

#if defined(CONFIG_USERSPACE)
static int
os_cond_wait_user(korp_cond *cond, korp_mutex *mutex, k_timeout_t timeout,
                  bool timed)
{
    wamr_cond_slot_t *cond_slot;
    wamr_mutex_slot_t *mutex_slot;
    struct k_condvar *native_cond;
    struct k_mutex *native_mutex;
    korp_cond cond_handle;
    korp_mutex mutex_handle;
    bool mutex_reacquired = true;
    int result;

    if (cond == NULL || *cond == NULL || mutex == NULL || *mutex == NULL
        || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    cond_handle = *cond;
    mutex_handle = *mutex;
    cond_slot = cond_slot_lookup_locked(cond_handle);
    mutex_slot = mutex_slot_lookup_locked(mutex_handle);
    if (cond_slot == NULL || mutex_slot == NULL
        || mutex_slot->owner != k_current_get()
        || mutex_slot->recursion != 1U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    cond_slot->active_operations++;
    cond_slot->active_waiters++;
    mutex_slot->active_operations++;
    mutex_slot->owner = NULL;
    mutex_slot->recursion = 0U;
    native_cond = cond_slot->native;
    native_mutex = mutex_slot->native;
    sync_metadata_unlock();

    result = k_condvar_wait(native_cond, native_mutex, timeout);
    if (relock_condvar_timeout_mutex_if_needed(native_mutex, result) != 0) {
        mutex_reacquired = false;
    }
    if (!sync_metadata_lock()) {
        return BHT_ERROR;
    }

    cond_slot = cond_slot_lookup_locked(cond_handle);
    mutex_slot = mutex_slot_lookup_locked(mutex_handle);
    if (cond_slot == NULL || mutex_slot == NULL
        || cond_slot->active_operations == 0U || cond_slot->active_waiters == 0U
        || mutex_slot->active_operations == 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }

    mutex_slot->owner = mutex_reacquired ? k_current_get() : NULL;
    mutex_slot->recursion = mutex_reacquired ? 1U : 0U;
    mutex_slot->active_operations--;
    cond_slot->active_waiters--;
    cond_slot->active_operations--;
    sync_metadata_unlock();

    if (!mutex_reacquired) {
        return BHT_ERROR;
    }
    if (result == 0) {
        return BHT_OK;
    }
    return timed && result == -EAGAIN ? ETIMEDOUT : BHT_ERROR;
}
#endif

int
os_cond_wait(korp_cond *cond, korp_mutex *mutex)
{
#if defined(CONFIG_USERSPACE)
    return os_cond_wait_user(cond, mutex, K_FOREVER, false);
#else
    return k_condvar_wait(cond, mutex, K_FOREVER) == 0 ? BHT_OK : BHT_ERROR;
#endif
}

int
os_cond_reltimedwait(korp_cond *cond, korp_mutex *mutex, uint64 useconds)
{
    uint64 mills_64;
    int32 mills;

    if (useconds == BHT_WAIT_FOREVER) {
        return os_cond_wait(cond, mutex);
    }
    mills_64 = useconds / 1000U;
    if (mills_64 < (uint64)INT32_MAX) {
        mills = (int32)mills_64;
    }
    else {
        mills = INT32_MAX;
        os_printf("Warning: os_cond_reltimedwait exceeds limit, "
                  "set to max timeout instead\n");
    }
#if defined(CONFIG_USERSPACE)
    return os_cond_wait_user(cond, mutex, K_MSEC(mills), true);
#else
    int result = k_condvar_wait(cond, mutex, K_MSEC(mills));

    if (relock_condvar_timeout_mutex_if_needed(mutex, result) != 0) {
        return BHT_ERROR;
    }
    return result == 0 || result == -EAGAIN ? BHT_OK : BHT_ERROR;
#endif
}

static int
os_cond_notify(korp_cond *cond, bool broadcast)
{
#if defined(CONFIG_USERSPACE)
    wamr_cond_slot_t *slot;
    struct k_condvar *native;
    korp_cond handle;
    int result;

    if (cond == NULL || *cond == NULL || !sync_metadata_lock()) {
        return BHT_ERROR;
    }

    handle = *cond;
    slot = cond_slot_lookup_locked(handle);
    if (slot == NULL) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }
    slot->active_operations++;
    native = slot->native;
    sync_metadata_unlock();

    result = broadcast ? k_condvar_broadcast(native) : k_condvar_signal(native);
    if (!sync_metadata_lock()) {
        return BHT_ERROR;
    }
    slot = cond_slot_lookup_locked(handle);
    if (slot == NULL || slot->active_operations == 0U) {
        sync_metadata_unlock();
        return BHT_ERROR;
    }
    slot->active_operations--;
    sync_metadata_unlock();
    return result >= 0 ? BHT_OK : BHT_ERROR;
#else
    int result = broadcast ? k_condvar_broadcast(cond) : k_condvar_signal(cond);

    return result >= 0 ? BHT_OK : BHT_ERROR;
#endif
}

int
os_cond_signal(korp_cond *cond)
{
    return os_cond_notify(cond, false);
}

uint8 *
os_thread_get_stack_boundary()
{
#if defined(CONFIG_THREAD_STACK_INFO) && !defined(CONFIG_USERSPACE)
    k_tid_t thread = k_current_get();
    return (uint8 *)thread->stack_info.start;
#else
    return NULL;
#endif
}

void
os_thread_jit_write_protect_np(bool enabled)
{
}

int
os_rwlock_init(korp_rwlock *lock)
{
    if (!lock) {
        return BHT_ERROR;
    }

    k_mutex_init(&lock->mtx);
    k_sem_init(&lock->sem, 0, K_SEM_MAX_LIMIT);
    lock->read_count = 0;

    return BHT_OK;
}

int
os_rwlock_rdlock(korp_rwlock *lock)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_rwlock_wrlock(korp_rwlock *lock)
{
    // Acquire the mutex to ensure exclusive access
    if (k_mutex_lock(&lock->mtx, K_FOREVER) != 0) {
        return BHT_ERROR;
    }

    // Wait until there are no readers
    while (lock->read_count > 0) {
        // Release the mutex while we're waiting
        k_mutex_unlock(&lock->mtx);

        // Wait for a short time
        k_sleep(K_MSEC(1));

        // Re-acquire the mutex
        if (k_mutex_lock(&lock->mtx, K_FOREVER) != 0) {
            return BHT_ERROR;
        }
    }
    // At this point, we hold the mutex and there are no readers, so we have the
    // write lock
    return BHT_OK;
}

int
os_rwlock_unlock(korp_rwlock *lock)
{
    k_mutex_unlock(&lock->mtx);
    return BHT_OK;
}

int
os_rwlock_destroy(korp_rwlock *lock)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_thread_detach(korp_tid thread)
{
    os_thread_data *thread_data;
    os_thread_data *exited_thread_data = NULL;
    int result = BHT_ERROR;
    int join_result;

    if (!is_thread_sys_inited) {
        os_printf("WAMR Zephyr thread detach rejected: runtime is not "
                  "initialized\n");
        return BHT_ERROR;
    }

    zmutex_lock(&thread_pool_lock, K_FOREVER);
    thread_data = thread_data_list_lookup_worker_locked(thread);
    if (thread_data != NULL) {
        if (!thread_data->join_claimed
            && thread_data->state == WAMR_THREAD_RUNNING) {
            thread_data->state = WAMR_THREAD_DETACHED_RUNNING;
            result = BHT_OK;
        }
        else if (!thread_data->join_claimed
                 && thread_data->state == WAMR_THREAD_EXITED) {
            thread_data->state = WAMR_THREAD_DETACHED_RUNNING;
            thread_data_list_remove_locked(thread_data);
            exited_thread_data = thread_data;
            result = BHT_OK;
        }
        else if (thread_data->state == WAMR_THREAD_DETACHED_RUNNING) {
            result = BHT_OK;
        }
    }
    zmutex_unlock(&thread_pool_lock);

    if (result != BHT_OK) {
        os_printf("WAMR Zephyr thread detach rejected: handle %p is invalid "
                  "or already claimed\n",
                  (void *)thread);
    }

    if (exited_thread_data != NULL) {
        WAMR_DETACH_TEST_HOOK(WAMR_DETACH_TEST_EXITED_CLAIMED);
        join_result = k_thread_join(exited_thread_data->tid, K_FOREVER);
        if (join_result == 0) {
            detached_thread_data_release(exited_thread_data);
        }
        else {
            zmutex_lock(&thread_pool_lock, K_FOREVER);
            detached_thread_data_list_add_locked(exited_thread_data);
            zmutex_unlock(&thread_pool_lock);
            result = BHT_ERROR;
            os_printf("WAMR Zephyr thread detach cleanup failed: handle %p, "
                      "native error %d\n",
                      (void *)thread, join_result);
        }
    }
    return result;
}

/* For WAMR workers. An application thread calling this skips worker
 * bookkeeping and is aborted; it should return from its entry instead.
 */
void
os_thread_exit(void *retval)
{
    os_thread_complete(retval);
    k_thread_abort(k_current_get());
}

int
os_cond_broadcast(korp_cond *cond)
{
    return os_cond_notify(cond, true);
}

korp_sem *
os_sem_open(const char *name, int oflags, int mode, int val)
{
    /* Not implemented */
    return NULL;
}

int
os_sem_close(korp_sem *sem)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_sem_wait(korp_sem *sem)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_sem_trywait(korp_sem *sem)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_sem_post(korp_sem *sem)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_sem_getvalue(korp_sem *sem, int *sval)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_sem_unlink(const char *name)
{
    /* Not implemented */
    return BHT_ERROR;
}

int
os_blocking_op_init()
{
    /* Not implemented */
    return BHT_ERROR;
}

void
os_begin_blocking_op()
{
    /* Not implemented */
}

void
os_end_blocking_op()
{
    /* Not implemented */
}

int
os_wakeup_blocking_op(korp_tid tid)
{
    /* Not implemented */
    return BHT_ERROR;
}
